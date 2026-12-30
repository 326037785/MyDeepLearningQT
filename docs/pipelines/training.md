# Training Pipeline · P5

[接入清单](../adding-task.md) · [模型生命周期](../model-lifecycle-regulations.md) · [运行与数据范围](../project-overview.md)

输入为 Task 配置、样本范围、已注册的模型规格和可选训练来源。输出为运行状态、监控数据及可登记的权重。平台维护调度，模型决定训练方式。

| 阶段 | 平台 | Task 或模型提供 |
|---|---|---|
| Resolve Model | 解析当前节点、规格、继承或迁移来源 | 模型适用性和类别兼容规则 |
| Configure | 公共设置、控件锁定、模型列表 | 参数可见性、有效值及模型相关设置 |
| Validate | 设备、来源、样本和资源检查 | 目标、类别、输入尺寸和集合约束 |
| Build Request | TaskWorkspaceService 组装 Core 请求 | 任务字段与模型选择的有效训练配置 |
| Execute | Execution 管理启停和生命周期 | 适用的训练方式，具体计算由 Core 执行 |
| Monitor | 展示进度、曲线、资源和日志 | 有意义的字段、单位与缺失值 |
| Finalize | 按已有规则保存 Checkpoint、登记权重、报告失败 | 沿用公共结束流程，特殊输出单独说明 |

**接入入口**。见 [P5 训练配置与组件组装](../p5-training-interfaces.md)。TrainingSettings 按模型规格的字段白名单直接消费。默认训练不展示来源模式。Fit 与 Epoch 由模型决定，页面和请求共用执行规则。

**权重选择**。Training 与 Inference 都允许勾选多个分支删除。行首覆盖该行全部分支，部分选择显示半选。多选后启动训练应提示“请选择想要继承/迁移的权重”。只有合格的单个来源可用于继承或迁移，顶部全选不指定来源。无勾选时直接训练，不显示默认权重策略。

**验收**。覆盖多选删除与单来源训练、OD 输入限制、SG 特有配置、两种 AD 模型的有效参数。训练仅使用 LibTorch，保持按 Epoch 调度、暂停保留运行环境并锁定设置、恢复和停止时的 Checkpoint 规则。
