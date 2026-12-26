# Annotation 定义与规则

Annotation 是 TaskNode 对一个 Dataset sample 的任务标注。sample_id 标识完整 sample bucket。不同 TaskNode 对同一 sample 保存独立 Annotation。

具体任务定义 target、validity 和编辑操作。Node 提供持久化归属。运行时 task_id 标识当前执行实例。

Qt 标注工具的定义、维护与 Task 组装遵循[工具分层与迁移契约](annotation-tool-layering.md)；工具不拥有 target 或标注两态。

## 1. 身份与任务 target

| 内容 | 定义 |
| --- | --- |
| workflow_id + node_id + sample_id | Annotation 在 Project 中的定位坐标。 |
| Task 类型 | 由 TaskNode 配置决定。cls 对应 classification，sg 对应 semantic_segmentation，od 对应 object_detection。 |
| annotation_state | 标注有效性。JSON 值为 unannotated 或 annotated。 |
| Classification target | 图像的数值类别编号 `class_label`。 |
| Semantic Segmentation target | Core 的 `vector<Region>`，各 run 的 label 是类别编号。 |
| Object Detection target | 每个框存数值类别编号 `class_label`，以及原图像素坐标下的中心、宽、高。 |

### Class List 与类别编号

每个 TaskNode 持有一份有序的 Class List。列表位置是类别编号的唯一来源，从 `0` 开始。`-1` 表示无效或未确定，列表中没有对应条目。Node 内部的 UUID 可用于找到同一类别条目，编号由列表位置决定。

标注从该 Node 的 Class List 选定类别，并把选中项的位置写入目标。图像标签、Region 中的每个带标签 run 和每个 Bbox 使用同一套编号规则。SG 的掩码像素值由该位置派生，类别表只维护类别及其顺序。

Task 定义是否存在背景类别及其位置。公共 Class List 提供有序条目和编号。表中的 `C` 是所用类表的条目总数。

| Task | `-1` | `0` | `1..C-1` | 空标注与负样本 |
| --- | --- | --- | --- | --- |
| CL | 图像尚未赋有效类别，或预测被拒识 | 第一类 | 其余类别 | 图像无有效类别时没有监督 |
| SG | 无效或未确定的类别 | 固定背景，计入 `C` | 前景类别，像素与 Region run 直接使用编号 | 纳入训练或验证的未标注样本默认按纯背景处理 |
| OD | 无效或未确定的类别 | 第一类前景 | 其余前景类别 | 纳入训练或验证的未标注样本默认按无目标处理，使用空框集 |

SG 的 `-1` 是类别层的无效值。现有 8 位灰度画布可表示 `0..255`，因此 SG 的 `C` 上限为 `256`。无效性由编辑状态表达，loss 使用自己的 ignore index。CL 的 CAM 自动模式使用空值，显式选择 `0` 表示选择第一类。

| 数据职责 | 唯一字段或来源 |
| --- | --- |
| Node 类别定义与顺序 | `TaskDatasetBinding.classes`。类别条目保存 `id/name/color/visible/locked`，位置派生编号。 |
| CL 图像类别 | `TaskSampleBinding.class_label`。Workflow 保存整数。 |
| SG 区域类别 | `Run::label`。编辑掩码使用相同编号。 |
| OD 标注框类别 | `BboxComp.class_label`。Workflow 随框保存整数。 |
| 已有权重的通道含义 | `ModelEntry.classes` 的训练时快照。模型包保存同一有序表。 |

UUID 用于定位类别身份。类别编号、SG 掩码值和模型通道顺序均由各自的有序表位置决定。

### 类别表修改

Qt 的 Class List CRUD 对类别表及该 Node 的全部已提交标注负责。移动或删除类别时，先根据新旧列表计算一次旧编号到新编号的映射，再对每个原有标注值查表一次。类别表和受影响的标注一起提交。此规则覆盖整个 Node，包括当前未显示的样本和已断开 Dataset 的 Node。编辑器按提交后的列表及标注刷新。

例如，将 `[猫, 狗, 猪]` 改为 `[狗, 猪, 猫]`，旧编号 `[0, 1, 2]` 分别映射到 `[2, 0, 1]`。一次置换只读取原编号，图像标签、Region runs 和 Bbox 均使用同一份映射。重命名和修改颜色不改变列表位置。

