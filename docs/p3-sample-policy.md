# P3 样本筛选和划分策略

**已实施，人工验收通过。**沿用 [Sample 与 Split Pipeline](pipelines/split.md)。样本身份、类别顺序、手动标记、可见范围和项目格式沿用现有契约。平台维护控件、选择、分配算法、文件交换与请求构造。应用层的 TaskSamplePolicy 解释样本，UI 只消费策略给出的选项和限制。

## 五个扩展点

| 接口 | 输入与输出 | 消费者 |
|---|---|---|
| filterable_classes | 从 Node 的有序类别得到可筛选的类别下标 | SampleFilter 菜单 |
| matches_class | 判断已标注样本是否命中任一选中类别 | 共享样本筛选器 |
| sample_classes | 取去重、有序、有效的类别下标 | Smart Split 类别覆盖 |
| split_stratum | 给出派生验证集使用的分层标识 | 训练请求构造 |
| split_eligibility | 给出 Train、Validation、Test 可用性和拒绝原因 | 手动与批量分配、自动划分、导入、训练校验 |

| Task | 类别依据 | 分层 | 集合规则 |
|---|---|---|---|
| CL | class_label | 单图类别 | 保留现有范围 |
| SG | Region 的 Run 标签，筛选与自动分配忽略背景 0 | 保留原掩码标签组合及空目标 | 保留现有范围 |
| OD | 检测框类别 | 区分空目标与有框目标 | 保留现有范围及训练时额外约束 |
| AD | 图像级 class_label，0 为 OK，1 为 NG。存在缺陷区域时按 NG 解释，不遍历 Run 匹配类别 | 图像类别 | 已标注、类别 0 且无区域才可进 Train 或 Validation，Test 沿用原导入准入规则，可含 OK 和 NG |

未选择类别时不额外排除未标注样本。未知任务不能按 SG 解释。筛选不得修改标签、选中状态或实际划分。保留 AD 新数据原有的默认标注流程，策略本身只读。

## 实现入口

- [TaskSamplePolicy](../src/modules/task/application/task_sample_policy.cpp) 定义任务与目标的映射。CL 和 AD 复用图像级标签，SG 和 OD 分别读取区域和框。筛选可在第一次匹配时返回，Smart Split 则收集全部有效标签。
- [SampleFilter](../src/modules/task/ui/samples/sample_filter.cpp) 负责菜单与筛选状态。[SampleBrowser](../src/modules/task/ui/samples/sample_browser.cpp) 的右键菜单仅启用整组选中样本都允许的集合。[DatasetSplitView](../src/modules/task/ui/pages/dataset_split_view.cpp) 按同一规则启用单图按钮。
- [TaskWorkspaceService](../src/modules/task/application/task_workspace_service.cpp) 的 set_sample_splits 统一提交单张和批量划分，assign_smart_split 在候选分配期间只更新临时槽位。[split_exchange](../src/modules/task/application/split_exchange.cpp) 将外部值规范化后检查同一份准入规则。
- [Workflow 持久化](../src/modules/workflow/storage/workflow_document.cpp) 当前保存 AD 的 region_file，未单独保存图像级 class_label。已标注的区域样本即使没有恢复图像标签也能匹配 NG。对没有区域且只有内存中 NG 标签的样本，现有项目格式无法独立恢复该标签。P3 不迁移存储格式，也不从预测或文件名推断真实标签。

## 操作边界

- 手动单选和多选先校验整个范围。任一样本不允许进入目标集合就拒绝整次操作，不部分写入。
- Smart Split 保留现有种子、占比目标、分层和手动锁定逻辑。初次分配、移动、覆盖修复和双向交换均须满足准入。准入优先于比例，受限样本可能使 Test 超过目标比例。
- 对自动分配的样本，若所有合法集合的比例都是 0，提示原因并保留原划分、手动标记及设置。例如范围含 NG 且 Test 为 0，应先启用 Test 或调整范围。有效的手动固定分配不受自动比例限制。旧项目中不合法的手动锁定需要显式改派或重置，普通 Smart Split 不擅自覆盖。
- JSON 和 YAML 仍用单文件、相同字段、无版本字段，val 先映射成 validation。exclude 仅排除。预览和提交均按当前绑定核验。导出只读。
- 不在打开项目时重写旧划分。构造训练请求前再次校验实际选中的训练与验证样本，禁止把不合格样本强制写成 OK。保留 AD 独立验证样本的要求。

## 验收

核对四个 Task 的类别菜单和匹配结果、SG 背景、OD 空框，以及 AD 单独勾选 OK 或 NG。检查混选批量拒绝、Smart Split 各阶段、Test 为 0、手动锁定与重置、导入失败、旧项目非法分配启动训练。只改变本次作用域，失败不改变划分或设置。
