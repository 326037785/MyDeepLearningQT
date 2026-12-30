# ModelList、推理与 Dataset 绑定规范

## 1. 定义与归属

TaskNode 是模型、标注和推理结果的持久工作单元。Project 通过 Workflow 组织 Node 和连接。

```text
TaskNode
├── Task 配置
├── Dataset binding
│   └── sample -> Annotation
├── ModelList
│   └── ModelEntry
│       └── ModelWeight
└── Inference
    └── model_id + weight_id -> latest result
```

一个 DataNode 可以连接多个 TaskNode。每个 TaskNode 分别拥有 Annotation、ModelList 和 Inference。同类型 TaskNode 也使用独立清单和目录。

`workflow_id + node_id` 定位 Node。`task_id` 标识运行时 Task 实例。`sample_id` 标识完整 sample bucket。模型和权重使用 Core 的 model_id、weight_id。完整身份规则见 [node_identity.md](node_identity.md)。

## 2. ModelList

TaskNodeConfig 持有 Core 的 `jocelin::model::ModelList`。Training、Inference 和 Results 通过当前 TaskNode 访问同一份清单。

**ModelEntry**：一行表示一次独立训练或外部导入形成的逻辑模型。直接训练、Inherit、Transfer 均创建模型行，Pause、Resume 延续同一模型行。训练尚未生成权重时，模型行可以暂时没有权重。

**ModelWeight**：一个 branch 表示一份权重。权重转换向所属模型行添加 branch，并通过 parent_weight_id 记录来源。

**推理权重转换**从 Inference 模型行的 LibTorch 单元格发起。转换弹窗仅对当前模型行已有权重的格式置灰。删除后目标格为空时，按 Core 能力恢复 ONNX FP32 或 OpenVINO FP32 转换。ONNX 资产可用于可用的 CPU 和 CUDA GPU，OpenVINO 卡片显示固定的 `CPU / FP32`。后台转换通过 Core 数值校验后，在原模型行登记 inference branch 并保存 Project。从确认转换到模型列表刷新结束，持续显示同一个不可取消的进度条。转换或分支登记失败时清理本次产物。分支登记成功但 Project 保存失败时保留分支和文件，并提示重试保存。

推理时，CPU 和 CUDA GPU 共用同一份 ONNX 权重。Qt 根据 Core 报告的 Provider 与设备能力显示可用组合，由 Core 按本次选择建立 Session。

仅勾选一个只支持 CPU 的分支时（例如 OpenVINO），Inference 的设备列表自动切到 CPU，本次 Infer 使用 CPU。取消该分支勾选后，设备列表恢复此前的设备选择。

OpenVINO 分支的 `path` 指向 XML，`associated_files` 在 Project 和 Studio 模型包中记录同目录的 BIN 文件名。旧记录缺少该字段时按 XML 文件名推导同名 BIN。Project 重开时报告具体缺失文件，推理要求文件对齐全。Save As 随模型目录复制文件对，模型包往返和分支删除也按文件对处理。包含完整模型和归一化元数据的 Studio 模型包可以导入仅含 OpenVINO 权重的模型行。

**归一化设置**随模型权重确定。LibTorch 从 checkpoint 恢复 `normalize` 和三通道 `mean/std`。转换生成的 ONNX 和 OpenVINO 分支将来源设置保存在 `ModelWeight.normalization` 中，随 `model_list.json` 和模型导出包保存。派生分支使用自己的快照独立推理。

| 环节 | 设置时机与来源 |
| --- | --- |
| 新训练、继承、迁移 | 创建训练请求时读取当前 Task 的 normalize；mean/std 使用 Core AiConfig 的默认值，Qt 不再重复定义。Core 将实际使用的值写进 checkpoint。 |
| Resume | 恢复原 checkpoint 的归一化设置，保持同一次训练的一致性。 |
| 导入 LibTorch | 有 checkpoint metadata 时保留其设置；普通 state dictionary 使用本次 Task 设置，并在生成项目内权重时写入 checkpoint。 |
| 转换 ONNX 或 OpenVINO | 读取选中的来源 checkpoint，将其归一化设置复制到新权重说明。 |
| 保存、重开、模型包导入导出 | 原样保存和恢复权重说明，不按当前 Task 设置重算。 |
| 推理 | 选定权重后、构建本次运行对象和处理图片前恢复一次；整次推理的所有图片共用这份设置。 |
| 删除来源权重 | 派生分支从自己的权重和归一化快照独立推理。 |