删除类别时，剩余条目使用新列表中的编号。被删除的类别没有有效的新编号，Qt 按目标的删除语义移除对应对象或将类别标为 `-1`，随后按该目标的有效性规则更新 `annotation_state`。删除类别不产生已确认的背景或空目标标注。

## 2. 标注两态

Unannotated 表示尚无有效标注记录。Annotated 表示已有有效标注，包括用户明确确认的空目标。该状态记录编辑、审核进度，训练请求按下述规则生成监督目标。

Classification 需要已分配且有效的类别。图像直接保存 Class List 中的编号。未分配的 target 使用 `-1`，并保持 Unannotated。预测编号使用模型自己的类别表解释。

SG 的有效前景 Regions 构成 Annotated target。用户确认纯背景后，允许 Annotated 与空 Regions 同时成立。未完成的空 target 保持 Unannotated。

SG 根据区域边界、类别和输入尺寸检查 target。不成立的 target 改为 Unannotated，并给出诊断。Detached Task 保留最后验证的 target；重新绑定后执行当前输入的 quality 检查。

OD 当前要求一个 sample 只有一张输入图片。标注框为有限数值、正宽高的水平框，不携带推理置信度。保存非空框集构成 Annotated；删除最后一个框并普通保存回到 Unannotated。用户显式选择“Mark as reviewed with no objects”后，空框集可以保持 Annotated，作为已审核的负样本。

### 训练请求与数据集责任

使用者负责检查样本划分和标注完整性。对于通过质量检查并按当前划分规则纳入训练或验证的样本，Qt 依据任务类型组织目标。

- SG 未标注样本默认提供纯背景监督，训练目标为空 Regions。
- OD 未标注样本默认提供无目标监督，训练目标为空框集。
- CL 需要有效类别，未分配类别的样本不参与监督训练。

SG、OD 的空目标可用于学习无缺陷样本。若图片实际含有缺陷但漏标，训练仍按空目标处理。使用者应在训练前补标或排除该样本。Qt 按所选数据和划分构造请求，Core 接收有效的训练目标，无需判断空目标来自默认规则还是人工确认。

Qt 只在训练请求中将这些空目标标为 Annotated。项目保存的 Unannotated 状态、标注进度和推理时真值是否可用的判断保持不变。显式确认空目标仍有意义，它记录审核结果，并使该样本具备推理评估真值。原有质量检查和 Test 集隔离规则继续生效。

## 3. 编辑操作

Task/service 更新 Annotation。界面从 TaskNode 刷新展示。SG 画布中的像素是编辑表示，应用编辑时转换成 Core Regions。

各 Task 的 Classes 面板编辑所属 TaskNode 的 Class List。SG、CL、OD 的移动按钮采用同一套类别重排操作。`No class selected` 清空选择。点选条目时从列表取类别编号，Region 的 `run.label` 和画布像素使用这个编号。显隐和锁定是编辑属性。

删除仍沿用已有的影响确认。SG 移除被删类别的 runs，OD 移除被删类别的框，CL 清除被删类别的图像赋值。SG 样本失去全部前景且没有已确认的背景监督时回到 Unannotated。剩余标注对象按上面的通用规则更新编号。

选定类别时完成绘制即可赋类。未选类别时，绘制完成后通过 Board 选择已有类别或创建类别。确认后将带标签的像素编辑加入画布撤销历史，由 Save 或自动保存转换为 Task Regions。取消会丢弃本次几何，类别表、标注和撤销历史保持原状。

Classification 的 Set as empty 不可用。SG 的 Set as empty 要求用户确认。确认后清空前景 Regions，并设为 Annotated。取消保留已有 target 和状态。

SG/OD 共用 Classes 面板的列表、按钮、命名、删除确认和错误提示。Task 编辑器负责各自的像素或几何操作及标注有效性。类表变更及编号重映射在 Qt 的公共操作中执行。

普通空白编辑提交保持 Unannotated。未修改的、已确认纯背景 target 保留 Annotated。

**标注自动保存**：Settings → Preferences... 的设置与 Task 类型无关，默认关闭、持久记忆并立即生效。存在未提交编辑时，开启设置直接调用编辑器的保存入口；未开启则提供保存、丢弃、取消。保存失败或取消阻止切换；丢弃恢复当前样本的已提交数据。SG 与 OD 共用组件级确认策略，分别提供编辑状态、保存和丢弃操作。样本切换、离开标注页、节点切换、Workflow 切换及项目切换/关闭遵循同一策略。CL 类别赋值直接提交 Task 数据，没有额外的暂存编辑。Project 保存继续只序列化已提交数据，不在底层持久化中弹编辑确认。

