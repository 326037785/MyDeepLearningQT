## Task 样本快捷导入（Add Samples）

在 Task 的 Data、Annotation 和 Inference 页面增加统一的 Add Samples 入口，允许用户在数据准备、标注及推理过程中直接导入新样本，无需返回 Workflow 中的 DataNode 执行图像加载操作。

DataNode 与 Task 采用一对多关联关系：一个 Task 仅关联一个 DataNode，一个 DataNode 可以被多个 Task 共享。Add Samples 复用现有图像导入组件及 DataNode 的数据管理逻辑，新增样本直接追加至当前 Task 所关联的 DataNode，并同步至共享该 DataNode 的其他 Task。各 Task 独立维护标注、数据集划分、模型及推理结果，新增样本按照现有样本追加规则初始化，不影响已有样本状态，不自动触发数据集重新划分。

该功能仅扩展样本导入的交互入口，不改变现有数据归属关系及 Workflow 执行逻辑，不引入独立的数据管理模块或额外的数据源选择机制。