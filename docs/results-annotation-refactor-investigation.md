# Results 与 Annotation 功能重构前的静态调查

本轮仅做静态调查：未修改代码、未编译、未运行测试。
路径约定：Qt 路径相对 `MyDeepLearningQT/`，Core 路径相对当前工作区的 `MyLibtorchLearning-workbench/`（文档中的 `../MyLibtorchLearning` 指向同一后端仓库）。行号基于当前版本（Qt `0a074b6`，Core `0545a4b`）。

## 1. 现有架构与关键数据流

### 1.1 所有权与状态

- 每个 `TaskNodeConfig` 持有任务配置、`TaskDatasetBinding`、Core `ModelList` 与 `TaskRuntimeState`；推理结果按 `model_id + weight_id` 保存在 `runtime.results`（`src/modules/workflow/model/workflow.h:135-162`）。
- `ResultReference` 保存 `source_sample_id`、Core typed Result 和可选的 `inference_time_ms`；`InferenceResultSet` 保存 model/weight、结果目录、CL 聚合指标、样本结果列表和 OD 的 `detection_metrics`（`src/modules/workflow/model/workflow.h:135-150`）。
- 模型/权重选择不在持久化字段中，而是 `TaskWorkspaceService` 的运行时成员 `selected_model_id_` / `selected_weight_id_`，由 Annotation、Inference、Results 共用；切模型或选权重都调用 `select_inference_model` / `select_inference_result` 并触发 `inference_selection_changed`（`src/modules/task/application/task_workspace_service.cpp:764-780`；`src/modules/task/ui/task_workspace.cpp:527-529`）。
- `TaskWorkspace::bind` 重新创建 service，`refresh_models` 会在当前选择失效时回退到第一个模型及其第一个权重（`src/modules/task/ui/task_workspace.cpp:547-564`）。因此选择状态只在当前 `TaskWorkspace` 生命周期内共享，重新进入节点会重新推导。
- 结果持久化按 branch 写入 `nodes/<workflow_id>/<node_id>/inference/<model_id>/<weight_id>/result.json`；Workflow 只保存 result 引用，打开项目时回填（`src/modules/workflow/storage/workflow_document.cpp:1057-1067,1380-1400`；提交路径 `src/modules/project/application/project_manager.cpp:650-760`）。

### 1.2 Results Page 现状

文件与类集中在 `src/modules/task/ui/pages/results_workspace.{h,cpp}`，`ResultsWorkspace` 同时负责布局、选择、指标、表格、图像预览、明细和导出（`results_workspace.h:25`，构造函数 `results_workspace.cpp:70`）。

当前从上到下、从左到右的结构：

1. 顶部操作：**Open folder**、**Export**（`results_workspace.cpp:74-86, 587-622`）。
2. **Model/Weight 区域**：
   - 复用完整 `ProjectModelBrowser`（objectName `resultsProjectModelBrowser`），关闭管理动作和详情，但开启模型勾选与权重单元格选择（`results_workspace.cpp:88-111`）。
   - 下方另有一个独立 `QComboBox` `resultsWeightBranch` 显示同一批权重（`results_workspace.cpp:113-123`）。
   - 两个控件都只把选择写回 `TaskWorkspaceService`，并触发 `refresh()`。
   - 模型行/权重单元格的选择信号直接来自 `ProjectModelBrowser` 的表格点击与下拉框 `activated`（`src/modules/task/ui/models/project_model_browser.cpp:152-181, 679-705`）。管理动作由 `management_actions_enabled_` 开关控制：关闭后隐藏删除按钮、拦截右键管理菜单，并且不创建转换按钮（同文件 `47-71, 185-211, 485-490, 640-652`）。因此 Results 只是借用了 ModelList 的浏览/选择外壳，管理功能并未与选择逻辑硬绑定；Training 与 Inference 页继续提供导入、导出、删除、清空，Inference 还提供权重转换（`src/modules/task/ui/pages/training_workspace.cpp:643-681`；`src/modules/task/ui/pages/inference_workspace.cpp:278-333`）。
3. **全局指标摘要**：`taskResultsSummary` 内的 Precision / Recall / F1 / benchmark 标签（`results_workspace.cpp:125-151`）。
4. **空状态**：`taskResultsEmptyState` 与 `taskResultsState`（`results_workspace.cpp:153-172`）。
5. **主体三栏 `taskResultsContent`**：
   - 左栏 `taskResultsTable`：当前是 4 列的 `QTableWidget`，按 `result_set->samples` 逐条记录填充 Sample / Prediction / Confidence / Area（Area 仅 SG 有值，CL 显示 —，OD 隐藏），无筛选、无排序、无指标列（`results_workspace.cpp:180-201, 421-473`）。
   - 中央预览：`ImageResultCanvas` / `ClassificationCanvas` + 图层复选框 `overlay_layer_`（`results_workspace.cpp:203-230`）。
   - 右栏 `resultsDetailPanel`：样本文字摘要与 SG 混淆矩阵 `resultsConfusionMatrix`（`results_workspace.cpp:232-275`）。

刷新链路：`set_service` / `set_models` / `refresh` 填充权重下拉和模型控件；`refresh_selected_result` 重画摘要和样本表；表格 `itemSelectionChanged` 调用 `refresh_sample_detail` 更新右栏与画布（`results_workspace.cpp:299-585`）。表格行顺序跟随 `result_set.samples` 的推理/合并顺序；`record_inference_result` 会把本次新记录放在前面，再把未覆盖的旧记录追加到后面（`task_workspace_service.cpp:1683-1703`），因此既不是 binding 样本顺序，也不是稳定排序结果。

几个影响重构的现状：

- Results 没有自己的样本筛选状态。CL 的全局指标直接把 `InferenceWorkspace* inference` 当作用域来源，读取 Inference 页当前的 `visible_paths()`（`task_workspace.cpp:108-110`；`results_workspace.cpp:394-398`；`inference_workspace.cpp:80-88`）。这使 Results 的指标取决于另一个页面的筛选/搜索，而不是 Results 自身的数据范围。
- SG 的摘要标签在 `refresh_selected_result` 中先显示 `—`，表格 `selectRow(0)` 后由 `refresh_sample_detail` 改成当前选中样本的 P/R/F1；即 SG 当前显示的是单样本指标，不是全局指标（`results_workspace.cpp:349-474, 476-512`）。
- OD 摘要直接读取持久化的整次推理 `detection_metrics`，不随任何列表面板筛选变化（`results_workspace.cpp:405-420`）。
- Results 的单样本预览和 Detail 与 Annotation 的当前样本显示、结果叠层高度重叠；移除后 `ImageResultCanvas`、`ClassificationCanvas` 仍被 Inference / Annotation 使用，不应删除类本身（`inference_workspace.cpp:768-845`；`annotation/cls/classification_annotation.h:28`）。

### 1.3 指标计算、持久化与数据集划分