**工具组**　ROI 和 SG 智能标注共用分裂按钮。主按钮激活当前子工具，箭头展开可选工具，菜单中的勾选标记代表该组最近一次选择。首次使用 ROI 默认矩形，智能标注默认双阈值。SG 的 ROI 菜单与矩形并列提供环形（Annular）。选择 GrabCut 后主按钮显示 GC。Alt+T 直接选择双阈值。每组的选择保存在本机 QSettings 中，打开其他项目时沿用，不写入工作流。恢复选择不会自动进入绘制状态。

**环形 ROI**　SG 的环形 ROI 在原图坐标中编辑圆心、内半径和外半径，Apply、Apply All、Forward、Cancel、Delete 与矩形共用当前工具栏和样本筛选范围，但不支持 Auto Match。编辑环形时默认打开画布下方的实时预览，可通过 Preview 切换显示。Apply、Forward 和 All 提交后显示已保存的轮廓，Cancel 恢复原轮廓。点击已保存的轮廓时按该轮廓的形状重新进入编辑。预览使用 Core 的 `AnnularTransform` 与 `AnnularMap` 展开当前原图和标注掩码，预览不改动原图坐标中的标注、Mask、标注状态或持久化数据。环形与矩形参数按图像互斥持久化；SG 训练与推理按任务快照展开，环形参数不写入 AiMetaData。

**阈值参数记忆**：双阈值分割的 Keep thresholds and direction 勾选项保存低阈值、高阈值和区间内外选择。同一标注组件在后续 sample 中复用最近一次 Apply 确认的参数。取消弹窗保留已确认参数；取消勾选并 Apply 后，下次使用 128、255 和区间内选择。

**阈值帮助**：弹窗右上角的问号图标通过悬停提示说明像素赋值规则。选中像素使用当前类别，ROI 内其他像素使用背景；Cancel 保留当前 mask。

## 4. 持久化与生命周期

Workflow 的 TaskNode 配置保存有序 Class List、sample 和 Annotation。CL 图像标签、SG 的 run 标签与 OD 框标签均按该表保存数值编号。SG 通过 region_file 引用 `nodes/<workflow_id>/<node_id>/annotations/` 内的 Region 文件。空 Regions 使用空引用，由 annotation_state 区分纯背景和未完成 target。

OD 的 `bbox_comps` 直接保存于所属 Workflow 的 sample JSON，包含类别编号及 `x_center`、`y_center`、`width`、`height`。

每个 sample 同时保存完整有序 image_paths。binding 保存 bucket_capacity。它们构成最后验证的 bucket snapshot。source_node_id 只由当前 edge 决定。

Disconnect 保留 snapshot 和 Annotation。重连必须先通过 sample/bucket 比较。失败时不修改原标注。

确认删除或替换 DataNode 后，只清除当前连接 Task 的 samples 及其 Annotation、selection、split assignment 和 training-mask 关联。Classes、split_settings、preprocessing 和其他 Task 配置保留。持久引用成功移除后才删除对应 annotations/。

规则入口见 [node_identity.md](node_identity.md)。存储和导入见 [annotation-import-and-storage.md](annotation-import-and-storage.md)。完整 Dataset 生命周期见 [model-lifecycle-regulations.md](model-lifecycle-regulations.md)。

## Annotation 样本导出

工具栏 Export 导出当前筛选结果，未筛选时导出全部列表样本，结果为空时禁用。右键 Export 只导出选中行。右键未选中行时仅选中该行，右键选中行时保留多选。Ctrl 单击切换选择，Shift 单击选择区间，列表获得焦点时 Ctrl+A 全选可见行。这些操作保持画布编辑对象，普通单击切换样本。筛选隐藏的行退出选择。

两个入口共用导出窗口，显示样本数并选择 Native 或 LabelMe 和目标目录。格式限制见 [Annotation import and project storage](annotation-import-and-storage.md)。

## 后续执行队列的标注权限约定

训练或推理运行期间，标注页只允许浏览。禁止修改标注，包括绘制、删除、撤销、批量编辑及导入覆盖。队列与只读浏览的界面改造留到执行模块阶段实施。
