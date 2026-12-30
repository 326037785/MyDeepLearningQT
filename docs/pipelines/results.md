# Results Pipeline · P2

[接入清单](../adding-task.md) · [导出规则](../results-export.md) · [结果归属](../model-lifecycle-regulations.md)

[P2 接口契约](../p2-results-interfaces.md)已实施，人工验收通过。维护时先核对字段 Key 与结果身份、各 Task 的字段清单、三种统计范围和 P2.1 至 P2.5 的迁移顺序。

输入为当前节点和 Model/Weight 的结果、筛选和统计范围。输出为只读指标、结果行和用户明确请求的导出包。

| 阶段 | 平台 | Task 与阶段输出 |
|---|---|---|
| Resolve Result | 解析分支、样本和图片，处理空状态 | 核对结果类型 |
| Build Metrics | 请求 Core 统计，公共卡片、矩阵和格式化 | 选择适用指标、单位和缺失状态 |
| Build Columns | 表头和排序机制 | 定义列含义、显示格式与排序依据 |
| Build Rows | 保持样本和图片身份，绑定导航 | 将类型化结果映射为显示值和排序值 |
| Present | 筛选、排序、联动和页面状态 | 按需提供特殊展示项 |
| Export | 捕获分支快照、选择范围、显示进度、调用导出 | 声明可用产物、字段和资产要求 |

**实现入口**。[ResultsWorkspace](../../src/modules/task/ui/pages/results_workspace.cpp) 根据 [TaskResultsSpec](../../src/modules/task/presentation/results_spec.h) 组装卡片、表格和导出选项。单图与汇总按 [类型化接口](../../src/modules/task/presentation/results_presentation.h) 解释。[results_export](../../src/modules/task/integration/exchange/results_export.cpp) 负责写出，和页面共用指标原值、评价判定和资产解析。

[范围指标](../../src/modules/task/application/inference/task_inference.cpp)消费服务提供的记录和模型类别。全量结果沿用已有缓存，选区统计直接使用所选记录。ResultExportSpec 声明附加列和元数据，类型化记录提供对应行值。

**验收**。对照 CL、SG、OD、AD 的现有字段和空值，核对排序后跳转、切换权重、空分支。默认导出当前筛选后的全部行并保留表格顺序，全部结果范围仍受当前分支限制。汇总按导出集合计算，导出过程中新的推理完成不改变已捕获的范围。