- Core 推理服务在一次 job 内累计指标：CL 记录 `predicted_classes` / `target_classes`，结束时调用 `result::cls::evaluate_scope`；OD 使用 `OdMetric(num_classes, RuntimeMode::Infer)` 累计；SG 只把评估结果写进每个 `SgResult::metrics`，job 级返回 `std::monostate`（`../MyLibtorchLearning-workbench/inference/inference_service.cpp:144-146, 354-369, 403-404, 436, 446-456`；`inference_service.h:49-70`）。
- Qt 的 `TaskWorkspaceService::record_inference_result` 把 Core report 拆成 `ResultReference`，按图片绝对路径关联源样本和推理耗时；同时保存 CL 的 `aggregate_metrics`、OD 的 `detection_metrics`（只搬 `MetricResult::values`），最后对 CL 重新调用一次 `classification_metrics(set)` 覆盖聚合指标（`task_workspace_service.cpp:1608-1710`）。
- `classification_metrics` 是 Qt 层当前唯一的指标重算入口：它要求模型 Class Space 与当前 Task 匹配，按名称置换类别编号，收集 `selected && annotated && class_label` 合法的样本作为真值，再按 `ResultReference` 和可选的图片路径集合组成 predictions/targets，调用 Core `evaluate_scope`（`task_workspace_service.cpp:1578-1606`；类别置换 `45-72`、`inference_class_space_matches 1140-1144`）。
- 数据持久化：CL 只持久化 `ClsScopeMetrics` 的 available/precision/recall/f1/accuracy；OD 持久化 `detection_metrics` 的键值集合；SG 持久化每个样本的 `available/precision/recall/f1/mean_iou/confusion_matrix`（`workflow_document.cpp:586-607, 651-675, 708-722, 772-780, 885-901`）。`ResultReference::inference_time_ms` 已写入和读取 result.json，但当前没有任何界面展示或排序使用（`workflow_document.cpp:703-704, 798-807`；`task_workspace_service.cpp:1651-1676`）。
- 耗时语义：`InferenceJob` 按批计时，把该批总耗时除以批内图片数后写入批内每张图片（`src/modules/execution/integration/inference_job.cpp:66-73`）。batch size > 1 时这是批平均每图耗时，不是单图独立延迟；旧记录可缺少该字段。
- 数据集划分：划分保存在 `TaskSampleBinding::split`，`SampleFilter` 把 `unassigned` 当作 `test` 处理（`sample_filter.cpp:122-126`；`normalized_split` `task_dataset_binding.cpp:66-72`）。当前没有按 split 的推理指标聚合；训练侧仅有每 epoch 的验证集主指标写入训练历史 CSV，Training 页读取展示（`src/modules/task/ui/pages/training_workspace.cpp:71-107, 200-224`）。Core 有 `evaluation::evaluate_dataset`，但 Qt 没有调用路径（`../MyLibtorchLearning-workbench/evaluation/evaluation_service.h:35`）。派生验证集只存在于训练请求内部，不改变绑定的 split 值。

### 1.4 样本筛选与关联

- 共享筛选状态 `SampleFilterState` 只有 splits / classes / search，`TaskSampleFilters` 为 Annotation、Split、Inference 各存一份，放在 `TaskWorkspace::filters`，由 `NodeWorkspace` 按 `{workflow_id, node_id}` 在页面重建时保存和恢复，不写入项目文件（`src/modules/task/ui/samples/sample_filter.h:14-25`；`src/modules/task/ui/task_workspace.h:42-43`；`src/modules/workflow/ui/node_workspace.h:80-81`；`node_workspace.cpp:122-124, 343-347`）。
- `SampleFilter` 的规则：split 为空则全部；类别为空则全部；类别筛选基于标注真值，未标注样本在设置类别筛选时被排除；CL 用 `class_label`，OD 任一边框类别命中，SG 忽略背景类 `0`（`sample_filter.cpp:88-152`）。
- `SampleBrowser` 是带缩略图的 `QListWidget`，负责按当前 filter 隐藏行、保持当前行/锚点、提供上一/下一可见样本和右键 split/扩展菜单（`sample_browser.cpp:77-169, 204-266`）。它按 entries 的既有顺序显示，没有排序能力；`set_current_sample_id` / `set_current_source_index` 使用静默 `setCurrentRow`，只改选中行，不触发 `current_requested`，因此不会加载目标样本（`sample_browser.cpp:224-246`）。
- Results 当前完全没有使用 `SampleFilter` 或 `SampleBrowser`，也没有 `results` 的 filter state；表格仅按结果列表逐行显示。当前 Qt 代码没有使用 `QSortFilterProxyModel` 或表格排序机制，Results 的指标排序需要在表格行数据层实现稳定排序和显式数值排序键（包含空值处理），不能依赖 `QTableWidget` 默认文本排序。
- 关联键：`ResultReference.source_sample_id` 关联 `TaskSampleBinding.sample_id`；`record_inference_result` 通过 `binding.samples` 的 `image_paths` 建立图片绝对路径到样本的关联（同一路径只记第一个样本），`ResultsWorkspace` 用 `task_sample_index` 取显示名、用 `ResultReference.result.image_path` 定位图像记录（`task_workspace_service.cpp:1631-1650`；`results_workspace.cpp:432-448`）。`SamplePresentation` 提供 `image_display_name`、`task_sample_for_path`、`sample_image_tooltip` 等共享函数（`src/modules/task/presentation/sample_presentation.h`）。
- 类别编号存在两套空间：Node 的 `binding.classes` 是标注/筛选权威，模型结果使用 `model->classes`，跨空间时由 `class_permutation` 置换（`task_workspace_service.cpp:45-72, 1140-1144`）。新 Results 的类别筛选若要同时支持真值类别和预测类别，需要明确使用哪套编号并复用置换，不能直接把两边编号比较。

### 1.5 Annotation 当前右侧与刷新

- `TaskWorkspace::build_annotation_page` 为三种任务各建一个 `QTabWidget` inspector，并在其中插入共享的 Models 页签；各任务编辑器的 Results 页签由 `annotation_results_tab` 创建（`task_workspace.cpp:221-358`；`annotation_panels.cpp:42-53`）。最终页签顺序都是 Classes / Models / Results。
- Results 页签目前只是一个 `QLabel`（objectName 分别为 `classificationAnnotationResultDetails`、`odAnnotationResultDetails`、`segmentationAnnotationResultDetails`），由各编辑器直接写文本（`annotation_panels.cpp:42-52`；`classification_annotation.cpp:493-513`；`detection_annotation.cpp:429-445`；`segmentation_annotation.cpp:1832-1880`）。
  - CL：`update_review_state` 只显示 Prediction / Confidence / Ground truth，不显示全局性能或混淆矩阵；当前样本结果由 `refresh_inference_result` 按 sample_id + image_path 过滤（`classification_annotation.cpp:360-391`）。
  - OD：`refresh_prediction` 在当前 `service_->selected_inference_result()` 中按 `source_sample_id` 找第一条记录，画框并显示 `detection_result_summary`（检测数、置信度阈值、NMS IoU、max detections）（`detection_annotation.cpp:429-445`）。
  - SG：`refresh_inference_layers` 按 sample_id + `sample.image_paths.front()` 过滤，显示 Confidence、Predicted area、Mean IoU、Precision、Recall、F1 并叠加预测；已有混淆矩阵只存在于 `SgResult::metrics`，Annotation 尚未显示矩阵（`segmentation_annotation.cpp:1832-1880`）。
