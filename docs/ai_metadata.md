# AiMetaData in DeepLearningQT

AiMetaData is Core's canonical metadata for one complete sample bucket. SampleSet contains these samples. Qt's TaskDatasetBinding stores the owning TaskNode's persistent sample associations and task targets.

Core field semantics are defined in [Core ai_metadata.md](../../MyLibtorchLearning/docs/ai_metadata.md).

## 1. Task data

TaskWorkspaceService builds AiMetaData from the current TaskNode binding. Core receives:

- all ordered input image paths in the bucket;
- spatial annotation, ROI and exclusion regions;
- the task's class target;
- sample selection, split and split mode;
- annotation state and sample identity.

The TaskNode's ordered Class List defines the numeric labels stored in image annotations, Region runs and boxes. Qt updates those labels when the list changes and puts them in the appropriate Core target fields. Core receives numeric class indices in the execution contract. See the [Class List rules](annotation_spec.md#class-list-与类别编号).

A segmentation mask or canvas QImage is converted into AiMetaData::regions. A training exclusion mask becomes AiMetaData::mask. image_paths contains input image paths only.

Core applies geometric augmentation to the image, annotation and exclusion mask together. Boolean exclusion is applied after augmentation.

### ROI、Mask 与标注的设计约定

在 TaskNode 的 Annotation 页选择图像，点击工具栏的 **ROI** 主按钮即可在画布编辑当前 ROI，右侧箭头打开形状菜单；首次使用默认矩形。SG 的形状菜单同时提供矩形和环形（Annular），CL/OD 保持原有矩形行为。已保存的 ROI 轮廓在图像上始终可见。切换工具会丢弃未应用的草稿，退出编辑后只显示轮廓，不拦截其他工具的鼠标操作。每张图像允许设置一个矩形或一个圆环，未设置时使用整图。矩形在内部拖动可移动，拖动边或角可缩放，在外部拖动可重新绘制。环形在内部或圆心拖动可移动，拖动内圈或外圈边界可调整对应半径，在环外拖动可重新绘制；环形的圆心、内半径和外半径均保存在原图坐标。Apply 或 Apply All 成功后退出编辑，保留轮廓。平移或选择工具下点击轮廓可重新选中 ROI，按 Delete 或右键选择 Delete ROI 立即恢复当前图像的整图处理。Cancel 放弃本次修改。ROI 编辑不改动标注、Mask 或标注状态。SG 双阈值工具的临时选区只用于生成标注。

- **Apply** 仅保存当前图像与绘制 ROI 的有效结果。完全在图外的矩形不能提交；不满足图像边界的圆环不能提交。
- **Apply All** 使用当前筛选列表中的样本，包括未选中但可见的图像以及已有 ROI 的图像；不按图像尺寸比例缩放。矩形使用截断前的原图像素坐标逐图求交，无交集的图像会在确认框中计数并清除 ROI；任一图像尺寸不可用时整批不写入。环形直接复制相同的圆心和内外半径，逐张检查圆环是否在图像范围内，不满足或尺寸不可用的图像跳过并计数。
- **环形 ROI 不支持 Auto Match**。选择环形时隐藏 Auto Match 及其误差/匹配应用控件；批量应用不自动定位圆心或调整半径。`Forward` 复用现有后续可见样本范围。
- **Preview**：SG 编辑环形 ROI 时默认在画布下方实时显示展开预览，可用 Preview 开关隐藏。拖动时只保留最新待处理草稿。切换样本、输入图像、形状或退出编辑时清空预览并丢弃过期结果。预览失败时在预览区显示原因，不阻断有效圆环的提交。编辑结束后画布重新显示当前图像已保存的 ROI。预览直接调用 Core `AnnularTransform` 与 `AnnularMap` 生成展开后的原图及当前标注掩码叠加。预览只读，不修改原图、标注或持久化数据。

工作流中可选的 `image_rois` 按样本内的 `image_paths` 下标保存有效矩形的左上角与宽高；`image_annuli` 按同样下标保存有效圆环的 `cx`、`cy`、`inner_radius` 和 `outer_radius`。每张图像的矩形与环形设置互斥，保存一种会清除该图像上的另一种设置。旧项目缺少相应字段时按未设置处理。构建训练样本时按第一张输入图像的矩形 ROI 生成左闭右开的逐行 Region 和从左上角顺时针排列的四个边界点。多图样本的其他输入保留各自设置，不合并为多个实例。推理按每张图片的下标传递独立的矩形 ROI 和屏蔽区域，包括未标注的图片。Core 读图后先执行 Crop，输出结果仍使用原图坐标。

SG 训练在后台展开图像、标注与排除区域。Settings 中的 Annular ROI Cache 默认开启，关闭时仅在训练任务期间保存临时展开图。推理由 Qt 提供回映操作，过滤、评价与保存均使用原图坐标。`image_annuli` 不写入 `AiMetaData`。

| 用户操作 | AiMetaData 字段 | 含义 |
| --- | --- | --- |
| 设置 ROI | `roi`、`roi_points` | 限定处理范围。若同时写入两种表示，须保持对应 |
| 绘制 Mask | `mask` | 屏蔽处理范围内的指定区域，允许多个，训练时排除对应监督 |
| 绘制空间标注 | `regions` | 描述任务的监督目标 |

未来级联任务在训练和推理时都可以接收上游生成的 0 到 N 个实例。例如 OD 在一张图上检出三个框，下游 SG 分别处理三个实例，并将结果映射回原图。上游没有检出目标时跳过该图的下游处理。必须区分输入来源，不能仅凭 `roi.empty()` 决定是否使用整图。

## 2. Binding facts

Each TaskSampleBinding persists sample_id and complete ordered image_paths. TaskDatasetBinding persists bucket_capacity. These existing fields form the last verified bucket snapshot.

source_node_id expresses the current Dataset edge. It is zero after disconnect and is not a persisted source identity. Detached Tasks retain samples, targets and assignments.

Rebind comparison checks sample_id sets, ordered bucket paths and bucket_capacity. It uses Project/runtime path normalization. It does not perform quality checks. Synchronization and refresh_quality handle current input and target validity after a connection is established.

Classes, split_settings and preprocessing belong to Task configuration. Confirmed DataNode deletion/replacement clears samples and Inference only for currently connected Tasks. The class schema, settings and models remain. Explicit annotation-package import supplies its receiving Task's new classes and targets.

## 3. Models and results

Each TaskNode holds Core ModelList. ModelEntry holds model identity and specification. ModelWeight holds branch identity, format and artifact/runtime metadata. Models are independent of the current Dataset binding.

Core task Result objects hold predictions, task parameters, flags and metrics. Qt associates them with source_sample_id and the owning Node's model_id + weight_id. Each pair has one latest result. Core Result structures do not define Project topology or storage ownership.

Annotation, Inference and Results share the current Model/Weight selection. A branch without a result clears the inference overlay.

## 4. Presentation and validity

Widgets retain viewport transforms, temporary drawing handles, display rows and selection. Authoritative sample data remains in the TaskNode binding.

Annotation has two states: Unannotated and Annotated. Classification requires a valid class. SG distinguishes an unfinished empty target from confirmed pure background through annotation_state.

Core owns task geometry, result filtering, metric computation and mask rendering. Qt owns image loading, editing interaction, persistence and presentation.

Identity and ownership are defined in [node_identity.md](node_identity.md). Annotation rules are in [annotation_spec.md](annotation_spec.md). Lifecycle and result selection are in [model-lifecycle-regulations.md](model-lifecycle-regulations.md).
