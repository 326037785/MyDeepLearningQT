# Studio 错误码清单

Studio 的错误码由 `studio::ErrorCode` 定义。错误的唯一标识是 `(错误域, 错误码)`。Studio 和 Core 各自分配号段并维护各自的清单，两个错误域可以使用相同的数值。号段描述 Studio 内部的业务分类。

## 号段

| 数值范围 | 业务分类 |
| --- | --- |
| 1000–1999 | Studio 通用 |
| 2000–2999 | Project 和 Workflow |
| 3000–3999 | 执行编排 |
| 4000 起 | 按实际接入的业务分配，每千号为一段 |

## 已注册错误码

| 数值 | 枚举名称 | 所属领域 | 语义说明 |
| --- | --- | --- | --- |
| 2000 | `ErrorCode::ProjectWriteFailed` | Project 和 Workflow | Studio 无法将项目资产原子写入指定路径。诊断包含目标路径和系统错误。 |
| 2001 | `ErrorCode::InvalidStagedInferenceMetadata` | Project 和 Workflow | Studio 准备发布推理结果时，暂存的样本元数据无法解析为 JSON 对象。诊断包含文件名和解析原因。 |
| 3000 | `ErrorCode::TrainingCheckpointUnavailable` | 执行编排 | Studio 处理已完成或已暂停的训练结果时，找不到该状态要求登记的 checkpoint。诊断包含预期路径。 |

## 接入规则

- 错误码由判定失败的业务模块赋值。新增、修改或停用错误码时，在同一次变更中同步清单和枚举。数值在 Studio 域内唯一，停用后保留数值。
- 跨项目传递时保留原始错误域、错误码和诊断。Core 提供 `Exception::code()` 和 `what()` 时，由 Studio 直接接收。有明确调用来源的旧异常保留该来源及诊断，码位留空。来源无法确定时记为 `Unknown`。
- Worker 将可选的错误值随现有结果交给 GUI 线程。错误值的存在表示失败，诊断文本可为空。同步调用在所属命令边界处理。暂停、停止、完成和设备回退继续使用现有结果和通知。
- `ExecutionModule` 继续管理完成和解锁，`ProjectManager` 继续管理结果提交和回滚。Core 计算失败后，清理失败另记一条日志。Core 成功后发生的 Studio 提交失败由实际失败点决定错误域和码。
- 页面显示操作状态与可本地化提示。活动日志和训练日志记录完整诊断，格式为 `[域:码] 诊断`。旧异常使用 `[域] 诊断`。UI 可以增加操作上下文。