- 模型/权重与当前样本刷新：`TaskWorkspace::bind` 设置 `service_->inference_selection_changed` 回调，统一刷新 Inference、Results 和 Annotation（`task_workspace.cpp:530-537`）；`refresh_inference_result` 根据任务类型调用 OD 的 `refresh_prediction()` 或 CL/SG 的 `set_inference_result`（`task_workspace.cpp:650-691`）。切换当前样本由各编辑器通过 `SampleBrowser::current_requested` → `load_row` / `load_sample` / `load_index` 自行处理（`classification_annotation.cpp:326-328,442`；`detection_annotation.cpp:263-270,363`；`segmentation_annotation.cpp:1656-1661,1963`）。各任务内部样本索引含义并不完全一致：CL 和 SG 的编辑器使用过滤后的内部列表索引（CL 的 entry `source_index` 为过滤后行号，SG 为 entries 序号），OD 使用 `binding.samples` 索引（`annotation_samples.cpp:18-27`；`segmentation_annotation.cpp:1767-1800,1963-1990`；`detection_annotation.cpp:335-390`）。这会影响“按 sample_id 定位”的实现。

### 1.6 页面导航与现有入口

- `TaskWorkspace` 持有六个步骤按钮和 `QStackedWidget`，`activate_step(Step)` 执行切换前确认、页面刷新、Annotation 过滤重施等逻辑（`task_workspace.cpp:742-788`；`task_workspace.h:42-50`）。
- `NodeWorkspace` 已有跨步骤跳转先例：`show_inference()` 调用 `task_workspace_->activate_step(Step::Inference)`（`node_workspace.cpp:111-114`），由 `WorkflowModule` 在节点操作菜单点击 Infer 时依次打开节点工作区并跳转（`workflow_module.cpp:251-258, 809-820`）。目前没有 Results → Annotation 的入口或参数接口。
- 在同一个 `TaskWorkspace` 内，Results 和 Annotation 共享同一个 service 与模型/权重选择；不需要重新设计同步。外部从 Workflow 打开节点时，`openNodeWorkspace` 会重建 `NodeWorkspace` 页面，`TaskWorkspace::bind` 重新创建 service，选择状态会回到默认第一模型/权重；如果未来需要跨节点/重开保持，另需明确，不属于本轮拟议的最小联动。

## 2. CL、OD、SG 现有指标能力及数据缺口

| 任务 | Core 已计算/返回 | Qt 现有计算与展示 | 已持久化但尚未展示 | 数据足够、尚未实现 | 缺少数据或需要 Core 接口/定义 |
| --- | --- | --- | --- | --- | --- |
| **CL** | 每样本 `ClsResult`：`predicted_class`（-1 表示置信度拒绝）、`confidence`、`probabilities`、阈值/pass/interest、heatmap；job 级 `ClsScopeMetrics`（accuracy、macro P/R/F1），由 `evaluate_scope` 计算（`../MyLibtorchLearning-workbench/Result/cls/cls_result.h:15-40`；`metric/cls/cls_metric.h:8-14`；`Result/cls/cls_result.cpp:22-68`） | `TaskWorkspaceService::classification_metrics` 按当前模型类别置换、当前绑定真值和可选图片路径重算 `ClsScopeMetrics`；Results 显示 Accuracy/P/R/F1；Annotation 只显示当前样本 Prediction/Confidence（`task_workspace_service.cpp:1578-1606`；`results_workspace.cpp:394-403`） | 结果集里的 `aggregate_metrics` 已保存但 Results 不用它展示；`ClsResult.probabilities`、阈值/pass/interest 中的部分字段已有但未在列表展示；全局性能未进入 Annotation | 按 split 过滤后重算全局指标（按 split 选择真值/样本子集再调用同一 `evaluate_scope`）；每样本“预测是否正确/置信度”可直接由 predicted + 真值推导；按指标/耗时排序 | **类别级指标和混淆矩阵缺失返回接口**：`evaluate_scope` 内部构造 `num_classes+1`（含拒绝列）的混淆矩阵，但只返回 4 个标量；需要 Core 返回矩阵/按类指标或新增评估接口，Qt 不应重写口径。未标注样本现有逻辑直接排除（`target < 0` 跳过） |
| **OD** | 每样本 `OdResult`：`detections`（class_label、box、score）、source_size、阈值、NMS IoU、max detections；job 级 `OdInferenceResult::metrics`（inference 模式：TP/FP/FN、IoU>=0.50 的 P/R/F1、`false_positives_per_negative_image`）（`Result/od/od_result.h:9-25`；`metric/od/od_metric.cpp:190-214`） | Results 摘要显示整次推理的 `detection_metrics`（TP/FP/FN、P/R/F1、FP/负样本），表格显示检测数/最高置信度，Detail 显示阈值摘要；Annotation 当前样本只画框和阈值摘要（`results_workspace.cpp:405-445, 476-585`；`detection_annotation.cpp:429-445`） | `detection_metrics` 的 `match_iou_threshold` 等键；每个检测的类别/坐标/分数在列表未展示；无每样本指标可展示 | 若补充 Core 评估入口，可用已持久化的 detections + binding 标注按样本/子集调用 `OdMetric(RuntimeMode::Infer)` 重算 TP/FP/FN、P/R/F1、FP/负样本；样本检测列表可按类别/分数排序 | **每样本指标未计算/未保存**；**类别级指标**在 `OdMetric` 内部有 per-class 统计但 inference 结果只输出总值，没有访问器/输出；没有混淆矩阵定义；按 split 聚合需先有 scoped 评估入口。**ROI 裁剪语义**：Core 推理时会在裁剪 ROI 下裁剪 GT 后再匹配（`inference_service.cpp:348-369`），Qt 直接用 binding 原始框重算会改变口径。未标注样本不进入 OD 指标（`target.available` 才 update）；空目标样本作为负样本参与 FP/负样本统计 |
| **SG** | 每样本 `SgResult`：components（类别、区域、面积、置信度、各项 pass/interest）、mean_confidence、predicted_area、`metrics`（available、P/R/F1、mean_iou、原始像素混淆矩阵 `[target][pred]`）；`evaluate_target` 在 `annotation_state == annotated` 时计算（`../MyLibtorchLearning-workbench/Result/sg/sg_result.h:26-97`；`Result/sg/sg_result.cpp:314-340`；`metric/sg/sg_metric.h:12-23`） | Results 的 SG 摘要/Detail 实际展示当前选中样本的 P/R/F1/Mean IoU 和混淆矩阵（矩阵只在 Results 右侧）；Annotation 的 Results 页签展示当前样本指标文字，无矩阵；表格显示 mean_confidence/predicted_area（`results_workspace.cpp:476-545`；`segmentation_annotation.cpp:1856-1867`） | 每样本 `components` 详细字段、`present_labels` 未在列表展示；每样本 `metrics` 已在 result.json 中，Annotation 当前样本可直接复用；混淆矩阵已持久化但只在 Results Detail 展示 | 数据集/split 级精确指标可由各样本的原始像素混淆矩阵按样本求和后统一计算（不是对样本 P/R/F1 求平均）；按类指标可由矩阵和模型类别名推导；每样本指标可直接用于筛选/排序 | **缺少 Core 的“从已存混淆矩阵汇总/评估”接口**：Core 的 `ConfusionMatrixAccumulator` 只有从预测/真值累加的入口，没有从已有矩阵构造摘要的接口；若 Qt 自行重写数列公式会复制 `macro`/`mean_iou` 口径（`metric/confusion_matrix.cpp:52-98`）。未标注样本不调用 `evaluate_target`，`metrics.available == false` 且矩阵为空；已标注纯背景样本会得到 available 的有效矩阵。矩阵以模型输出类别数为维度，背景类参与宏平均 |

