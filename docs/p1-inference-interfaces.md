# P1 推理展示接口契约

**已实施，Qt Release 构建通过。** 项目负责人在旧项目和新项目中试用后未发现异常，P1 人工验收通过。[架构与迁移计划](task-architecture.md)确定了归属，[Inference Pipeline](pipelines/inference.md)确定了业务阶段。本文仅覆盖实时预览、历史解释和只读展示。
## 强制验收条件

1. 同一有效预测的实时与历史解码可以不同，输出的类别、几何、颜色、透明背景、热力图及状态语义必须等价。
2. PreviewLayers 分开提供 QImage mask、QImage heatmap、boxes、source_size 和图像级 prediction。CL 使用热力图和类别，SG 使用掩码，OD 使用框和原图尺寸，[AD](ad-inference.md) 同时提供二值掩码、热力图、判定颜色与分数。不引入独立图层管理系统。
3. 每次完整替换预测，空结果覆盖旧预测并关闭失效属性菜单。已完成但无预测与未收到实时记录必须区分。
4. 未知 Task 必须清空并明确拒绝，禁止自动选择默认画布。Host 只管理页面上的画布生命周期，Task 只提供展示数据。
5. 保留 Workflow、Node、model_id + weight_id、sample_id 和图片路径的既有查询规则，实时索引仍按运行分支和路径定位。

## 一次预览如何到达页面

1. [InferenceJob](../src/modules/execution/integration/inference_job.cpp) 在样本文件关闭后，从当前报告取出轻量数据。保留现有批次、通知时机和队列投递方式。
2. [ExecutionModule](../src/modules/execution/application/execution_module.cpp) 过滤已失效作业，按活动 Node 转交。[TaskWorkspace](../src/modules/task/ui/task_workspace.cpp) 以图片绝对路径生成当前键，通知推理页和运行回看。
3. [InferencePreviewIndex](../src/modules/task/presentation/inference_preview_index.cpp) 在 GUI 线程选择来源。begin 固定运行分支，finish 清空实时索引并刷新。非运行期读取当前选择的分支。
4. Task 展示函数将选中的记录转换为现有 PreviewLayers。推理页和运行回看使用同一个 lookup，各自保留已有布局和显示范围。

[make_preview](../src/modules/task/application/inference_preview.cpp) 和 [present_prediction](../src/modules/task/presentation/prediction_presentation.h) 按实际类型分派。路径为空只表示没有该图片资源，不能用来推断 Task。

## 接口一 · 实时数据

保留 [InferencePreview](../src/modules/task/application/inference_preview.h) 的 image_path 和传递路径。把并列的可选字段收敛为一个按值持有的 payload，使用 std::variant。按 Core 的样本记录类型显式重载 make_preview(record)，放在 Task 的应用层，Job 只负责访问具体记录和投递。四种负载均无 QWidget、QImage、Core 报告引用或持久化字段。

| 输入类型 | 轻量负载 | 无预测或无资源时 |
|---|---|---|
| ClsResult | ClsPreview，predicted_class 和 heatmap_path | 无图不改写类别含义，标签沿用现有有效性约定 |
| SgResult | SgPreview，mask_path | 缺图不显示旧 Mask |
| OdResult | OdPreview，source_size 和 detections | 空向量表示已完成且无框 |
| AdResult | AdPreview，ng、score、mask_path 和 heatmap_path | 保留布尔状态，不借用 CL 的类别字段表达传输语义 |

按样本记录的实际类型构造负载，避免先默认构造为某个 Task 再逐项赋值。生产者与消费者应显式覆盖所有变体，新增类型漏接时在编译期暴露。实时缓存按键插入或替换。保持预览轻量，不复制完整历史报告。

## 接口二 · 来源定位与结果解释

保留现有 [lookup(service, path, sample_id) → PreviewLayers](../src/modules/task/presentation/inference_preview_index.h)。该入口负责定位分支、模型、图片与来源，并传入只读类别上下文。Task 展示函数不访问服务、选择状态或页面。

各 Task 在 presentation/{id} 提供同名重载。以 OD 为例。

```cpp
PreviewLayers present_prediction(const OdPreview& live, const PresentationContext& context);
PreviewLayers present_prediction(const jocelin::result::od::OdResult& saved,
                                 const PresentationContext& context);
```

PresentationContext 只借用模型类别快照和当前节点类别，生命周期限于一次解释。入口用 std::visit 按负载或 ResultReference.result 的实际类型分派。两种输入在同一 Task 内复用映射，保留各自必要的解码。输出使用 mask、heatmap、boxes、source_size 和 prediction，展示项的命中回调必须自持所需几何。

