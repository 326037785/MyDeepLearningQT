# Qt 平台组件目录

[架构与阶段](task-architecture.md) · [新增 Task](adding-task.md)

以下路径以 [Task 模块](../src/modules/task) 为根。公共指可跨 Task 使用，领域组件保留在其业务模块内。基础控件和样式见[设计系统](ui-design-system.md)。

## 可直接复用

| 能力 | 入口 | 组件边界 |
|---|---|---|
| 主题与基础输入 | [common/ui](../src/common/ui) 下的 UiTheme、UiMetrics、IconProvider、RangeSlider、selection_controls | 统一主题、尺寸、图标和输入行为 |
| 图片浏览与变换 | common/ui/image_preview、[ImageViewportTransform](../src/modules/task/ui/image/image_viewport_transform.h) | 预览、坐标与缩放平移 |
| 局部编辑与预览 | [editors](../src/modules/task/ui/annotation/editors) 下的 ClassAssignmentPanel、ClassificationCanvas、MaskCanvas、AnnotationRegionEditService、DetectionCanvas、DetectionBoxEdit | 按需选择赋类、图像与热力图、标签掩码、区域和水平框，局部历史归编辑组件 |
| 标注与 ROI | [annotation/tools](../src/modules/task/ui/annotation/tools) 下的 AnnotationToolInteraction、AnnotationToolGroupButton、RoiCanvas、RoiEditor | 工具、手势、ROI 编辑，具体目标由调用方处理 |
| 类别和布局 | [annotation/shared](../src/modules/task/ui/annotation/shared) 下的 AnnotationClassesPanel、AnnotationClassDialog、AnnotationImageInfo、annotation_panels | 展示和转发操作，类别顺序与目标更新由 Node 和服务负责 |
| 样本 | [samples](../src/modules/task/ui/samples) 下的 ThumbnailLoader、SampleBrowser、SampleFilter | 缩略图、列表和筛选交互，类别解释见 P3 样本策略 |
| 模型与状态 | [ProjectModelBrowser](../src/modules/task/ui/models/project_model_browser.h)、ResourceMonitorWidget、JobQueuePanel | 分支勾选与浏览、资源读数、作业显示。训练资格由应用层判定 |
| 推理参数 | [InferenceFilterPanel](../src/modules/task/ui/filters/inference_filter_panel.h)、[TaskInferenceFilterSpec](../src/modules/task/ui/filters/task_inference_filter.cpp) | 公共容器挂载具体内容，按 load 和 apply_to 读写配置 |
| 只读展示 | [ImageResultCanvas](../src/modules/task/ui/results/image_result_canvas.h)、[result_inspection](../src/modules/task/ui/results/result_inspection.h) | 叠加图、框、属性命中与菜单，已有 paint_labeled_box 和 ResultPresentationItem |
| 指标显示 | [result_metrics_view](../src/modules/task/ui/results/result_metrics_view.h) | 指标格式化和混淆矩阵表格，计算留在 Core |

## P1 推理展示（已验收）

- [PreviewLayers](../src/modules/task/presentation/preview_layers.h) 明确区分 mask、heatmap、boxes、source_size 和 prediction。每次更新替换全部预测。
- [InferencePreviewIndex](../src/modules/task/presentation/inference_preview_index.cpp) 统一查找实时与历史记录。展示解释见 [CL](../src/modules/task/presentation/cls/prediction_cls.cpp)、[SG](../src/modules/task/presentation/sg/prediction_sg.cpp)、[OD](../src/modules/task/presentation/od/prediction_od.cpp)、[AD](../src/modules/task/presentation/ad/prediction_ad.cpp)。
- [InferenceCanvasHost](../src/modules/task/ui/results/inference_canvas_host.h) 只封装推理页面的画布生命周期。运行回看直接复用 ImageResultCanvas::set_prediction。新增展示方式先核对 [P1 契约](p1-inference-interfaces.md)。

## P2 Results（已验收）

[字段声明与行结构](../src/modules/task/presentation/results_spec.h)供公共页面使用。新增 Task 时，从[注册入口](../src/modules/task/presentation/results_presentation.cpp)及[四个 Task 的实现清单](p2-results-interfaces.md#迁移顺序)查找参考。Task 声明列和卡片、返回按 Key 索引的值及资产信息，ResultsWorkspace 维护筛选、排序与导航，导出层负责文件格式与交付。

## P3 样本筛选与划分（已验收）

[TaskSamplePolicy](../src/modules/task/application/task_sample_policy.h) 统一提供筛选类别、匹配、类别覆盖、分层、划分准入、统计与标注状态刷新。[样本策略契约](p3-sample-policy.md)列出业务入口、旧项目限制和验收场景。

## Training 组件与配置

[TrainingWorkspace](../src/modules/task/ui/pages/training_workspace.cpp) 负责页面布局、模型选择和操作转发。参见 [P5 训练接口](p5-training-interfaces.md)。

| 能力 | 入口 | 边界 |
|---|---|---|
| 训练设置 | [TrainingSettingsPanel](../src/modules/task/ui/training/training_settings_panel.h) | 规格、参数、优化器、增强与设备，直接读写节点配置 |
| 尺寸与分块 | [TrainingInputEditor](../src/modules/task/ui/training/training_input_editor.h) | 整图、方形预设、窗口和步长，OD 导入共用预设值 |
| 运行监控 | [TrainingMonitor](../src/modules/task/ui/training/training_monitor.h) | 进度、指标、历史与实时曲线、控制按钮，调度仍由 Execution 负责 |
| 字段选择 | [training_fields.h](../src/modules/task/application/training/training_fields.h) | 模型字段白名单和执行方式，页面与训练请求共用 |

## 应用与集成

| 能力 | 入口 | 复用边界 |
|---|---|---|
| 样本与模型对齐 | [sample_mapping.h](../src/modules/task/application/sample_mapping.h) | 输入图片数、节点到模型的标签排列、掩码及框的类别重映射 |
| 推理输出与范围指标 | [task_inference.cpp](../src/modules/task/application/inference/task_inference.cpp) | 直接配置 Core 请求，用已有累加器统计所选记录 |
| 结果身份 | [result_task.h](../src/modules/task/application/inference/result_task.h) | 批次记录与落盘结果共享 Core 类型到 Task ID 的映射 |
| 目标与几何读写 | [workflow_document.cpp](../src/modules/workflow/storage/workflow_document.cpp) | sample_target_field 选择项目字段，标注和预测复用框坐标读写，类别引用与分数分别校验 |
| 导出 | [ResultExportSpec](../src/modules/task/presentation/results_spec.h) 和 [results_export.cpp](../src/modules/task/integration/exchange/results_export.cpp) | Task 提供附加列、预测列、类别元数据及坐标说明，导出模块处理文件与资产 |

## 后续复用

Box 已有带标签的绘制函数，独立 Text 图层、通用图层引擎和通用 Training Monitor 尚未作为完整组件提供。Mask 和 Heatmap 可复用图像叠加机制，业务含义各自解释。仅为复用一种绘制行为时优先复用函数，不要求每种能力对应一个 Widget。

## 归属示例

OD 和未来 OCR 都可能使用带标签的框。框的裁剪、绘制和命中可共用。类别名、识别文字和置信度的来源由各自 Task 决定。SG 和 OD 也能共用类别面板，但 SG 背景类保护留在业务规则中。新增能力后在此登记实际入口、消费者和限制。