共性补充：

- **Train / Validation / Test 级性能**：当前没有任何按 split 的聚合入口或持久字段。CL/SG 可在 Qt 选择样本子集后调用 Core 的单次评估/矩阵汇总实现；OD 需要 Core 暴露按子集评估入口。`unassigned` 在现有 `SampleFilter` 中归入 Test；派生验证样本不是绑定的独立 split。若只基于已持久化推理结果聚合，必须同时定义“某 split 没有推理结果/没有标注”时的空值语义，不能把样本指标简单平均当作数据集指标。
- **混淆矩阵来源**：SG 已有每样本原始像素矩阵；CL 在 Core 内部计算后被丢弃，需接口扩展；OD 当前指标体系不是混淆矩阵模型，需先决定产品是否真的需要 OD 矩阵，否则不要把 OD 强行映射为分类矩阵。
- **`ResultReference::inference_time_ms`**：已持久化、已恢复，当前没有读取展示或排序；缺失为合法状态，排序时需要定义缺失值位置；多图样本按图片记录分别保存，batch > 1 时是批平均每图耗时。

## 3. 组件处置清单

| 处置 | 组件 / 位置 | 具体结论 |
| --- | --- | --- |
| **保留** | `TaskWorkspaceService`（`src/modules/task/application/task_workspace_service.*`） | 继续作为当前 TaskNode 的唯一模型/权重选择源和结果关联源（`selected_model_id_` / `selected_weight_id_`、`selected_inference_result()`）。不建立第二套选择状态。 |
| **保留** | `ResultReference` / `InferenceResultSet`（`workflow.h:135-150`）与 `result.json` 存储 | 现有结果数据已包含 CL/OD/SG 样本结果、聚合指标、混淆矩阵、耗时；无需因新布局新建持久化协议，除非第 2 节的 Core 指标接口决策要求扩展结果字段。 |
| **保留** | `ProjectModelBrowser`（`src/modules/task/ui/models/project_model_browser.*`） | 继续服务 Training（管理/选择）、Inference（勾选执行/删除/转换）和 Annotation 的 Models 页签；不再服务 Results。其管理动作与选择动作已有开关分离，无需为 Results 改造。 |
| **保留** | `ImageResultCanvas`、`ClassificationCanvas`、`MaskCanvas`、`DetectionCanvas` | Results 删除预览后它们仍由 Inference/Annotation 使用，不能删除。 |
| **保留** | `SampleFilter`、`SampleBrowser`、`sample_presentation.h`、`annotation_samples.*` | 复用 split/class 过滤规则、缩略图、样本显示名/tooltip、路径到样本的查找。Results 需要指标过滤/排序时应扩展现有表格行逻辑，而不是复制一份样本来源。 |
| **保留** | `result_presentation.h`、`detection_result_presentation.h`（`present_detections`、`detection_result_summary`、`prediction_overlay_from_result`） | Annotation 的预测叠层和当前样本摘要继续复用；Results 表格可复用其中的展示辅助函数，不复制检测摘要逻辑。 |
| **复用** | `task_page::metric_card` / `CollapsibleSplitter` / `make_annotation_panel_toggle` | 作为现有样式和折叠交互基础；Result Detail 的折叠可直接用可勾选标题按钮控制内容可见性，或使用现有折叠把手模式，不新增通用面板框架。 |
| **迁移** | `ResultsWorkspace::refresh_sample_detail` 的 SG 混淆矩阵表格构造（`results_workspace.cpp:513-545`） | 迁移到现有 `src/modules/task/ui/results/` 下的共享结果展示组件，供 Annotation 的 SG Result Detail 使用；类别名继续取当前模型 `model->classes` 并沿用现有表头约定。 |
| **迁移** | `ResultsWorkspace` 的指标摘要标签网格及 `classification_prediction_name`（`results_workspace.cpp:48-58, 125-151`） | 将指标/类别名展示收敛到共享结果展示辅助或组件；CL/OD/SG 的数值仍由 `TaskWorkspaceService`/Core 提供。Annotation 当前样本摘要改调用共享组件，不再在三个编辑器里各自拼字符串。 |
| **原位替换** | `ResultsWorkspace` 布局与刷新（`src/modules/task/ui/pages/results_workspace.{h,cpp}`） | 保持页面类与入口不变，替换内部结构为：①紧凑 Model/Weight 下拉 + Open Folder/Export；②Performance（数据集切换 + 当前模型性能）；③Sample Results（数据集/类别/指标筛选 + 指标/耗时排序表格）。删除中央预览和右侧 Detail。 |
| **原位替换** | Annotation 右侧 Results 页签（`annotation_results_tab` 及三个编辑器的 `result_details_`） | 将固定 `QLabel` 替换为可折叠 Result Detail 组件容器：CL 放全局性能与混淆矩阵；OD 放当前样本检测结果与可用指标；SG 放当前样本指标与混淆矩阵。由 `TaskWorkspace` 刷新链路喂入模型/权重和当前样本上下文。 |
| **删除（仅 Results 中）** | `resultsProjectModelBrowser` 用法、独立 `resultsWeightBranch`、`summary_`/`state_` 旧摘要、`canvas_stack_`/`segmentation_canvas_`/`classification_canvas_`/`overlay_layer_`、`resultsDetailPanel`/`resultsConfusionMatrix`、`refresh_sample_detail`（`results_workspace.cpp:88-123,125-296,476-585`） | 这些控件在新布局中失去职责。`ProjectModelBrowser` 类、画布类、矩阵构造逻辑本身保留/迁移，不随 Results 删除。 |
| **删除** | `ResultsWorkspace::inference` 指针及对 `InferenceWorkspace::visible_paths()` 的依赖（`results_workspace.h:30`；`results_workspace.cpp:394-398`） | Results 的筛选和指标范围必须由 Results 自己持有，不能继续依赖 Inference 页搜索/筛选。 |
| **新增（最小）** | Results 的紧凑 Model/Weight 选择器 | 在 `ResultsWorkspace` 内用两个 `QComboBox` 或等价紧凑控件展示 `TaskWorkspaceService::models()` / 当前模型 weights，选择写回现有 `select_inference_model` / `select_inference_result`；不需要新模块或新持久字段。 |
| **新增（最小）** | Results 的 Performance 区域与 Sample Results 表格逻辑 | Performance 复用 Core/service scoped 指标，不显示样本平均值冒充数据集指标；Sample Results 交给 `SampleFilter` 复用 split/class 规则，新增指标条件、排序键和排序方向。排序/筛选状态优先放页面局部或既有 `TaskSampleFilters` 会话结构，不持久化。 |
| **新增（最小）** | 共享 Result Detail 展示组件（建议放 `src/modules/task/ui/results/`） | 承载可折叠指标区 + 混淆矩阵表格，供 Annotation 三种任务复用；只封装展示，不承担指标算法。是否拆成新文件可在实施时按代码量决定，但层级保持在现有 `task/ui/results`。 |
| **新增（最小）** | Results → Annotation 跳转回调与 `TaskWorkspace` 协调方法 | 由 `ResultsWorkspace` 提供 `open_annotation_requested(sample_id, ordered_sample_ids)` 或等价回调，`TaskWorkspace` 负责确认切换、激活 Annotation、应用临时可见范围并定位样本（详见第 4 节）。 |
| **更新测试** | `test/main_window_test.cpp:908-970,1151-1155`；`test/od_workflow_test.cpp:263-275` | 旧断言依赖 `resultsProjectModelBrowser`、`resultsWeightBranch`、`taskResultsTable`、`resultsConfusionMatrix`、`odAnnotationResultDetails` 的具体控件形态；布局替换后需改为验证新选择器、Performance/样本表、Result Detail 数据契约和跨页联动。 |