- CL 和 AD 共用热力图显示机制，CL 映射模型类别，AD 依据 ng 解释 OK/NG。缺图时仍须区分无图与无预测，无热力图时保留可用的类别或状态。
- SG 实时读取已写出的类别索引图，历史沿用 [prediction_overlay_from_result](../src/modules/task/presentation/result_presentation.h) 和 Core 的区域渲染。复用颜色映射与纹理。类别颜色缺失时，历史与实时预览统一采用原实时预览的备用色，标注编辑器的配色规则保持不变。避免传输完整 Region。输入精度不同，验收关注语义和对齐。
- OD 复用 [present_detection 和 present_detections](../src/modules/task/presentation/results/detection_result_presentation.h)。保留原图尺寸、属性和命中规则。

**来源顺序**。先定位当前 Node 下的 model_id + weight_id。实时缓存命中就消费该记录，包括空框或空图。未命中才按当前分支、source_sample_id 和图片路径查找历史。找不到模型、历史或匹配图时返回空展示并清除旧预测。沿用现有实时路径键，本阶段不改样本标识或项目格式。

## 接口三 · 页面组装

增加一个仅供 [InferenceWorkspace](../src/modules/task/ui/pages/inference_workspace.cpp) 使用的 InferenceCanvasHost，封装现有画布栈、图片缓存键和图层开关转发。[展示方式映射](../src/modules/task/ui/results/inference_canvas_spec.h)负责显式选择，推理页与运行回看共用支持范围。[Host](../src/modules/task/ui/results/inference_canvas_host.cpp) 不含 Task 名称判断。不把 QWidget 工厂加入应用层 TaskModuleDefinition。

| 操作 | 约定 |
|---|---|
| bind(task_id) | 绑定展示方式并提供现有图层标题。CL 使用 ClassificationCanvas 和 Heatmap，SG、OD、AD 选择 ImageResultCanvas，AD 可独立控制 Prediction 和 Heatmap。未知任务清空并报告不支持 |
| show_image(path) | 返回加载是否成功。保留路径、修改时间、大小和任务组成的缓存键。同图切换权重只更新预测，加载失败清空并允许重试 |
| set_prediction(layers) | 一次替换全部预测。通用画布同时更新叠加图和结果项，分类画布更新热力图。空值也要传递 |
| set_prediction_visible(visible) | 保留开关状态，隐藏时关闭属性菜单并禁止预测命中 |
| clear() | 清除当前图像、预测、缓存键及过期交互状态 |

保留两套显示行为。[ClassificationCanvas](../src/modules/task/ui/annotation/cls/classification_annotation.cpp) 使用 QLabel 等比缩放，[ImageResultCanvas](../src/modules/task/ui/results/image_result_canvas.cpp) 支持自动方向、平移缩放和命中。保留现有控件标识、透明度和图层标题。未来只有在交互等价得到确认后再考虑合并。

[RuntimeReview](../src/modules/task/ui/pages/runtime_review.cpp) 保留自己的 ImageResultCanvas、标注底层和预测文本区。只共用 lookup 与通用画布的预测替换逻辑，不引入第二个画布栈。保留隐藏时延迟刷新和图片键匹配。推理页不新增预测文字控件。

## 实施与验收顺序

1. 先迁移结果解释，保持外部 lookup 稳定。再把 Job 和实时消费端一起切换到明确类型，避免提交半套传递协议。
2. 封装推理页画布的创建、绑定、清空、更新与开关。核对服务解绑、无选图、开始、结束、失败和停止路径。运行回看只替换预测层。
3. 构建现有 Studio 目标。按 [Inference 验收场景](pipelines/inference.md) 对照四个 Task。额外检查 OD 尺寸不一致时不绘制框、旧弹窗关闭，SG 颜色与透明背景，CL 和 AD 无热力图时不误判为检测。多图样本切图、运行中浏览其他模型和结束后回看均不得串分支。
4. 验收后记录实际接口及入口，更新组件目录，再判断哪些模式适合 P2。

**范围外**。不变更执行批次、推理阈值、Core Result、存储协议、标注编辑器、Results 表格和导出。InferenceWorkspace 中 OD 样本行与 SG Patch 设置属于其他职责，分别随 P3 样本和 P5 模型配置审查。无需为 OCR 预建类型或独立图层。