Qt 创建推理请求时不覆盖模型的归一化设置。公共 preprocess 根据本次运行配置处理每张图片，网络层和后处理不再次 normalize。用户修改 Task 设置只影响后续新训练或缺少 metadata 的新导入，不改变已有权重。

Project 的 ONNX 权重说明要求 `normalization`。OpenVINO 推理和 Studio 模型包导入也要求这份快照。模型包使用 `weights` 数组，各分支明确提供 `role`。直接调用 Core 的外部 ONNX 消费者可以使用 `use_checkpoint_config=false`，明确提供自己的预处理参数。

外部 `.pt/.pth` 直接导入是独立的正式入口，用于接入经典网络的预训练权重。带 checkpoint metadata 时保留来源设置；普通 state dictionary 由用户指定模型规格，Core 按注册名称和形状匹配参数与 buffer，未匹配项保留初始化值，并生成项目内完整 LibTorch 权重。该入口不依赖模型包格式。导入时可选择登记模型的有序 Class Space：模型包已有完整类表时保留该表；否则用户可按实际输出编号组织类表，也可使用当前 Node 类表作为编辑起点。SG 的编号 0 固定为背景。登记的条目数量与模型输出类别数一致，名称非空且唯一。未登记时保留空类表，仍可作为 Transfer 来源。类别登记不修改 Node 类表或模型权重，不改变权重原始来源。