## 4. 页面联动所需的最小改动

已有能力可以直接复用：

- 模型/权重同步：Results 和 Annotation 位于同一 `TaskWorkspace`，共享 `TaskWorkspaceService` 的选择状态和 `inference_selection_changed` 刷新回调；跳转时无需重新传模型或权重字段（`task_workspace.cpp:527-537, 650-691`）。
- 页面切换：`TaskWorkspace::activate_step(Step::Annotation)` 已有；`NodeWorkspace::show_inference()` 是跨步骤激活的现成先例（`node_workspace.cpp:111-114`）。
- 样本定位基础：`SampleBrowser` 已保存每行的 `sample_id`/`source_index`，并已有各编辑器的 `current_requested` 加载回调（`sample_browser.cpp:224-246`；`classification_annotation.cpp:326-328`、`detection_annotation.cpp:263-270`、`segmentation_annotation.cpp:1656-1661`）。但 `set_current_sample_id` 当前静默改行、不触发加载，而且不会处理行被 Annotation 筛选隐藏的情况，因此“按 sample_id 真正定位到编辑器”接口缺失。

最小改动建议（不建立独立导航系统/工作集合模块）：

1. **Results 侧产生跳转意图**：在 `taskResultsTable` 增加双击处理（或显式的“Open in Annotation”入口）；从当前行对应 `ResultReference` 取 `source_sample_id`，同时把当前筛选并按当前排序得到的样本 ID 序列作为 `ordered_sample_ids` 传出。行与结果/图片的对应必须以 `source_sample_id + image_path` 为准；多图样本需明确行粒度（当前表是每个 `ResultReference` 一行，而多数 Annotation 编辑器按样本显示首图）。
2. **TaskWorkspace 协调一次跳转**：新增一个 `TaskWorkspace` 方法（例如 `open_annotation_sample(sample_id, ordered_sample_ids)`），内部复用 `confirm_annotation_transition()` 和 `activate_step(Step::Annotation)`，随后应用本次临时可见范围并定位目标样本。不要改动 `WorkflowModule`/`NodeWorkspace` 的页面架构；只有未来需要从工作流画布直接打开 Results/Annotation 时才需要扩展外部入口。
3. **Annotation 可见范围与定位接口**：
   - 现状 `TaskWorkspace::activate_step` 末尾会调用 `annotation_browser_->apply_filter()`（`task_workspace.cpp:779-781`），`SampleBrowser::apply_filter` 只依据 split/class 过滤；需要提供一个不持久化的临时样本范围（按 sample ID 集合或按序列）加入 Annotation 的过滤匹配，并在跳转时确保目标样本可见。
   - 需要补一个“激活并加载”接口：要么给 `SampleBrowser` 增加会触发 `current_requested` 的按 ID 选择方法（并保证目标行未被过滤隐藏），要么由编辑器提供 `show_sample(sample_id)`；优先复用 `current_requested`，让已有的 `load_row`/`load_sample`/`load_index` 负责真正的加载与保存事务检查。不要绕过各编辑器的索引映射直接改当前行。
   - 若要 Annotation 的上一/下一连续检查顺序跟随 Results 的排序顺序（而非 binding 顺序），仅靠现有一维隐藏过滤不够：`SampleBrowser::set_entries` 始终按传入 entries 顺序生成行，而 `SampleBrowser` 没有顺序覆盖参数。最小可行版本可以先传递可见集合（顺序仍按 binding），把排序连续性作为第 6 节的待确认项；不要先引入新的工作集合管理器。
4. **Annotation Result Detail 的上下文刷新**：在 `TaskWorkspace::refresh_inference_result` 中统一更新当前 Annotation 的 Result Detail。CL 的全局性能依赖 service/绑定真值和模型类别映射，不随当前样本切换重算；OD/SG 的当前样本详情继续由编辑器已有样本切换路径触发，但改为更新共享 Detail 组件的字段，而不是往 `QLabel` 拼字符串。CL 的“全局”范围必须先在 Results 与 Annotation 共用同一个 scope 语义，不能继续引用 Inference 页的 `visible_paths()`。
5. **模型/权重/分支无结果**：继续沿用现有 service 信号清空预测叠层，Result Detail 同步显示空状态；不新增分支结果选择器或结果副本。

## 5. 建议的实施顺序与实际需要修改的文件

建议先解决指标定义/接口，再替换界面；否则 Results 的筛选排序和 Annotation 的 CL 矩阵会在 Qt 层重复实现 Core 数学口径。

1. **确认指标 scope 与 Core API 缺口（先讨论，后实施）**
   - 明确 CL 混淆矩阵/每类指标、SG 混淆矩阵汇总、OD 每样本/按 split 指标以及 Annotation 的“全局”定义。
   - 可能涉及的 Core 文件（视确认结果）：`../MyLibtorchLearning-workbench/Result/cls/cls_result.{h,cpp}`（让 `evaluate_scope` 返回矩阵/按类指标）、`metric/confusion_matrix.{h,cpp}` 或 `metric/sg/sg_metric.{h,cpp}`（从已存矩阵汇总评估）、`metric/od/od_metric.{h,cpp}`（公开 scoped/按类评估接口）。
2. **Qt service 层提供统一指标查询**
   - 修改 `src/modules/task/application/task_workspace_service.{h,cpp}`：在现有 `classification_metrics` 基础上支持显式样本范围/split 参数；增加 SG 矩阵汇总、OD scoped 指标查询（调用 Core，而不是在 Qt 重写算法）；保持未标注/不可用和 `unassigned -> test` 的既有语义。
3. **抽取共享 Result Detail 展示组件并接入 Annotation**
   - 在 `src/modules/task/ui/results/` 增加展示组件（可从 `results_workspace.cpp:476-545` 的指标文本和混淆矩阵逻辑迁移；避免新建通用框架）。
   - 修改 `src/modules/task/ui/annotation/shared/annotation_panels.{h,cpp}`（替换 `annotation_results_tab` 的纯 `QLabel`）及 `annotation/cls/classification_annotation.{h,cpp}`、`annotation/od/detection_annotation.{h,cpp}`、`annotation/sg/segmentation_annotation.{h,cpp}`（改为更新组件和读取 service 提供的 CL 全局性能）。
   - 在 `src/modules/task/ui/task_workspace.cpp` 的 `refresh_inference_result` / 样本切换路径中传入模型、权重、绑定与当前样本上下文；保持 Classes/Models 页签与折叠行为。
