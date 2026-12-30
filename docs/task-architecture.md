# Qt Task 架构与迁移计划

**已确认的方向（B+C）**。保留 Data、Annotation、Split、Training、Inference、Results 的业务页面和交互。按 Task 组织差异，按能力复用平台组件，用 Pipeline 文档标明扩展位置。P0 建立开发契约，P1 至 P6 是迁移计划。未迁移的代码以各阶段列出的现状入口为准。

新增任务先读[接入清单](adding-task.md)和[平台组件目录](platform-components.md)。主窗口模块化沿用[原计划](ui-modularization-plan.md)，领域和存储边界见[模块规范](adding-modules.md)、[项目概览](project-overview.md)和[样本元数据](ai_metadata.md)。

## 顶层设计原则

**Task 是组装工厂，平台是零部件供应体系，Pipeline 是生产工艺。**

- 平台按能力提供 Canvas、ROI、标注工具、Filter 和数据读写等标准组件。
- Task 选择并组装组件，负责特有字段、关联关系和业务语义。组装沿用现有函数和显式分派，无须引入工厂类。
- Pipeline 规定组装顺序、输入输出和验收条件。处理阶段变化不要求新增数据类型，同一职责内直接使用已有结构，跨所有权边界按需复制。

## 责任划分

| 归属 | 决定什么 | 例子 |
|---|---|---|
| 业务页面和 TaskWorkspace | 何时触发、装配与刷新，如何协调当前样本和结果分支 | 切换权重、清空旧预测、挂载标注内容 |
| 平台组件 | 如何完成一种通用交互或绘制 | ROI 手势、视口、带标签的框、模型列表 |
| Task 切片 | 输入输出的业务含义、使用哪些组件、哪些阶段适用 | SG 背景类、OD 空目标、AD 准入、CL 标签 |
| Task 内的模型规则 | 同一 Task 下具体模型的训练方式与参数适用性 | PatchCore 的 Fit 和 EfficientAD 的 Epoch |
| Application 与 Execution | 校验、构造请求、调度、关联结果，调用 Task 规则 | TaskWorkspaceService、训练与推理 Job |
| Integration 与 Workflow | 文件交换、持久化、按类型恢复、资源归属 | 分支记录、项目读写、导出 |
| Core | 算法、几何、预测过滤、指标与类型定义 | 推理结果、训练运行环境、Mask 生成 |

TaskNode 持有样本关联、有序类别、标注、划分、模型和推理结果。Widget 只保留视口、编辑暂态和选择等交互状态。按 Workflow 和 Node 限定 model_id + weight_id，禁止用格式或精度替代分支身份。继续遵守[生命周期规范](model-lifecycle-regulations.md)。

## 切片与依赖

- 在现有层内按 Task 聚合变化。以 src/modules/task 为根，新差异可归入 application/tasks/{id}、presentation/{id}、ui/tasks/{id}。分别容纳业务规则、结果解释和界面组装。现有 ui/annotation/{id}、ui/filters 等有效入口保持可用。出现真实差异时再建文件。
- 页面消费组装结果。通用控件依赖展示数据或交互契约，不引用具体 Task。服务和存储不依赖 QWidget。注册沿用显式、静态方式，应用层目录只登记身份和可用性，UI 组装留在 UI 层。
- 一个业务动作只有一个应用入口。把规则从页面移出时仍由原服务协调，避免 UI 与请求构造各自维护一套判定。模型选项按 Task、Capacity、Index 匹配已注册规格。
- 允许在注册、类型适配、合法性检查与持久化边界显式分派。未知类型应明确报告或停用相应能力，禁止借用最后一个已知 Task 兜底。
- Pipeline 约定阶段语义、输入输出和责任方。允许复用默认实现、跳过不适用阶段和局部扩展。文档中的顺序表达业务依赖，异步预览可以逐批发生。新增阶段先验证现有契约是否确实无法表达需求。

当前范围不含重写页面、全量目录迁移、动态插件、统一大接口、运行时 Pipeline 引擎、完整图层系统、通用 UI 生成器、Core 算法或 Project 格式变更。公共组件按实际复用需求提取，视觉遵循[设计系统](ui-design-system.md)。

## 分阶段交付

P0 文档已建立。[P1 推理展示](p1-inference-interfaces.md)已通过旧项目和新项目的人工验收。[P2 Results 接口契约](p2-results-interfaces.md)已通过人工验收。[P3 样本策略](p3-sample-policy.md)已通过人工验收。[P4 标注组装](p4-annotation-interfaces.md)已通过人工验收。P5 按[训练配置与组件组装](p5-training-interfaces.md)完成并通过人工验收。P6 见[应用与集成收尾](p6-integration.md)。

| 阶段 | 迁移范围与现状入口 | 完成条件 |
|---|---|---|
| P0 文档 | 本文、组件目录、接入清单、五份 Pipeline | 能从一个入口找到每个阶段的责任、参考实现与验证方法 |
| P1 [Inference](pipelines/inference.md) | InferenceJob、InferencePreviewIndex、InferenceWorkspace、RuntimeReview | 四个 Task 的实时与回看共享结果解释，页面不按任务名二选一切画布，空结果清理正确 |
| P2 [Results](pipelines/results.md) | ResultsWorkspace、results_export | Task 提供指标字段、列、行和导出差异，公共页面保持排序、联动和范围语义 |
| P3 [Sample 与 Split](pipelines/split.md) | SampleBrowser、SampleFilter、DatasetSelectionView、DatasetSplitView、split_exchange | 共用浏览与划分流程，准入规则有明确归属，各入口无意外行为变化 |
| P4 [Annotation](pipelines/annotation.md) | TaskWorkspace 和现有标注编辑器 | 显式挂载编辑器与工具，保留编辑历史、类别与 ROI 语义，AD 复用图像级赋值 |
| P5 [Training 与模型](pipelines/training.md) | TrainingWorkspace、model_actions、请求构造 | 区分 Task 与模型差异，保持权重选择、调度及暂停恢复 |
| P6 应用与集成收尾 | TaskWorkspaceService、交换模块、workflow_document | 归拢剩余规则和类型适配，旧项目可读，分支关联及节点隔离不变 |

各阶段只迁移当前业务链所需的代码。先记录现有行为，再核对组件、明确接口、迁移四个 Task、独立构建并按阶段场景验收。记录静态检查、构建、运行观察和人工验收各自的结果。验收后更新目录与契约，再推广下一阶段。P1 是样板，后续接口根据实际经验决定。

最终检查可用 OCR 做纸面推演。若 Core 已提供识别结果，平台也具备所需绘制能力，则接入者只需找到 Task 注册、识别区域与文字映射、结果字段及相关验证入口。若缺少文字布局能力，应先说明缺口及复用场景。
