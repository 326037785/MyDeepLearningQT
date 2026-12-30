# Qt 新增 Task 接入清单

先读[架构与迁移状态](task-architecture.md)、[现有组件](platform-components.md)和[模块扩展规则](adding-modules.md)。本清单也适用于只接入某一个阶段的工作。先确定目标范围，再填写适用项。

## 接入顺序

1. 核对 Core 类型、模型注册、请求与结果。明确 Task ID、模型规格、样本和类别语义。下层缺少必要能力时先记录缺口，避免在 Widget 中补算法。
2. 核对 [Task 身份](../src/modules/task/application/catalog/task_module_catalog.h)和[模型规格](../src/modules/task/application/catalog/model_spec_catalog.h)。只新增模型变体时沿用原 Task。核对 Workflow 节点入口、图标、翻译及可用性。
3. 按下表逐项记录复用、特化或不适用的阶段。对特化项给出输入、输出、所有者、组装位置和失败行为。尚未迁移时从文档列出的现状入口追踪调用。
4. 按 [P6 应用与集成](p6-integration.md) 核对样本映射、推理输出、指标、交换与持久化。新增持久字段时按模块规范同步审查读写、精确字段列表及兼容性。展示数据不得成为项目真值。
5. 按适用 Pipeline 验收，验证原 Task 行为、空结果、切换样本与分支、重新打开项目等受影响场景。构建方式见 [README](../README.md)。更新组件目录与相关 Pipeline。

| 接入点 | 需要回答的问题 | 可参考 |
|---|---|---|
| [Annotation](pipelines/annotation.md) | 有无编辑器，选择哪些工具，如何确认空目标 | OD 的框、SG 的区域、AD 固定 OK/NG 赋值 |
| [Split](pipelines/split.md) | 样本如何分层，哪些集合允许进入 | AD 的 OK/NG |
| [Training](pipelines/training.md) | 哪些参数和模型有关，如何控制训练 | 两种 AD 训练方式 |
| [Inference](pipelines/inference.md) | 如何筛选、解释并展示运行中与已保存的结果 | Filter 注册、OD 展示项 |
| [Results](pipelines/results.md) | 指标、列、行、导出内容和缺失状态是什么 | ResultsWorkspace 和 results_export |

## 每个差异点的最小记录

| 项目 | 填写内容 |
|---|---|
| 适用阶段 | Task、具体模型或所有使用该能力的页面 |
| 契约 | 输入来源、输出含义、空值和错误处理、允许的副作用 |
| 复用 | 组件入口、参考 Task、缺失能力及理由 |
| 落点 | 规则、展示、注册和消费者的实际位置 |
| 验收 | 正常、空结果、切换与回归场景，区分已验证和待验证 |

例如仅做 OCR 推理展示时，先确认 Core 的几何和文字字段，再对照 OD 的框映射和现有标签绘制能力。若需要多行排版，单独记录该能力缺口。无需为其他阶段创建占位实现。