4. **原位重构 Results Page**
   - 修改 `src/modules/task/ui/pages/results_workspace.{h,cpp}`：移除 `ProjectModelBrowser` 和独立 `weight_branch_`，新增紧凑 Model/Weight 选择与保留的 Open Folder/Export；新增 Performance 区域（split 选择 + 当前模型指标）和 Sample Results 表格（任务对应列、指标筛选、排序）；移除中央预览、右侧 Detail、`inference` 依赖和 `refresh_sample_detail`。
   - 过滤与排序复用 `src/modules/task/ui/samples/sample_filter.{h,cpp}`、`SampleBrowser` 的 split/class 规则和 `sample_presentation.h`；如需会话级状态，扩展 `TaskSampleFilters`（`task_workspace.h`、`node_workspace.*`）而非项目持久化格式。排序/指标筛选针对 `ResultReference` 当前行值计算，不建立第二份结果或样本数据源。
   - 表格构建需处理当前结果顺序（推理/合并顺序）与 binding 顺序的差异，明确每行是 image record 还是 sample bucket；排序键建议直接使用 `ResultReference.inference_time_ms` 和由 service 返回的 per-sample 指标值。
5. **接入 Results → Annotation 跳转**
   - 修改 `results_workspace.{h,cpp}` 增加双击/显式入口和回调；`task_workspace.{h,cpp}` 增加协调方法和临时 Annotation 范围；`sample_browser.{h,cpp}`（及必要的三任务编辑器/`annotation_panels`）补按 sample ID 激活并加载、处理隐藏行的接口。更新 `test/main_window_test.cpp`、`test/od_workflow_test.cpp` 及相关指标/导航契约测试（如 `test/workflow_document_test.cpp` 的持久化断言）。
6. **回归检查（由你负责实际验证，本轮不执行）**
   - 验证三任务分支选择与无结果状态、Annotation 三个页签、Results 筛选/排序、cross-page sample 定位及未标注/无指标样本的空值展示；确认没有向项目文件新增 UI 筛选/排序字段。

## 6. 需要进一步讨论的实质性问题

1. **CL 混淆矩阵与全局性能的数据接口归属**：当前 `evaluate_scope` 内部丢弃了 `num_classes+1` 的混淆矩阵（含拒绝列）。是扩展 Core 返回矩阵/按类指标，还是允许 Qt 重算？无论哪种，都要保留拒绝预测和 Node→模型类别置换后的当前口径。
2. **SG 数据集级指标的计算位置与类别口径**：原始混淆矩阵足够，但 Core 没有从矩阵出摘要的公共入口；应由 Core 增加汇总函数还是由 Qt 重写公式？矩阵中的背景类、宏平均有效类规则是否与现有训练/单样本口径完全一致？
3. **OD 需要哪些指标以及如何避免重算语义偏差**：当前只持久化整次推理的 `values`，没有每样本指标、按类指标或 `sample_count`；`OdMetric` 推理模式可计算每样本/子集，但涉及 Image ROI 裁剪后的 GT 截断。需要确认是否新增 Core scoped 评估接口，以及 OD 是否需要混淆矩阵/按类指标（目前没有现成定义）。
4. **Performance 的 Train/Validation/Test 语义**：仅统计已有推理结果（缺结果不可用）还是要求补齐推理？`unassigned` 归 Test、派生验证集如何处理？某 split 下没有标注/没有结果时显示空值还是“未评估”？必须保持真实数据集级指标，不能把样本 P/R/F1 求平均。
5. **Annotation CL “全局”的范围**：是当前 Task 所有已标注样本、当前 Annotation 过滤后的样本，还是与 Results 同一筛选/split 范围？该范围不随样本切换改变，但模型/权重切换和绑定修改时应刷新；需明确与 Results 的关系。
6. **工作集合的传递形态与顺序**：只传可见集合即可，还是必须按 Results 的指标排序顺序连续浏览？若要保序，现有 `SampleBrowser` 只支持 entries 顺序、`apply_filter` 只隐藏行，需要决定是扩展 transient 顺序支持，还是接受 Annotation 按 binding 顺序浏览。工作集合是否在离开 Annotation 后清空、是否随 NodeWorkspace 页面重建保留，也需要确认。
7. **结果行粒度与多图样本**：Results 以 `ResultReference`（图片记录）为单位，而样本筛选/Annotation 以 `sample_id` 为单位；SG/CL 的 Annotation 当前主要按样本首图展示，OD 限制一图一样本。需确定 Results 每行是图片还是样本，以及多图样本的指标/定位/跳转按样本还是图片处理。
8. **指标筛选语义与空值**：类别筛选当前按真值类别，指标筛选是否也要能按预测类别？对未标注、无结果、指标不可用（`metrics.available == false`）样本，筛选时是排除、单独显示还是保留在“无指标”分组？这会影响表格排序和空状态交互。
9. **`inference_time_ms` 的展示与排序语义**：是否直接显示为 ms 并允许升序/降序排序；batch > 1 时它是批平均每图耗时，旧结果可缺失。是否在 UI 上明确该含义并由排序把缺失值放末尾？
10. **Result Detail 的持久/折叠状态与布局细节**：折叠状态是否需要记忆（按现有项目遵循不新增持久化字段，默认可能仅会话/控件状态）；OD 当前样本是否只展示检测列表和阈值，还是还需要显示由新 Core 接口算出的样本 TP/FP/FN 指标；CL 混淆矩阵在 Annotation 是否需要显示全部类别还是仅当前可见类别。这些应在下一轮架构讨论中确定后再进入代码实施。

## 7. 已确认的实施规范（2026-12-16）

本节是调查完成后经讨论确认的实施依据；与前文调查建议冲突时，以本节为准。表中的 ✓ 表示纳入实施范围，— 表示本轮不实施，**不是完成状态**。先完成 Core Metric 改造，再完成 Qt 持久化与页面重构。结构体示例规定数据语义、所有权和必要字段，不是要求另建平行体系；沿用现有命名、目录、头源分离及 API 风格，优先扩展现有结构。

### 7.1 Core 实施清单

| 确认 | 模块 | 实施要求 |
| --- | --- | --- |
| ✓ | Result/cls | 在现有 ClsResult 增加可选 target_class，保存推理时实际使用的模型类别空间 GT；保留 predicted_class = -1 的拒识语义。 |
| ✓ | metric/cls、Result/cls | 扩展现有 ClsScopeMetrics 和 evaluate_scope，返回原始混淆矩阵、类别级指标和已有整体指标；保持现有宏平均有效类规则与拒识列口径。 |
| ✓ | metric/confusion_matrix、metric/sg | 增加已有矩阵的汇总及摘要计算入口，复用现有公式；支持像素混淆矩阵相加及类别级 IoU/P/R/F1。 |
| ✓ | Result/sg | 沿用 SgResult::metrics，现有矩阵为基础评价数据，不新增另一种 SG 结果结构。 |
| ✓ | metric/od | 在现有匹配过程中产生单图类别级 TP/FP/FN、matched_iou_sum；支持任意图片集合汇总及派生指标计算。 |
| ✓ | Result/od | OdResult 持有可选单图评价结果；区分未标注和已标注空目标。 |
| ✓ | metric/od | 返回预测/GT 匹配索引及 IoU、未匹配预测/GT 索引；不重新运行匹配算法。 |
| ✓ | metric/od | 保留 FP/Negative Image；新增 Mean Matched IoU；GT/Pred 数量由 TP/FN/FP 推导。 |
| ✓ | InferenceService | 在现有推理流程中，使用推理当时的 GT、ROI 与预测产生并返回单图评价数据；本次 job 的汇总来自同一批单图数据。 |
| ✓ | ROI | 保留 Core 输出原图坐标的契约，使用 ROI 内有效 GT 评价；保持已有裁剪、类别映射和后处理规则。 |
| — | Training / Validation | 不修改既有训练指标和 OD AP/mAP 口径、阈值、排序规则；推理与验证共享匹配实现，不强制共享中间统计结构。 |
| — | OD | 不引入检测混淆矩阵、Accuracy、额外 AP 指标或第二套匹配算法。 |
| — | 生命周期 | 不引入动态重新评估、标注版本、历史快照、指标缓存体系或配置版本管理。 |

