# Inference Pipeline · P1

[接入清单](../adding-task.md) · [模型与分支](../model-lifecycle-regulations.md) · [只读结果交互](../annotation-tool-layering.md)

[P1 接口契约](../p1-inference-interfaces.md)列出接口签名、调用链和验收顺序。未知 Task 必须明确拒绝，实时和历史结果需满足相同展示语义。

输入为当前节点、权重分支、图片范围和推理设置。输出为关联到该分支的 Core 结果和临时展示数据。P1 只迁移预览与结果解释链，前序阶段保留现有行为。

| 阶段 | 平台 | Task 与阶段输出 |
|---|---|---|
| Resolve Weight | 解析 model_id、weight_id、设备与可执行性 | 沿用兼容性规则，禁止跨格式或设备兜底 |
| Configure | 公共 Filter 面板、样本范围与设备 | 用 TaskInferenceFilterSpec 组装适用字段 |
| Build Request | 服务构造请求并绑定输出位置 | 传入已支持的任务配置 |
| Execute | 按批执行，文件关闭后传递轻量预览 | 明确适配当前类型，最终报告仍走原有关联路径 |
| Interpret Result | 定位当前图片实时记录或已保存结果 | 解释预测、几何、类别和展示数据 |
| Present | 更新只读画布、可见性、属性交互和页面已有文本区域 | 选择所需显示能力，无结果时清空预测 |

## 请求与登记

[样本映射](../../src/modules/task/application/sample_mapping.h)统一检查输入图片数和推理标签排列。服务把当前作业的配置复制到 Core 请求，[输出适配](../../src/modules/task/application/inference/task_inference.cpp)直接填写该请求。登记报告时通过[结果类型](../../src/modules/task/application/inference/result_task.h)核对任务，按节点、模型和权重定位分支，保留停止推理时对已有结果的合并行为。

## 展示

[InferenceJob](../../src/modules/execution/integration/inference_job.cpp) 产出轻量预览，[InferencePreviewIndex](../../src/modules/task/presentation/inference_preview_index.cpp) 查找实时或历史记录。[InferenceWorkspace](../../src/modules/task/ui/pages/inference_workspace.cpp) 和 [RuntimeReview](../../src/modules/task/ui/pages/runtime_review.cpp) 均消费预览。实时负载与历史记录按明确类型解释。页面消费完整的 [PreviewLayers](../../src/modules/task/presentation/preview_layers.h)，画布选择由 UI 映射负责。参考 [Filter 注册](../../src/modules/task/ui/filters/task_inference_filter.cpp)。

| Task | 重点解释 | 保持的显示语义 |
|---|---|---|
| CL | 预测类别、可选热力图 | 分类图层和现有回看文字 |
| SG | 实时索引图、历史区域、模型类别与当前颜色 | 同一类别颜色与背景透明语义 |
| OD | 框、原图尺寸、属性 | 框坐标、标签、命中和空检测 |
| [AD](../ad-inference.md) | 图像判定、分数、二值区域与独立热力图 | 整图 OK 也保留局部超阈值区域 |

**验收**。逐个 Task 比较推理页与运行回看、实时与历史。空预测覆盖旧结果，未产生实时记录时保留历史查找。切换分支、样本、图片或隐藏图层时检查旧预测和弹窗。变更权重不应无故重置同一图片的视口。保持现有页面布局及交互。
