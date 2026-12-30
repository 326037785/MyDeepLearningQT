# P5 Training 训练配置与组件组装

## 已确认的边界

TrainingSettings 保存训练参数全集。按已登记的 Task、Capacity、Index 直接选取白名单字段。值只有一份，公共页面与请求构造读取相同定义。不增加 TrainingProfile、EffectiveTrainingSettings、supports_xxx、字段副本或动态表单。字段可以独立增减，使用者只依赖自己选用的字段。切换规格和刷新页面不应改写未选用的参数。

直接点击训练无需指定来源，界面和启动请求不再定义 New 模式。指定来源时沿用 Inherit、Transfer，Resume 续接原运行。默认权重初始化留在现有 Core 加载路径。保留模型创建记录和旧日志的存储语义。多选仍用于删除，启动训练时沿用单来源提示。

## 接口与归属

| 阶段 | 复用或提取 | Task 或模型提供 |
|---|---|---|
| Resolve Model | ModelSpecCatalog、ProjectModelBrowser、training_source_weight、training_launch_request | 完整模型规格、兼容性及类别空间 |
| Configure | TrainingSettings、模型规格选择、输入尺寸、Patch、训练参数、优化器、AugmentationDialog | 字段白名单、尺寸选项和 Fit 或 Epoch 执行规则 |
| Validate / Build Request | TaskWorkspaceService::build_training_request、TaskSamplePolicy、公共超参数写入 | CL 类别、SG 区域与分块、OD 框与尺寸、AD OK/NG 和评分 |
| Execute | TrainingLaunchRequest、TrainingJob、ExecutionModule、JobQueuePanel | 沿用 Core 的训练实现 |
| Monitor | TrainingProgress、TrainingMonitor、内部 LossChart、ResourceMonitorWidget | 使用已有指标名和值，缺失值沿用原显示 |
| Finalize | 沿用 Checkpoint、ModelList、日志与项目保存 | 需要登记的有效输入尺寸等模型信息 |

尺寸编辑、分块编辑和参数控件按能力组合，具体布局沿用现有页面。OD 训练和导入共用预设。SG 分块恢复沿用模型记录。AD 的 EfficientAD 按配置执行 Epoch，PatchCore 使用一次 Fit，保留调度所需的一次执行。不能用控件禁用状态推断执行方式。

## 代码入口

- [字段白名单](../src/modules/task/application/training/training_fields.h)列出各规格有差异的训练字段。公共项直接读取。训练设置编辑与请求构造分别通过同一份白名单决定哪些字段可以写回、哪些字段发送给 Core。Fit 判定独立于字段显隐。
- [训练来源](../src/modules/task/application/training/training_source.cpp)复用已有服务入口。无指定来源的请求不填写 mode，执行层沿用 Core 默认加载。run.json 保留原有 source_mode 编码。
- [请求组装](../src/modules/task/application/training/training_request.cpp)从提交的设置和节点样本生成请求。排队后使用已提交的规格和参数，恢复时保留旧模型的分块几何。
- [组件目录](platform-components.md)列出训练设置、输入尺寸和监控区。LossChart 在 TrainingMonitor 内使用，沿用已有历史文件格式。

## 实施顺序与人工验收

1. 统一字段白名单、模型执行规则与参数提交。核对两种 AD 模型来回切换后 Epoch 配置保留。
2. 提取设置组件，核对 OD 尺寸、SG 整图与分块、CL 公共配置及训练时的锁定。
3. 收敛训练来源，核对直接训练、继承、迁移、多选删除与暂停恢复。
4. 拆出训练样本准备和请求配置，保留样本范围、目标解释、验证划分及旧项目格式。
5. 提取监控区域，核对实时指标、历史曲线、日志、队列及结束状态。构建 Qt Release 后交由用户验收。

不改 Core、项目文件格式、训练调度、暂停保留运行环境或停止保存规则。新增组件须有现有消费者。
