# Qt 标注工具分层与迁移契约

[P4 接口](p4-annotation-interfaces.md)区分工具手势、可复用编辑能力、Task 组装和正式标注。新增任务或调整工具前，先核对[标注语义](annotation_spec.md)和[模块边界](adding-modules.md)。

## 1. 当前代码位置

| 位置 | 当前职责 | 判断 |
| --- | --- | --- |
| [`annotation_tool_interaction.h/.cpp`](../src/modules/task/ui/annotation/tools/annotation_tool_interaction.h) | 独立定义工具种类，维护笔触、图形、多边形、平移和选区变换的交互状态与矩阵计算；输出轨迹或几何结果。 | 不包含 mask、类别、TaskNode、撤销栈或持久化。`TransformSelection` 是通用手势；选择哪个带标签 Region 由 SG 决定。 |
| [MaskCanvas](../src/modules/task/ui/annotation/editors/mask_canvas.h) | 接收解码图像和等尺寸标签掩码，维护像素草稿、撤销、阈值、GrabCut 与区域选择。 | 保留局部 PNG 读写入口。标签含义和正式提交由调用者确定。 |
| [`segmentation_annotation.cpp`](../src/modules/task/ui/annotation/sg/segmentation_annotation.cpp) 的 `SegmentationAnnotationWidget` | 组装 SG 工具、画布和样本切换，发起 Task 标注保存。 | Classes 面板由 `segmentation_classes.*` 接入公共 `AnnotationClassesPanel`，类别 Board 由 AnnotationHost 接入公共对话框；类别数据由 TaskNode 持有。 |
| [`image_viewport_transform.*`](../src/modules/task/ui/image/image_viewport_transform.h) | 独立维护缩放、平移和坐标转换。 | 已处于合适层级，迁移时直接复用。 |
| [AnnotationRegionEditService](../src/modules/task/ui/annotation/editors/annotation_region_edit_service.h) | 选择带标签的连通区域并执行变换。 | 需要像素标签，操作独立于 SG 的提交规则。 |
| [`segmentation_annotation_state.*`](../src/modules/task/application/annotation/segmentation_annotation_state.h)、[`classification_annotation_state.*`](../src/modules/task/application/annotation/classification_annotation_state.h) | 分别确定有效 target、两态和 Core 数据转换。 | 留在各自 Task；工具不得决定 `annotation_state`。 |
| [ClassAssignmentPanel](../src/modules/task/ui/annotation/editors/class_assignment_panel.h) 和 [ClassificationCanvas](../src/modules/task/ui/annotation/editors/image_heatmap_canvas.h) | 类别操作与图像热力图展示可单独使用。 | CL 组装处决定样本范围和类别映射。 |
| [DetectionCanvas](../src/modules/task/ui/annotation/editors/box_canvas.h) 和 [DetectionBoxEdit](../src/modules/task/ui/annotation/editors/box_edit_command.h) | 水平框手势、命中、编辑和局部撤销。 | OD 负责解释预测及评价，提供只读框与属性。 |
| [`image_result_canvas.h/.cpp`](../src/modules/task/ui/results/image_result_canvas.h) | 推理和结果页显示输入图像及 prediction overlay，支持原有滚轮缩放与中键平移。 | 只读页面不再构造 `MaskCanvas` 或持有 mask 编辑历史。 |

训练和推理期间，标注入口显示 [RuntimeReview](../src/modules/task/ui/pages/runtime_review.cpp)。它复用 SampleBrowser、ImageResultCanvas 和 ProjectModelBrowser，按当前样本读取原图坐标下的标注。推理时独立叠加当前分支的预测，单张完成后只替换预测层，不创建编辑工具或提交回调。常规编辑页在运行期间禁用，暂停不解除限制。

## 2. 固定的三层依赖方向