### 7.2 单图基础数据与具体结构示范

统一的是评价流程，不是三种 Task 的数据结构。Core 负责评价与汇总；Qt 负责选择结果范围。Core 不感知 Train/Validation/Test、Sample Filter 或页面状态。

| Task | 单图权威评价数据 | 任意范围汇总 |
| --- | --- | --- |
| CL | predicted_class + optional target_class | 构造混淆矩阵，再计算指标 |
| OD | optional 单图各类别 TP/FP/FN/IoU Sum | 逐类别累加，再计算指标 |
| SG | 原始像素混淆矩阵及可用性 | 矩阵逐元素相加，再计算指标 |

#### CL

在现有 Result/cls/cls_result.h 中扩展 ClsResult，在 metric/cls/cls_metric.h 中扩展 ClsScopeMetrics。以下只展示相关字段，原有字段及方法保留。

```cpp
// Result/cls/cls_result.h: existing ClsResult
struct ClsResult final : public jocelin::result::BaseResult {
    // existing fields ...
    int predicted_class = -1;
    std::optional<int> target_class = std::nullopt;
    // existing fields and methods ...
};

// metric/cls/cls_metric.h: existing ClsScopeMetrics
struct ClsScopeMetrics {
    bool available = false;
    double precision = 0.0;
    double recall = 0.0;
    double f1 = 0.0;
    double accuracy = 0.0;

    std::vector<std::vector<std::uint64_t>> confusion_matrix;
    std::vector<double> per_class_precision;
    std::vector<double> per_class_recall;
    std::vector<double> per_class_f1;

    MetricResult benchmark() const;
};
```

复用现有 evaluate_scope(predicted_classes, target_classes, num_classes) 签名；调用方仅收集 target_class 有值的记录。矩阵沿用现有 (C+1)×(C+1) 存储，最后一列表示拒识，最后一行无真实类别贡献；类别级向量只包含 C 个真实类别。保留现有 macro 有效类与未定义数值规则，不将拒识当成真实类别。InferenceService 写入 record 的 target_class，而非在 Qt 通过当前标注回填；检查 ClsResult::record 的复制路径，保证字段随实际结果返回。旧记录没有 target_class 时评价不可用，预测仍可查看。

#### SG

现有 SgMetrics 结构保持为主要结果类型，矩阵仍使用 std::vector<std::vector<std::uint64_t>>，不增加平行 SgEvaluation。

```cpp
// metric/sg/sg_metric.h: existing SgMetrics
struct SgMetrics {
    bool available = false;
    double precision = 0.0;
    double recall = 0.0;
    double f1 = 0.0;
    double mean_iou = 0.0;
    std::vector<std::vector<std::uint64_t>> confusion_matrix;

    MetricResult benchmark() const;
};

// Conceptual public entry points at the existing metric layer.
SgMetrics evaluate_confusion_matrix(
    const std::vector<std::vector<std::uint64_t>>& matrix);
SgMetrics aggregate(const std::vector<SgMetrics>& samples);
```

在现有 ConfusionMatrixAccumulator / ConfusionMatrixSummary 数学实现中补充矩阵输入及类别级 IoU 能力（可扩展现有 summary），而非在 Qt 或 SG 单独复制公式。类别级展示使用同一 summary 的 P/R/F1/IoU。保留背景参与宏平均及现有 ignore/有效类别规则。汇总只使用 available 的矩阵，要求同一模型类别空间与维度；空范围返回不可用，纯背景有效矩阵正常参与。上述两个入口的具体名称可遵循现有 API，但必须复用同一计算实现。

#### OD

在 metric/od/od_metric.h 组织以下单图基础统计和匹配明细，在 Result/od/od_result.h 持有它们。单图按模型类别编号保存 per_class，先用长度 C 的简单向量，不另做稀疏/稠密转换层；overall 不作为第二份单图存储。结构示范如下：

```cpp
// metric/od/od_metric.h
struct OdCounts {
    std::size_t tp = 0;
    std::size_t fp = 0;
    std::size_t fn = 0;
    double matched_iou_sum = 0.0;

    std::size_t ground_truth_count() const;
    std::size_t detection_count() const;
    std::optional<double> precision() const;
    std::optional<double> recall() const;
    std::optional<double> f1() const;
    std::optional<double> mean_matched_iou() const;
    OdCounts& operator+=(const OdCounts& other);
};

struct OdMatch {
    std::size_t prediction_index;
    std::size_t target_index;
    double iou;
};

struct OdMatchingDetails {
    std::vector<OdMatch> matches;
    std::vector<std::size_t> unmatched_predictions;
    std::vector<std::size_t> unmatched_targets;
};

struct OdImageEvaluation {
    std::vector<OdCounts> per_class;
    // Available for live Core results; absent after Qt project reload
    // in this iteration.
    std::optional<OdMatchingDetails> matching;
};

struct OdScopeMetrics {
    std::size_t sample_count = 0;
    std::size_t negative_image_count = 0;
    std::size_t negative_false_positives = 0;
    std::vector<OdCounts> per_class;

    bool available() const;
    OdCounts overall() const;
    std::optional<double> false_positives_per_negative_image() const;
};

// Reuse the existing OdMetric matching path to produce OdImageEvaluation.
OdScopeMetrics aggregate(
    const std::vector<OdImageEvaluation>& samples, int num_classes);

// Result/od/od_result.h: existing OdResult
struct OdResult {
    // existing fields ...
    std::vector<meta::BboxComp> detections;
    std::optional<metric::od::OdImageEvaluation> evaluation;
    // existing fields and methods ...
};
```

以上是数据契约示范，不新增独立模块。可通过扩展现有 OdMetric::update 或增加同层单图评价入口返回 OdImageEvaluation；InferenceService 不得另行实现匹配。保留当前按置信度降序、同类别一对一、IoU >= 0.50 的推理匹配规则。在 match_image 已得到 best_iou/winner 时记录统计和明细，保留排序及 GT ROI 裁剪前后的索引映射：prediction_index 对应返回的 detections，target_index 对应本次传入 GT 的原始索引（排除 ROI 外及其他无效目标后仍保持原始索引含义）。未匹配明细仅包含参与评价的有效目标/预测。保留原有 GT 截断及过滤口径，不为明细另外匹配。验证仍使用现有多阈值匹配及 AP 统计。

派生关系：GT = TP + FN，Pred = TP + FP，P = TP / (TP + FP)，R = TP / (TP + FN)，F1 = 2TP / (2TP + FP + FN)，Mean Matched IoU = matched_iou_sum / TP。分母为零时对应指标不可用；对已评价负样本，TP + FN = 0，聚合时累计 negative_image_count 与该图 FP，FP/Negative Image = negative_false_positives / negative_image_count。未标注 evaluation = nullopt，不进入任何评价统计；正确负样本 evaluation 有值且各类计数均为零，仍计入已评价图片与负样本数量。现有 MetricResult/benchmark 的必要消费者继续可用，派生值从同一基础统计生成，不能另立权威数据。

