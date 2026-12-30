# P2 Results 接口契约

**已实施，人工验收通过。** 源码入口见[迁移顺序](#迁移顺序)。业务阶段见 [Results Pipeline](pipelines/results.md)，总体边界见[架构与迁移计划](task-architecture.md)。

Results 页面负责把任意已支持 Task 的结果组织成表格、指标卡和导出内容。Task 声明字段、解释类型化结果、说明有哪些可导出产物。新增 Task 时，优先填写这些差异，复用已有的排序、筛选、导航和文件交付流程。

## 字段与行如何定位

| 标识 | 谁维护 | 用途 |
|---|---|---|
| 字段 Key | 平台维护公共字段，Task 维护自己的字段 | 在当前表格或指标集合中唯一标识一个字段。标题可以翻译，列可以调整位置，Key 保持稳定 |
| 结果身份 | 现有 Workflow、TaskNode 与结果分支 | 在当前节点内按 model_id + weight_id 定位分支，再按样本与图片关联定位记录 |
| 行索引 | 平台维护当前快照中行与 ResultReference 的关联 | result_index 只在对应快照内有效。排序、筛选和跳转均保留原关联，禁止用当前可见行号查原记录 |
| 导出 image_id | 现有导出流程 | 只保证在导出包内唯一，区分同名文件及同一样本的多张图 |

字段 Key 标识列，结果身份标识行。无需给项目数据新增主键。单图表格与汇总卡片可以各自使用 precision 等同名 Key，值分别来自单图记录和范围统计。公共字段与 Task 字段合并后不得重名。字段未声明、绑定错误应暴露为配置问题，已声明字段在某条记录上无值则走缺失值规则。

## 五组接口

### 1. 声明结构

- `ResultColumnSpec` 定义稳定 Key、可翻译标题及数值属性。平台据此构造列与 Metric Filter 选项。
- `ResultMetricSpec` 定义汇总指标的 Key、标题、单位和展示格式。
- `TaskResultsSpec` 组合有序列、可选指标和导出能力。`find_results_spec(task_id)` 用显式注册找到定义。未知 Task 明确拒绝并清除旧内容，不套用其他 Task 的结构。

表格由平台提供前两列 `sample`、`split` 和末列 `inference_time_ms`。下表按现有顺序记录中间列及质量卡片，供新增字段和回归验收时核对。

| Task | 单图字段 Key | 质量卡片 Key |
|---|---|---|
| CL（cls） | prediction、target、confidence、accuracy | accuracy、precision、recall、f1 |
| SG | mean_iou、precision、recall、f1、area、confidence | mean_iou、precision、recall、f1、foreground_ratio、mean_confidence |
| OD | detections、true_positives、false_positives、false_negatives、precision、recall、f1、mean_matched_iou | precision、recall、f1、mean_matched_iou、true_positives、false_positives、false_negatives、false_positives_per_negative_image |
| AD | prediction、target、score、threshold、recommended | image_auroc |

### 2. 解释单条结果

`present_result_row(record, context)` 按实际 Core Result 类型取值。`ResultsPresentationContext` 提供只读的解释上下文，例如模型类别快照。Task 按 Key 提供单元格，平台补齐公共字段及导航信息，组装 `ResultRow`。Task 无需知道表格控件、列位置或当前排序。

```cpp
struct ResultCell {
    QVariant value;
    QString display;
};
```

表格使用 display。排序、数值筛选及 results.csv 共用 value，禁止从显示字符串反解析。例如 CL 的 confidence 原值为 0.923456，界面可显示 0.9235，筛选仍按原值比较。计数保留整数，合法的 0 保留为 0。缺失指标用无效值表示，界面显示“—”，CSV 留空，不参加数值阈值匹配。CSV 的转义和精度由写出层处理。

### 3. 解释汇总指标

`is_evaluated(record)` 判断是否具备评价依据。CL 看 target_class，SG 看 metrics.available，OD 看 evaluation，AD 看 target_class。页面和导出共用该判断，各自先确定统计集合。

`present_performance(metrics, context)` 将 Core 汇总映射为按 Key 对应的 `ResultMetricValue`，组成 `ResultPerformance`。平台在已有卡片组中补充 result_count、supervised_count 和 mean_time_ms。平均耗时只统计有计时的记录。继续调用 [TaskWorkspaceService](../src/modules/task/application/task_workspace_service.cpp) 的 metrics 或适用的 full_metrics，禁止对单图分数求平均来替代 Core 汇总。

[AD](ad-inference.md) 仅用已标注样本计算图像 AUROC，缺少任一类别时指标为空。

### 4. 声明导出内容

通过 `find_results_spec(task_id).exports` 取得 `ResultExportSpec`。导出声明与列定义使用同一份注册信息。`resolve_export_assets(record)` 返回 `ResultExportAssets`，从记录中取得对应资产引用。供对话框检查和写出流程共用。Task 不负责文件复制或目录发布。

| Task | 独立预测产物 | 已有可视化 |
|---|---|---|
| CL | 预测已含在 results.csv 中 | heatmap_path |
| SG | mask_path 对应的类别索引图 | visualization_path |
| OD | 由检测记录生成 predictions.csv，零框图片保留结果行 | 无 |
| AD | map_path 对应的异常图和 mask_path 对应的二值图 | heatmap_path |

四个 Task 均保留 results.csv 和 performance.csv。继续使用 [ResultsExportRequest](../src/modules/task/integration/exchange/results_export.h) 和 [export_results_package](../src/modules/task/integration/exchange/results_export.cpp)。集成层负责格式编码、元数据、复制前复查、临时目录与完整发布。所选资产缺失时明确阻止该项导出。详见[导出规范](results-export.md)。

### 5. 公共页面与组件

保留 ResultsWorkspace 负责分支选择、刷新、状态、导航和导出入口。复用 SampleFilter、Metric Filter 和 [result_metrics_view](../src/modules/task/ui/results/result_metrics_view.h)。表格、卡片与导出对话框沿用页面内部实现。独立复用需求出现后再提取组件。无需引入通用表格引擎或为每个 Task 建立页面。

## 三种范围

| 消费者 | 选取规则 |
|---|---|
| 结果表格 | 当前分支经过 Sample Filter 与 Metric Filter 后的行，按当前排序显示 |
| 页面 Performance | 在当前表格行中保留 included 的记录，再应用 Performance Scope |
| 导出 | 打开对话框时冻结分支及可选范围。默认取筛选后的全部行并保留表格顺序，另一选项取当前分支全部结果。高亮行、included 标志和页面 Performance Scope 不额外缩小导出范围 |

导出表格、汇总和产物必须使用同一批图片。按导出集合重新请求 Core 统计。对话框打开后即使新推理完成，也不能混入新结果。空范围不可导出，导出不改选择或项目数据。

## 迁移顺序

起点为 [ResultsWorkspace 声明](../src/modules/task/ui/pages/results_workspace.h)和[页面实现](../src/modules/task/ui/pages/results_workspace.cpp)。[字段与行结构](../src/modules/task/presentation/results_spec.h)、[类型化接口](../src/modules/task/presentation/results_presentation.h)和[公共字段及注册入口](../src/modules/task/presentation/results_presentation.cpp)均位于 presentation。四个切片分别为 [CL](../src/modules/task/presentation/cls/results_cls.cpp)、[SG](../src/modules/task/presentation/sg/results_sg.cpp)、[OD](../src/modules/task/presentation/od/results_od.cpp)、[AD](../src/modules/task/presentation/ad/results_ad.cpp)。

| 阶段 | 从哪里提取 | 完成检查 |
|---|---|---|
| P2.1 | configure_table 和 rebuild_performance_cards 的字段声明 | 四套字段的 Key、标题、顺序和数值属性一致，未知任务明确拒绝 |
| P2.2 | collect_rows 的 Task 取值，衔接 sort_rows、refresh_table、Metric Filter | 同一原值供排序、筛选和 CSV 使用。验证零值、缺失值、精度、同名图片及排序后跳转 |
| P2.3 | refresh_performance 和导出中的评价判定 | 对照三种范围、缺失计时、无标注记录和 AD 单类别时指标为空 |
| P2.4 | export_results 的内容选择与资产解析，核对 results_export.cpp | 两种导出范围、缺失资产、空检测和快照稳定性符合原协议 |
| P2.5 | 清理页面内重复分派，更新组件目录和本文的实际入口 | 切换模型、权重、空分支无残留。保持页面布局、交互、计算方式、导出格式、Core 与项目协议。构建 Qt，单独记录人工验收结果 |

后续新增 Task 时，先注册结构并填写类型化取值，再按需提供汇总和产物。若仅增加一个已有类型的单图字段，应能通过字段定义和该 Task 的取值逻辑完成接入，不必修改平台排序、筛选或 CSV 的公共流程。