1. **工具定义**：Qt 侧独立于任务地定义工具种类及交互参数，例如 Brush 的轨迹与宽度、Polygon 的顶点、Selection 的范围、Transform 的平移/缩放/旋转。定义不包含 `sg`、`cls`、`TaskNodeConfig`、`AnnotationClass`、`sample_id` 或标注两态。
2. **工具维护**：`AnnotationToolInteraction` 维护笔触、图形和多边形手势，`ImagePanInteraction` 维护平移手势，`SelectionTransformInteraction` 维护通用变换矩阵；视口继续使用现有 `ImageViewportTransform`。工具向 Task 交付点、轨迹段、图形、选区或变换参数。连续笔刷逐段交付以保持实时反馈。工具不持有或修改正式 target，也不维护 target 的撤销历史、选择业务类别或写 Project。这里的“管理层”是职责边界，不要求增加 `ToolManager`、`ToolController` 或每个工具一个对象。
3. **编辑和组装**。Task 选择工具、编辑器、按钮和快捷键。编辑组件维护局部草稿和撤销。SG 遵循 [Class List 规则](annotation_spec.md#class-list-与类别编号)，将标签掩码通过 TaskWorkspaceService 和 segmentation_annotation_state 提交为 Regions 与有效状态。CL 将类别赋给选中样本。

任务无关不等于必须适用于所有数据形态：工具可以专门产生像素网格上的笔触或矩形框的几何操作，但不能因此持有或修改 SG/OD 的标注 target；它们也不应以 `sg` 或 `cls` 作为自身的所有权层级。

依赖只从 Task 组装层指向工具层。工具层不得反向调用 Task 服务、持久化或 Core 的任务结果逻辑。Core 仍负责 Region 几何、target 表示、推理后处理与指标；编辑组件维护局部草稿，Task 负责提交，TaskNode 仍是持久 Annotation 的唯一 owner。

Brush 产生图像坐标下的连续轨迹段和宽度。SG 将已选类的轨迹写入编辑 mask，未选类的轨迹先显示为几何预览，确认类别后写入编辑 mask。Eraser 写入背景 `0`。Save 或自动保存将编辑 mask 转换成 Regions。Pick 交付坐标，SG 读取该处 mask 值并映射到类别。

可复用的纯几何或栅格计算可以帮助生成受影响的坐标或像素集合；调用它的 Task 仍决定写入值、target、编辑事务和提交时机。不要为共享计算引入新的 target owner。

| 能力 | 工具层维护 | 编辑组件及其调用者维护 |
| --- | --- | --- |
| Brush、Eraser、Polygon、Rectangle、Ellipse | 轨迹、顶点和图形手势；取消与预览 | 绘制值、目标 buffer、像素写入及提交 |
| Fill、Pick、ThresholdRoi | 起点/选区、阈值预览与用户选择 | 四邻域目标区域、读取类别值、阈值结果到 target 值的映射 |
| TransformRegion | 拖拽手柄与几何变换参数 | 按标签选连通域、修改 mask 和验证 target |
| Undo/Redo | 取消尚未完成的手势 | 编辑组件维护局部历史，调用者决定切换和提交时机 |
| Pan/Zoom、叠加层 | 视口变换与显示 | 选择哪个 Task 结果和哪些叠加内容 |

## 3. 本轮迁移与后续维护

1. 工具 enum、笔触/图形/多边形手势、平移状态和选区变换矩阵已移出 SG 文件。SG 保留按 mask 值进行的像素修改、Region 选择、编辑撤销和类别有效性解释。
2. 推理与结果页改用 `ImageResultCanvas`。它只绘制输入图像及 prediction overlay，复用 `ImageViewportTransform` 和平移手势，不创建空 mask 或撤销栈。
3. 按[项目验证约定](../README.md#tests)选择检查范围。业务语义以当前需求和所属模块契约为准。
   - [ROI 检查](../test/dataset_visual_test.cpp)覆盖视口坐标、批量匹配和选区范围。[样本检查](../test/task_workspace_service_test.cpp)覆盖类别调整、手动划分和确认背景的保存与恢复。
   - [主窗口专项检查](../test/main_window_test.cpp)涉及 TaskNode 和分支归属、页面同步及模型资产。控件名称、层级和显示顺序随设计调整。
   - 笔刷、填充、几何工具、阈值、撤销重做和页面布局交由人工验收。

## 4. 不得随迁移改变的语义

- SG 编辑中的 `QImage::Format_Grayscale8` 是暂态 mask。SG 把背景固定为 `0`，前景像素写入选定类别在 Class List 中的位置。提交时沿现有编辑入口转成 Regions。普通空白提交与用户确认的纯背景仍是不同状态。
- 保持现有像素边界、笔触形状、四邻域填充、图形绘制、阈值区间及内外选择、带同标签连通域的变换结果。Polygon 的右键、Enter、双击完成及 Esc 取消行为不变。一次编辑的撤销/重做和切换图片时清空历史的边界不变。
- 保持 TaskNode 的 sample、类别、推理结果和 Project 路径归属；CL 的类别赋值、`Unannotated`/`Annotated` 判定不经过 mask 工具。推理/结果页继续只读，所选 model_id + weight_id 的叠加层显示和清空规则不变。
- SG 组装点显式设置画布初始叠加透明度 `0.34`，标注页滑块初始显示 `42%`；推理/结果页显式使用 `0.42`。这是原有的不一致，重组保留了实际显示行为；显示与实际值的对齐应作为单独的行为修正处理。

## 5. 新任务与新工具的放置检查

- 新工具先区分手势、局部编辑和提交。Task 负责业务校验、正式目标转换和跨组件操作。
- 一个 Task 需要某个工具，不等于该工具属于这个 Task；其他 Task 暂时不用，也不构成把笔刷手势或视口操作塞进 SG 文件的理由。已提交 target 编辑的撤销历史仍属于 Task。
- 不新增平行的 Annotation 数据模型、工具配置中心或第二套持久状态。确需新增共享抽象时，先给出第二个真实消费者和重复行为的证据。

## 6. 类别颜色与结果属性交互

类别颜色选择是通用界面能力：类别列表的颜色块打开颜色选择器，确认后更新所属 TaskNode 的 `AnnotationClass.color`，取消时不修改。类别数据和 Project 保存仍由原有 TaskNode 持有；颜色选择器不依赖 Task 类型。

SG 推理预览用所选模型的类别编号查找 [Node 类别编号](model-lifecycle-regulations.md#跨项目模型的推理类别对齐)，再取对应的类别颜色。Annotation、Inference 和 Results 使用同一配色。没有对应类别时使用原有的结果颜色，已保存预测及导出资产保留模型类别空间。

结果属性查看与具体 Task 解耦。展示契约如下：

- Task 适配层消费选中 model_id + weight_id 的完整 Core Result，产生临时展示项。结果和类别名称仍以该模型及其 Result 为准；展示项不持久化、不替代 Core Result。
- 一个 `ResultPresentationItem` 包含可选的显示文本、可选命中规则和任意数量的有序「属性名、属性值」条目。查看器只接收展示项、完成命中并显示条目，不检查 Task 类型，也不预设类别、面积、置信度等字段。
- 对空间结果，命中区域使用原图坐标。缩放和平移由画布坐标变换处理；不能用包围盒代替实际不规则分割区域。文本结果由显示文本的控件触发该展示项，无需虚构空间区域。
- SG 适配器只提供被接受的连通区域，显示模型类别、该区域的面积和置信度。CL 适配器在类别文本上提供置信度。将来的实例分割、检测等任务可提供实例编号、坐标、宽高或其他字段，查看器无需修改。
- 注释层隐藏时，不得选择、拖动或修改隐藏的标注；已有选区需清除。推理结果只读，选择结果不会产生 Annotation 编辑或撤销记录。切换图片、结果分支或隐藏推理层时清除对应的结果选择。

函数边界：

1. `present_result(...)` 位于各 Task 的适配代码。SG 输入 `SgResult` 和模型的标签到名称映射，输出展示项列表；CL 输入 `ClsResult` 和模型类别名称，输出一个文本展示项。每个 Task 决定属性、可见结果及命中规则。
2. `result_item_at(items, position)` 位于通用查看器：输入展示项列表和调用方坐标，按从上到下顺序调用命中规则，输出下标或 `-1`。图像画布传原图坐标；无空间范围的文本控件可直接激活展示项。
3. `show_result_properties(parent, global_position, item)` 位于通用查看器：输入父控件、屏幕位置和一个展示项，输出只读属性菜单；没有属性时返回空指针。菜单由 Qt 父控件管理，关闭时销毁。

展示项及其命中规则只随当前图片和结果分支存在。任务适配器必须让命中规则拥有所需几何数据，不能捕获会先于展示项销毁的临时 Result 引用。SG 当前按值保存 Core Region；切换结果或图片时替换展示项并关闭菜单，隐藏推理层时关闭菜单并暂停命中。Core Result、TaskNode 和 Project 仍是原有数据所有者，展示项不持久化。

该契约适用于能够把结果表示为文本属性并把交互映射到当前视图坐标的 Task。检测框、实例区域和关键点可以提供各自命中规则；CL 文本不需要空间命中。三维或其他非图像任务可将交互投影到自己的视图坐标；需要图片、曲线等非文本属性时应扩展展示项，而不是修改查看器加入 Task 判断。

## 7. 公共组件与 Task 组装

公共 UI 按职责分目录。ui/samples 负责浏览、缩略图和划分菜单，ui/image 负责视口变换，ui/results 负责只读结果，ui/models 和 ui/monitoring 分别负责模型浏览和资源显示。标注组件按能力分在 ui/annotation 下的 shared、tools 和 editors。

`common/ui/editing/confirm_transition` 只依赖组件的 dirty、自动保存开关、保存和丢弃操作，不检查 Task 类型。Settings 的 `application/annotation_preferences` 是保存偏好的读写入口。AnnotationHost 按 Task 工厂挂载当前编辑器，页面、节点、Workflow 和项目切换负责在继续前检查返回值。绘制后的类别 Board、同样式 Results 面板、类别列表、色块和图标按钮由公共标注 UI 创建。

CL/SG/OD 共用 SampleBrowser 和标注样本可见性规则：所选样本且第一张图可读。Task 仍验证自己的完整 bucket 和 target；OD 不把多图样本当单图使用。稳定 sample_id 和源下标独立于筛选后的列表行。通用菜单创建 split 操作，各 Task 扩展自身目标操作，刷新列表保留当前样本及仍存在的多选样本。

测试验证保存设置、失败/取消阻止切换、丢弃恢复状态、样本身份和训练/推理范围，不固定标签格式、菜单动作次序或 Board 控件显隐。

## 8. Classes 面板与类别交互

`ui/annotation/shared/annotation_classes_panel.*` 是 SG/OD 共用的 Classes 面板：创建列表、添加/改名/删除按钮和扩展按钮区，维护基础操作的可用状态，处理命名、删除确认及操作失败提示。它不读取 Task 类型，不持有 TaskWorkspaceService，也不修改标注数据。

任务通过回调执行类别操作并刷新自己的显示。SG 的适配位于 `ui/annotation/sg/segmentation_classes.*`，负责 mask 类别映射、锁定、排序、显隐和删除类别后的像素处理；segmentation_editor.cpp 组装这个模块。OD 负责删除类别后的框处理，并沿用既定的未保存编辑确认。SG/OD 列表项都独立保存原始类别名，改名弹窗不会把“locked”等显示说明当成名称。

CL 在自己的适配中组装“选择已有类别或输入名称，然后赋给所选图片”的赋值流程。SG/OD 则组装公共类别管理面板及各自的目标操作。
