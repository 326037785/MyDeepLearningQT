# Annotation Pipeline · P4

[编辑器和组件接入契约](../p4-annotation-interfaces.md)定义挂载接口和实施顺序。

[接入清单](../adding-task.md) · [工具分层](../annotation-tool-layering.md) · [类别与标注规范](../annotation_spec.md)

输入为当前 TaskNode 的样本、图像、类别及已有目标。输出为已确认的目标与标注状态。可用性由 Task 声明，[AD](../ad-inference.md) 固定 OK、NG，清除后回到未标注。

| 阶段 | 平台 | Task 与阶段输出 |
|---|---|---|
| Load Sample | 浏览、缩略图、视口与图片切换 | 将样本目标载入编辑暂态 |
| Compose Tools | 提供手势、ROI、类别面板 | 选择工具、模式、目标及可用操作 |
| Edit Target | 编辑组件更新局部草稿和撤销历史 | 选择编辑对象、标签映射和操作范围 |
| Validate | 在提交或切换时触发 | 判定合法性、空目标和待确认状态 |
| Commit | 经服务提交，刷新关联视图 | 提交确认后的目标和状态，取消时保留原有数据 |

只读预测与标注草稿独立。ROI 工具维护手势，应用到哪些样本及目标影响由原有业务入口决定。类别顺序、删除和目标重映射保持同一操作。

**接入入口**。在 [TaskAnnotationSpec](../../src/modules/task/ui/annotation/annotation_editor.cpp) 声明可用性和工厂。[AnnotationHost](../../src/modules/task/ui/annotation/annotation_host.cpp) 负责挂载与共享交互。参考 [CL](../../src/modules/task/ui/annotation/cls/classification_editor.cpp)、[SG](../../src/modules/task/ui/annotation/sg/segmentation_editor.cpp)、[OD](../../src/modules/task/ui/annotation/od/detection_editor.cpp) 绑定样本、提交和只读预测。

**验收**。验证 CL 选类、SG 未完成空目标与确认纯背景、OD 确认空框、AD 多选赋值与清除。切换样本时核对取消、撤销、ROI 和只读预测互不污染。