### 7.3 ROI 与结果生命周期

Core 当前 inference/inference_service.cpp:346-369 已将 OD 预测框中心加上 crop.bounds 的偏移，并在原图坐标系下对 GT 进行 ROI 截断后匹配；本轮保留此行为。ROI 是计算域，原图是对外结果表达域。矩形 ROI 内的预测先逆转网络输入尺度，再映射至原图；Qt 不二次映射。未来环形/极坐标 ROI 仍遵循该契约，本轮不实现。单图评价由推理当时的有效 GT 产生，不要求持久化完整 GT、ROI 或历史标注索引以支持动态重算。

| 用户操作 | 评价数据处理 |
| --- | --- |
| 切换数据集、筛选或调整 split | 不推理、不匹配，直接对已有单图评价数据重新聚合 |
| 修改标注、ROI 或推理参数 | 用户重新推理受影响样本时同步更新预测和评价数据 |
| 子集推理 | 仅替换本轮对应图片的 ResultReference；未推理记录完整保留 |
| 保存、重开工程 | 恢复单图基础数据，按需聚合 |
| OD 匹配明细 | 本轮 Core 返回；Qt 不持久化、不基于历史 GT 索引绘制错误框 |

不建立额外缓存或版本体系。对于不同推理参数/设备混合产生的结果，用户可按现有方式重新推理目标集合获得统一条件的分析结果。

### 7.4 Qt 持久化与聚合（Core 完成后实施）

| 确认 | 对象 | 要求 |
| --- | --- | --- |
| ✓ | ResultReference | 保留 source_sample_id、typed result、inference_time_ms；按现有图片路径关联与覆盖，不新增 Run Metadata。 |
| ✓ | CL result.json | 保存 predicted_class 和可选 target_class。旧记录缺少后者时仍可加载、显示预测，评价不可用，不从当前标注补造历史 GT。 |
| ✓ | OD result.json | 保存可选 evaluation 的 per_class 基础统计（TP/FP/FN/IoU Sum）；不保存可由计数推导的 GT/Pred/overall/派生指标及匹配明细。 |
| ✓ | SG result.json | 原始混淆矩阵及可用性作为权威评价数据；已有 P/R/F1/mIoU 可由矩阵恢复，统一由 Core 计算。新写入不重复持久化这些派生值，读取旧结构时兼容旧字段。 |
| ✓ | InferenceResultSet | 删除 aggregate_metrics、detection_metrics 两个冗余持久化聚合字段及相应读写/更新路径。先迁移其所有消费者到按需聚合，旧工程允许读取并忽略旧聚合字段；不维持两套指标来源。 |
| ✓ | TaskWorkspaceService | 按当前结果集合及指定范围调用 Core 评价/汇总接口，替换原 CL 读取当前标注重算及 OD 使用最近 job 聚合的路径。 |
| ✓ | InferenceReport | 保留现有本次 job 的报告/指标契约；聚合指标描述本次运行，不写成整个持久化结果集合的权威状态。 |
| — | Qt storage | 不新增独立分析文件、全局统计缓存、历史运行记录或新的持久化协议层。 |

单图 JSON 示意（省略现有其他字段）：

```json
{"task":"cls","result":{"predicted_class":1,"target_class":0},"inference_time_ms":12.3}
```

```json
{"task":"od","result":{"evaluation":{"per_class":[{"tp":2,"fp":1,"fn":0,"matched_iou_sum":1.65},{"tp":0,"fp":0,"fn":1,"matched_iou_sum":0.0}]}}}
```

```json
{"task":"sg","result":{"metrics":{"available":true,"confusion_matrix":[[990,10],[5,95]]}}}
```

这些是现有 result.json 内的字段示意，不是新文件或完整 schema。旧的 CL/OD 无单图评价数据时不借用旧整体指标作为替代；SG 旧矩阵可继续使用。若旧聚合字段还包含非派生业务信息，应先核对并迁移到其真正所有者，不得为保留该信息而维持冗余的整套聚合状态。Core 自身对外报告和独立输出契约不因 Qt 的 result.json 去冗余而随意删除。

### 7.5 Qt UI 与页面职责（后续阶段）

| 确认 | 内容 | 要求 |
| --- | --- | --- |
| ✓ | Results 布局 | 原位替换为顶部单行 Model/Weight + Open Folder/Export、中间 Performance、主体 Sample Results 表格；移除 ModelList、中央画布及右侧 Detail 的本页使用代码。 |
| ✓ | 模型选择 | 使用现有 TaskWorkspaceService 的共享选择状态；Results 不承担模型删除、转换等资产管理。 |
| ✓ | Performance | All / Train / Validation / Test 独立作用域，聚合所选范围已有有效结果；不受下方困难样本筛选影响。Unassigned 沿用 Test 语义；Derived Validation 不修改绑定归属。 |
| ✓ | Sample Results | 复用现有 Sample Filter 的真值类别和 split 规则；按各 Task 指标及 inference_time_ms 排序、筛选；未定义指标显示 —，不伪造为零。 |
| ✓ | Annotation | 原位升级已有 Results Tab；CL 显示当前模型/权重的全部有效历史单图评价聚合及混淆矩阵，不随浏览图片或筛选变化；SG 显示当前图指标及矩阵；OD 显示当前图检测及单图评价。 |
| ✓ | 页面联动 | Results 双击/显式入口传递目标 sample_id 与筛选后工作集合；复用 TaskWorkspace 页面切换和 SampleBrowser 实际加载机制，沿用共享 Model/Weight 选择。 |
| — | 页面联动扩展 | 本轮不强制 Annotation 按 Results 的指标排序重排列表，不新增独立导航/工作集合模块。 |
| — | 额外 UI | 不新增 OD 错误框可视化、预测类别筛选体系、复杂统计图表、多模型对比、参数版本管理。 |

多图 Sample 继续区分 ResultReference 图片记录与 sample_id；Results 以现有图片结果为行，跳转至少定位其所属 Sample，具体多图显示沿用现有编辑器能力，不扩展 bucket 编辑架构。保持现有页面筛选状态机制，临时跳转范围不写入工程文件。

### 7.6 实施顺序与验收

| 阶段 | 目标 | 验收重点 |
| --- | --- | --- |
| P1 Core | 完成三个 Task 的基础评价数据、汇总接口及 OD 匹配明细 | 相同有效预测、GT 和评估条件下，整批评价与单图统计量汇总一致；现有训练/验证口径不变 |
| P2 Qt 数据与 UI | 迁移结果持久化和指标消费者，原位重构 Results，升级 Annotation Results Tab | 子集覆盖后全量及分 split 聚合正确；保存/重开恢复相同指标；旧工程可读 |
| P3 Qt 联动 | 实现 Results → Annotation | 筛选集合与目标样本正确传递，切换真正加载目标，不破坏既有标注保存与页面状态 |

实施时应逐项对照本节，优先修改现有层级的结构与函数、删除被替代代码；不为形式统一新增跨 Task 指标基类、额外策略或独立模块。测试以实际业务契约为准，重点验证 CL 拒识/缺失 GT、SG 矩阵汇总、OD 空目标/未标注及匹配统计、子集覆盖和持久化恢复。不要求重新建立大量 UI 形态断言。最终汇总实际修改、删除、保留与新增的代码位置。
