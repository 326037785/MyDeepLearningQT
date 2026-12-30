# Sample 与 Split Pipeline · P3

[接入清单](../adding-task.md) · [样本语义](../ai_metadata.md) · [Core 请求范围](../project-overview.md)

输入为当前 TaskNode 已绑定的完整样本集合、当前操作范围和划分设置。输出为按样本关联的划分变更。筛选、选择、排除及持久化划分分别维护。

| 阶段 | 平台 | Task 与阶段输出 |
|---|---|---|
| Collect Samples | 按操作采集样本，保留 sample_id 和有序图片路径 | 提供筛选涉及的类别或目标信息 |
| Resolve Eligibility | 对所选操作查询规则 | 给出准入集合、分层依据和拒绝原因 |
| Assign Split | 手动分配、Smart Split 或解析导入 | 生成候选方案，普通 Task 复用公共分配 |
| Validate | 核对范围、完整性和目标值 | 检查每个候选值是否符合 Task 约束 |
| Commit | 完整通过后经服务应用并刷新统计 | TaskSamplePolicy 按选中样本统计，保留 AD 独立派生验证集和其他任务共享验证集的语义 |

**[P3 策略契约](../p3-sample-policy.md)**。从 [样本浏览与筛选](../../src/modules/task/ui/samples)、[划分页面](../../src/modules/task/ui/pages/dataset_split_view.cpp)、[服务](../../src/modules/task/application/task_workspace_service.cpp)及[交换校验](../../src/modules/task/application/split_exchange.cpp)追踪。AD 标注与划分没有先后顺序。手动划分、智能划分和导入均允许未标注样本进入任一集合，已标注的 NG 仅可进入 Test。启动训练时检查本次选中的 Train 和 Validation 样本，只有全部标为 OK 才能训练。

## 外部交换

[编解码器](../../src/modules/task/integration/exchange/split_codec.cpp) 使用单文件 JSON 或 YAML，字段与语义一致，无 `version`。根对象仅含 `samples` 数组，每项含 `sample_id`、有序 `image_paths`、`split`。模板由当前项目导出，用户只需填入 train、val、test 或 exclude 即可导入。val 在项目内映射为 validation。Current split 导出当前方案。导出不改变选择或划分。

**验收**。两种格式分别验证填完模板后导入、当前方案往返、重复或缺失 ID、未知 ID、图片顺序变化、全部排除及 AD 非法分配。失败不写入部分方案。核对未划分样本作为 Test 展示时原值和手动标志不变。