**Pipeline 与扩展边界**按训练或导入确定设置 → checkpoint 固化 → 转换复制到派生权重说明 → Project 或模型包保存 → 重开恢复 → 推理创建运行对象前读取一次 → preprocess 每图执行一次的顺序运行。整图和 Patch 的有效输入尺寸由 Core 按[网络输入尺寸规则](../../MyLibtorchLearning/docs/trainer-build-and-weight-loading.md#网络输入尺寸规则)确定。Qt 使用 Core 返回的有效尺寸，OD、ROD 沿用各自的模型约束。转换中的网络对象随该次工作结束，后续推理独立加载资产。ONNX 和 OpenVINO 共用权重说明、后台任务、保存、预处理和结果处理，各自用 Core 的原生实现构图和映射权重。

Core 的 `pipeline_contract` 覆盖来源设置恢复、缺失信息报错和显式请求参数。Qt 的 `weight_conversion_contract` 用分类和分割 checkpoint 验证 ONNX 与 OpenVINO 导出、登记和重开，并在 CUDA 可用时对照 ONNX 的 CPU 和 GPU 结果。OpenVINO 用例还覆盖 BIN 占名、缺失诊断、Save As、模型包往返和成对删除。项目存储与模型包共用归一化读写规则，推理启动时从选中的权重恢复设置。

处于 **Paused** 时，Qt 等当前完整 Epoch 返回后保留作业，继续锁定训练配置。Resume 在同一对象上执行下一轮。正常保存间隔仍然生效。

达到生效的总 Epoch 后，Qt 将作业标记为 **Completed**，登记已保存的 Best 供 Infer。

已有 checkpoint 时，进入 **Stopped** 前，Qt 等当前完整 Epoch 返回，保存最近完成轮次的 Last，并按已保存轮次的验证指标登记 Best。同一轮按间隔已成功保存的产物直接复用。首次周期保存前 Stop 会移除新训练的模型行及运行目录。自然结束时存在可用 checkpoint 则记为 Completed，缺少 checkpoint 则记为 Failed。

**继承与迁移来源**。Completed、Imported 和持有有效 LibTorch training weight 的 Stopped 模型可作为候选。无可用训练权重的行不能作为训练来源。

Training 允许勾选多个权重用于删除。仅勾选一个符合条件的训练分支时可将其作为来源。无勾选且未全选时，可通过 LibTorch 下拉框指定训练来源。全选删除目标不指定来源。多选权重后点击开始训练，提示“请选择想要继承/迁移的权重”并停止本次启动。

执行 **Resume** 时，当前内存中已暂停的作业从下一轮继续。停止后可通过 Last 恢复同一模型行。历史项目已登记 Last 的暂停行仍可恢复。Core 读取 Checkpoint 的原始总 Epoch 和保存位置，并从下一轮恢复训练。

**训练历史**：模型资产目录下的 `training_history.csv` 每个已完成 epoch 保存一行，包含轮次、训练 Loss、验证 Loss、Core Task 主指标名称和验证指标值。Training 页选中模型行时读取五列 CSV，绘制训练 Loss、验证 Loss 和验证指标。没有验证集时，验证 Loss 和验证指标值为空。磁盘 Resume 按 Checkpoint 位置延续同一模型的五列 CSV。Checkpoint 沿用恢复权重所在目录。执行日志写入本次运行目录。缺少 CSV 或表头不符时，模型显示空曲线。

TaskNode 的任务类型决定清单范围。各行以 Task、Capacity、Index 共同标识模型规格，并可保存不同的输入尺寸和类别 schema。每个 Task 与 Capacity 组合独立从 0 编号。Qt 选择、导入、读取及执行模型时校验完整规格。[模型规格表](inference_model_weight_handle.md#62-网络文件命名)

浏览器中的 Capacity 表示 model_scale。Dataset 的 bucket_capacity 表示单个 sample 的输入图片数。

### 继承学习与迁移学习

新训练固定当时的 Node Class List，用同一份表解释本次监督数据并登记模型的 Class Space。模型和模型包保存这份有序表。Resume 与推理按模型保存的表解释已有通道，Node 的类别 CRUD 只更新当前 Node 的类表及标注。[Class List 与标注规则](annotation_spec.md#class-list-与类别编号)

Qt 在训练请求发出前比较源模型和目标训练的有序 Class Space，按类别名称逐位比较，数量、名称和顺序一致才视为相同。UUID 仅在项目内使用。训练来源准入取决于可用权重及加载能力，不取决于 Class Space；类别关系只决定输出层是否参与参数匹配。SG、CL、OD 共用这套规则。

| 所选训练来源 | Qt 提交的加载决策 |
| --- | --- |
| 项目内训练模型，模型规格和 Class Space 一致 | Inheritance，严格加载兼容模型 |
| 导入模型或其他 Transfer 来源，Class Space 一致 | Transfer，加载所有兼容参数 |
| 已登记 Class Space，类别数量、语义或顺序有变化，包括同项目增类 | Transfer，类别输出层保留初始化，匹配其他参数 |
| Class Space 未登记 | Transfer，类别及框回归输出层保留初始化，匹配其他参数 |

Transfer 以目标网络为基准，按参数名称和 Tensor Shape 匹配。来源不决定类别输出层的匹配资格；已登记类别表的框回归输出不依赖类别顺序，可继续匹配兼容参数。

ModelList 和导出包保留原始来源及模型的 Class Space。导入和重新打包沿用原始来源。软件完成训练并保存新模型时，新模型具有本软件生成权重的身份，保存本次训练的有序 Class Space。旧导入记录沿用已保存的来源和 Class Space。来源字段仅描述模型原始来源，不参与类别空间匹配。无法读取或使用的权重报错。

Qt 将加载决策随训练请求提交。Core 执行策略、检查参数结构兼容性并报告加载结果，输出层的具体参数归属由模型实现维护。类别不一致时整层重新初始化，没有逐类别映射或重排。[Core 权重加载规范](../../MyLibtorchLearning/docs/trainer-build-and-weight-loading.md#23-迁移学习与继承学习的权重加载规范)

### 跨项目模型的推理类别对齐

**Internal First**。当前 Node 的 Class List 是唯一业务权威。Qt 依据该表准入模型，模型保留自身的训练通道顺序。

| 源模型 Class Space | 当前 Node 的推理与评估 | 训练 Transfer 的类别输出层 |
| --- | --- | --- |
| 类别及顺序完全一致 | 直接使用相同编号 | 加载兼容参数 |
| 类别完全一致，顺序不同 | 按类别名称进行完整双向编号置换 | 完整重新初始化 |
| 类别数量或语义不同 | Qt 拒绝发出请求 | 完整重新初始化 |
| Class Space 未登记 | Qt 拒绝发出推理请求；可作为 Transfer 来源 | 完整重新初始化，同时重新初始化框回归输出层（如有） |

预测展示时用模型编号映射到 Node 编号。若 Core 在模型类别空间中计算指标，Qt 在交付真值前将 Node 编号映射到模型编号。原始预测及权重仍按其模型类别表解释。例子见下表。

| 编号 | 源模型 | 目标 Node | 源模型编号 → Node 编号 |
| --- | --- | --- | --- |
| 0 | 猫 | 狗 | `0 → 2` |
| 1 | 狗 | 猪 | `1 → 0` |
| 2 | 猪 | 猫 | `2 → 1` |

编号对齐用于解释结果和准备指标输入。用该模型发起新训练时，仍按上一节的 Transfer 规则判断。若以后需要把权重的输出层重排到目标顺序，应单独确认规则，由 Qt 提供置换、Core 的具体模型执行。

### 执行期间的所有权（P3.1）

Studio 在主线程由 `ExecutionModule` 独占一份可选的 `ExecutionContext`。项目关闭、工作流切换和新任务提交通过同一个 `is_running()` 查询占用情况。界面接收编辑权限和运行状态通知，不依据按钮、模型状态或 Future 的完成状态推断能否开始下一次执行。

| 阶段 | 进入条件 | 允许的操作 |
| --- | --- | --- |
| 空闲 | 没有活动上下文 | 可提交一次训练、推理或转换 |
| 准备 | 取得执行权 | 校验、选择设备、构建请求，取消或失败时撤销本次准备 |
| 运行 | 切换到任务界面并提交后台工作 | 沿用当前任务的操作限制。训练暂停期间仍占用执行权 |
| 收尾 | 收到本次完成通知或启动失败 | 提交结果或回滚，释放临时资源，最后解除占用并恢复界面 |

每次提交生成进程内递增的执行编号。上下文记录项目、工作流、节点及模型标识，训练、推理、转换各自保留所需数据。一次执行独占自己的 Job 或 Watcher。回调绑定创建时的编号，核对当前归属后才能修改模型、日志和页面。保存项目可能替换图内数据，保存后按标识重新查找对象。训练和推理作业分别在安全边界处理暂停、继续和停止，执行层向页面发布当前状态。

训练启动失败时恢复先前的训练模型关联与状态。若已尝试保存运行态，回滚后再次保存。只清理本次创建的运行目录和已知文件，保留已有模型、权重及无法确认归属的内容。推理的运行中标记仅用于当前会话，失败时恢复原值，不清除工作流的其他修改。沿用结果暂存、提交与回滚规则。转换保持现有权重注册和失败清理逻辑。

执行编号和阶段不写入项目或 Core Meta。运行期间继续禁止切换项目、工作流和修改标注。

### 运行期间只读浏览（P3.3）

训练、暂停和推理期间，当前任务可在训练、推理和「标注」之间切换。运行期间的「标注」使用独立的只读视图，复用样本筛选、原图画布和模型详情。视图只读取当前 TaskNode 已保存的标注。SG 显示类别掩膜，OD 显示标注框，CL 显示分类标签。关闭标注显示后可查看原图。切换模型只影响详情，不改变运行模型或推理权重。

只读视图不绑定编辑器、撤销栈、ROI 编辑、类别管理、分区分配或模型管理命令。返回运行页保留进度和暂停状态。任务收尾后恢复常规导航，仍在浏览时尽量定位到同一样本。转换、项目切换、任务互斥及推理结果发布规则保持不变。

### 当前 TaskNode 的任务队列（P3.5）

训练和推理页底部共用一个可折叠的 Job Queue。收起时显示当前状态与等待数量，展开后显示任务、类型、状态、进度及操作。两页右栏将模型列表和系统资源分成两张卡片。训练启动按钮紧随参数区域。

- 当前节点串行执行训练与推理。等待项按提交顺序执行，可上移一位或取消。取消不创建模型、Run 或推理目录。队列仅保留在当前会话，转换不入队。
- 入队保存参数、设备、模型和权重标识以及推理样本范围。运行期间可以编辑下一次提交的配置，不能修改标注、数据集或管理模型。出队重新检查资源，按现有流程构建请求。完成、停止或失败均在提交或回滚后调度下一项。
- 暂停保留执行权。训练沿用 Epoch 边界及 Checkpoint 规则。单图推理出队后不可中断。多图推理在当前 batch 完成并排空写入后暂停或停止，暂停时可直接停止。最后一批已执行完则正常完成。
- 提前停止仅合并已成功写入的样本，其他样本保留上次结果，不发布本轮完整指标。写入失败仍回滚整次提交。

## 3. 推理结果与 UI 选择

Inference 属于 TaskNode。当前 Node 内的 `model_id + weight_id` 定位一份 latest result。同格式的多个 weight branch 分别保留结果。

Results 和 Annotation 的 ModelList 用于查看已保存结果。Inference 的 ModelList 用于勾选执行和删除目标。

- Model row 对应 model_id。
- Weight branch 对应 weight_id。
- Annotation、Inference、Results 共用 TaskWorkspaceService 的选择状态。Results 从该服务读取选择，并从当前 TaskNode 的 ModelList 取得模型名称和类别。
- Annotation 的 Models 页签可通过格式单元格或下拉框选择当前模型的权重。Annotation 的 Results 页签随之显示当前图片的结果。
- 在 Results 或 Annotation 选择 branch，或在 Inference 勾选至仅剩一份 branch 时，刷新该 branch 的结果。查看结果时保留 Inference 的勾选状态。
- 所选 branch 无结果时，显示空结果并清除 inference overlay。

Annotation 右侧使用 Classes、Models、Results 三个 Tab 组合现有视图。类别仍由任务标注组件维护，Models 使用当前 TaskNode 的 ModelList；Results 仅检查当前样本的推理结果，完整结果管理仍在第六阶段。Models 的格式单元格显示已有权重：没有权重显示 `—`，单个权重显示精度，多个权重在单元格内选择。选择只切换已有 `weight_id`，不转换精度、不创建模型或训练记录。

格式列用于分组。结果定位不依赖 weight_format、最近运行顺序或目录扫描。查看已保存结果不要求推理 executor 可用；执行仍受设备和 runtime 约束。

Inference 中，每个格式单元格的勾选框对应下拉框当前显示的 `weight_id`，切换下拉框时保留原 branch 的勾选。行首勾选框批量勾选或取消该模型行的所有 branch，包括下拉框里未显示的 branch。部分勾选时行首显示半选。只有勾选恰好一份 branch，且模型类别与当前 Node 完整匹配、有输入图片、所需资产齐全、当前设备和 runtime 支持时，Infer 才可用。缺少资产或不支持当前设备的 branch 仍可勾选删除。

ResultReference 保存 source_sample_id 和 Core typed Result。一个 bucket 内的图片记录由 Core image_path 区分。

Inference 的样本列表可按已分配的 split 和样本名称、路径或 ID 筛选。Ctrl/Shift 选择时只推理筛选结果中的选中图片；没有选中项时推理全部匹配图片。筛选不会修改 Task 的样本 Use 或 split。SG 推理保存 mask、color mask、heatmap 和结果数据，原图与结果的叠加在显示时生成，不额外保存 overlay 图片。

OD 的 LibTorch 分支支持选填批大小，默认逐图推理。OD / Nano / 00 和 OD / Nano / 01 均可从 LibTorch 分支转换为 ONNX 或 OpenVINO FP32。转换后的分支留在原模型行，推理逐图执行。设备可用性由 Core 运行时决定。

### Inference Filter

Filter 的 Task 类型由当前 Node 确定。配置保存在该 TaskNode 的 Core `AiConfig` 中，切换 Node 时读取对应 Node 已确认的配置。Reset 只将编辑值恢复为 Core 默认值；Apply 将编辑值写回当前 Node，用于下一次 Infer，不重新处理已有结果。

| Task | 控件 | `AiConfig` 字段 |
| --- | --- | --- |
| SG | Pixel confidence | `confidence_threshold` |
| SG | Region confidence | `min_component_confidence` |
| SG | Region area | `min_region_area`、`max_region_area` |
| SG | Aspect ratio | `aspect_ratio_range` |
| SG | Morphology、Iterations、Radius | `morphological_refine`、`morph_iterations`、`morph_radius` |
| CL | Confidence | `cls_confidence_threshold` |
| OD | Confidence | `od_confidence_threshold` |
| OD / Nano / 00 | NMS IoU | `od_nms_iou_threshold` |
| OD | Maximum detections | `od_max_detections` |

单值范围由控件约束，SG 的 Area 和 Aspect ratio 最小值不得大于最大值。关闭 Morphology 时禁用 Iterations 和 Radius。Radius 的默认值和最小值为 1；Qt 构造推理请求时将其换算为椭圆核尺寸 `2 × radius + 1`。Qt 将当前配置传入 `InferenceRequest::config`，Core 按任务应用过滤配置并记录本次生效的设置。OD / Nano / 01 使用 Top-K，结果中的 NMS IoU 为空。

Workflow 以 `sg_filter`、`cls_filter` 和 `od_filter` 保存对应 Task 的字段；未保存过滤设置时使用 Core 默认值。旧项目的 `sg_filter` 缺少 `morph_radius` 时使用默认值 1。SG 的 `max_region_area` 使用 int64 字符串保存，`aspect_ratio_range` 保存为最小值和最大值的数组。

`InferenceWorkspace` 根据当前 Task 从 [Task Filter 组合表](../src/modules/task/ui/filters/task_inference_filter.cpp)取得对应的 `InferenceFilterContent`，并绑定当前 Node 的配置。各 Task content 只负责自己的控件和字段映射；[InferenceFilterPanel](../src/modules/task/ui/filters/inference_filter_panel.h)负责折叠、Apply、Reset、错误显示和内容挂载。content 创建时由 `std::unique_ptr` 持有，加入 Qt 控件树后由 Qt 父对象管理。新增 Task Filter 时提供自己的 content 并加入组合表。

### SG 分块推理的修补模式

选中 SG 分块模型时，推理页在窗口尺寸下显示修补模式。切换档位立即写入当前 TaskNode，已提交的任务沿用提交时的档位。Workflow 的 `patch_repair` 保存 `light`、`medium` 或 `strong`，旧项目和新节点默认轻度。整图模型隐藏该控件并保留节点偏好。

Qt 在构建推理请求时按 Core 的有效窗口尺寸换算参数。现场工程师只选档位，仍可独立设置闭运算半径和迭代次数。连续差异阈值为 32 像素。水平接缝使用窗口高度计算半宽，垂直接缝使用窗口宽度。

| 档位 | 垂直接缝走向的单侧写回宽度 |
|---|---|
| 轻度 | 16 像素 |
| 中度 | 32 像素 |
| 强 | 对应边长的 20% 四舍五入，最小 32 像素 |

强档的下限保证小窗口下写回范围至少与中度相同。Core 依照[接缝修补流程](../../MyLibtorchLearning/docs/patch_segmentation/patch_dataset_plan.md#neat-接缝修补)处理全部候选，三档只改变写回宽度。模型权重和训练设置不保存档位。

## 4. 单个 branch 的替换

再次推理只更新所选 model_id + weight_id 下本次处理的图片。按样本 ID 和图片路径保留每张图片的最新结果，提交时一并保留其余图片的结果文件。筛选条件只保存在当前项目会话的页面中。

```text
保存普通 Project 状态
    -> 新推理写入 branch 旁的临时目录
    -> 准备 result.json、artifact 路径和 Workflow 引用
    -> 提交所选 branch
    -> 更新内存并清理临时目录
```

提交前，当前有效记录和文件保持可访问。推理失败保留该结果。提交失败时恢复其目录。其他 branch 和其他 Node 的结果保持不变。临时目录只服务这次文件替换。

Project 接收本次推理产出的结果，整理 artifact 路径后，将每条记录移入对应 TaskNode 的 `ResultReference`。branch 格式读取该 Node 的 `ModelWeight`。

### P3.2 推理结果异步落盘

每次推理在 InferenceJob 内使用一个独立的写入线程。Core 在完成单个样本的后处理、坐标恢复和指标统计后移交写入操作。写入端按提交顺序保存该样本的文件并追加报告。最多允许一个写入操作在途。推理可同时计算下一张，到下一次提交时若前一张未写完则等待，不累积待写图像。

最后一次写入成功后才汇总结果并进入已有的分支提交流程。计算或写入失败时先等在途写入结束，再由执行模块清理本次暂存目录。写入端不访问项目、界面或推理网络。运行中的单张预览不修改已发布分支。

批次耗时从开始推理计到提交本批最后一张，包含等待前次写入的时间。最后一批还包括最后一张写入完成的等待。进度不表示单张文件已发布。比较整体性能时使用相同数据、模型和保存选项下从推理开始到提交完成的总耗时。

### 逐张刷新（P3.4）

推理页左侧样本列表和只读标注页各自保留当前浏览位置。按本次执行的模型、权重和原图路径查找结果。本轮单张写入成功后，优先显示新结果，包括有效的空预测。尚未完成或不在本次推理范围的图片继续显示相同分支的历史结果。没有历史记录时只显示原图和已有标注。

写入通知按执行编号和节点校验，临时索引仅保存分割掩膜路径、分类热图路径与类别或检测框。页面按需加载当前图片的覆盖层，其他样本到达不切图、不抢焦点、不重置视口。浏览不改变本次提交范围。完成后移除临时索引，使用正式提交的分支，失败时回到原分支。

## 5. 存储与恢复

```text
nodes/<workflow_id>/<node_id>/
├── annotations/<encoded_sample_id>.regions.json
├── models/model_list.json
└── inference/<model_id>/<weight_id>/
    ├── result.json
    └── prediction artifacts
```

model_list.json 保存 models 和 next_number。Workflow 保存 binding，以及结果的 model_id、weight_id 引用。完整结果写入对应 branch 的 result.json。

**正常加载**：ProjectManager 读取合法 model_list.json，核对当前 TaskNode 的 Model、Weight 和 inference 引用。结果目录和输出 artifact 位于对应 branch 内。UI 按当前选择加载结果。

**权重缺失**：ProjectManager 保留 ModelEntry、ModelWeight 和 inference 引用，向 Qt 返回缺失的 model_id、weight_id 和路径。模型的全部 weight 文件缺失时，诊断将该模型标为完全失效。Project 进入可读状态，Qt 按权重文件可用性开放训练和推理操作。

**清单缺失**：ProjectManager 为该 TaskNode 创建空 ModelList，保留 inference 引用，并向 Qt 报告 model_list.json 缺失。

**清单非法**：ProjectManager 拒绝加载 JSON 损坏、字段非法、ID 冲突或生命周期元数据非法的 model_list.json，并报告具体错误。

**清理确认**：Project 打开成功后，Qt 汇总缺失项并提示“模型资产已经不存在，现有推理结果依赖这些模型”。用户确认后，Qt 按第 9 节的删除规则清理并保存；用户取消后，Project 保留当前数据和文件。

**缺失清单的保存**：用户保留孤立 inference 引用时，普通保存保留 model_list.json 的缺失状态；用户确认清理后，Project 保存空 ModelList。

Save As 保留 Workflow、Node、sample、Model 和 Weight 身份，重定位内部资源路径。外部资源沿用外部引用。保存与路径规则见 [project_spec.md](project_spec.md)。

## 6. Binding 与 detached Task

TaskDatasetBinding 的 samples 保存 sample_id 和完整有序 image_paths。binding 的 bucket_capacity 保存最后验证的 bucket 配置。这些字段共同构成 binding snapshot。

source_node_id 只表示当前 Dataset edge。没有 edge 时为 0，不作为历史来源持久化。

Fresh binding 的 samples 为空，bucket_capacity 为 0。它可以直接 connect，再普通 synchronize。验证过的空 Dataset 仍保留正数 bucket_capacity。

Detached Task 没有 Dataset edge，保留最后验证的 binding snapshot。Annotation、Inference、ModelList 和 weights 也保留。之后删除原 DataNode 不影响该 Task。

## 7. 重连

```text
候选 Dataset + detached binding snapshot
    -> 比较 sample_id 集合、每个 bucket 的完整有序 image_paths、bucket_capacity
        -> 一致：connect -> synchronize / refresh_quality
        -> 不一致：拒绝 edge，保留 binding、Annotation、Inference
```

路径按现有 Project/runtime 规则规范化。sample 的排列顺序不影响集合比较；同一 bucket 内图片的数量和顺序必须一致。

Rebind validation 只判断绑定是否相同。文件缺失、损坏输入和任务兼容性由既有 quality 流程处理。断线期间，同步和界面刷新保留已有标注与划分，不重新解释其有效性。

## 8. 删除和替换 DataNode

追加 Dataset 图片时，新图片排在现有 inventory 末尾，保留已有 sample 的元信息、标注、划分和推理结果；新增 sample 使用默认元信息（Unassigned，界面按 Test 展示，未标注），不触发自动重新划分。划分由用户主动执行。

删除和替换操作只影响当前 edge 连接的 TaskNode。

```text
列出受影响 TaskNode -> 用户确认
    -> 清除 sample binding 和 Inference 引用并成功保存
    -> 清理这些 Node 的 annotations/、inference/
    -> 删除 DataNode，或写入新 Dataset 并普通 synchronize
    -> 保存并刷新界面
```

取消后，topology、内存和文件保持不变。清理的内容和保留的内容如下：

| 内容 | 行为 |
| --- | --- |
| Sample binding、Annotation、sample selection、split assignment、training-mask 关联 | 清除 |
| Binding bucket_capacity | 置为 0，使 binding 成为 fresh |
| Inference results、状态、输入和输出路径关联 | 清除 |
| Classes、split_settings、preprocessing、其他 Task 配置 | 保留 |
| ModelList、weights | 保留 |
| Detached Task 的资产 | 保留 |

文件操作限定在当前 Workflow 内受影响 TaskNode 的 annotations/ 和 inference/。原始图片和外部 training masks 保留。文件清理失败时报告具体路径。

Annotation package import 显式提供接收 Task 的新类别和标注。它保留该 Task 的 split_settings 和 preprocessing。其他当前连接的 Task 清除旧 samples 和 Inference，保留自己的类别配置，再同步新 samples。

## 9. 模型与权重删除

**勾选删除**。Training 与 Inference 按勾选的 `model_id + weight_id` 清理 branch 及对应结果。行首勾选覆盖整行权重，包括下拉框中未显示的 branch。部分勾选时行首显示半选。删除全部权重时同时删除该模型行。

**顶部全选**。Training 和 Inference 的顶部“全选”作用于当前 TaskNode 的整个 ModelList。全选后点击删除并确认，会清除所有模型行（含空行）、全部 branch 及相关推理结果。修改单个 branch 或行首勾选后退出整表全选。

**右键删除**：模型名称和权重单元格均可打开右键菜单。删除单元格清理当前选中的 branch；删除整行清理该 ModelEntry 的全部 branch，有权重和无权重的模型行均支持整行删除。删除操作先确认，再复用既有资产和 inference 清理流程。

**删除 ModelEntry**：应用删除模型行、模型资产、该 model_id 的全部 inference records 和 inference/<model_id>/，并清除对应 training_model_id。

**删除 ModelWeight**：应用删除该 weight branch、对应资产、model_id + weight_id 的 inference records 和 inference/<model_id>/<weight_id>/。其他 branch 及其结果继续保留。应用清空直接子 branch 的 parent_weight_id，保留模型原训练状态；删除最后一个权重时，按删除 ModelEntry 的规则清理整行及关联资产。

**清空 ModelList**：应用删除当前 TaskNode 的全部模型行、模型资产、inference records 和 inference/，并清除 training_model_id。

**缺失资产清理**：缺失单个 weight 时，应用执行单个 ModelWeight 删除；模型的全部 weight 文件缺失时，应用删除整个 ModelEntry；model_list.json 缺失时，应用保持空 ModelList，并清理该 TaskNode 下失去模型引用的全部 inference。

**删除收尾**：ProjectManager 协调当前 TaskNode 的删除与保存，Qt 更新当前 Model/Weight selection。ModelList 和 Workflow 引用共同记录删除结果，其他 TaskNode 保留各自资产。

相关定义见 [project-overview.md](project-overview.md)。Annotation 的任务语义见 [annotation_spec.md](annotation_spec.md)。
