# Qt UI Design System

本文以已验收的 Training、Results、Log 为视觉基准，记录现有实现、复用入口和后续候选工作。资产盘点方案已通过验收。选择控件、输入控件与 RangeSlider 经当前环境 Gallery 抽测后，已获准推广为生产默认样式；这不代表业务页面、高 DPI 或多缩放已全面验收。入口与覆盖范围见第 7 节，剩余优化见第 9 节。

## 1. 基准与职责

| 层级 | 负责什么 | 不负责什么 |
| --- | --- | --- |
| 全局主题 | 基础控件外观、文字角色、颜色、边框、交互状态、通用进度条 | 推理状态计算、项目读写、模型选择 |
| 公共组件 | 可重复使用的组合结构与交互；数据及操作通过明确接口传入 | 创建第二套业务数据或统一业务服务 |
| 业务页面 | 数据绑定、业务命令、字段、筛选、页面布局、适用的主题变体 | 重新定义一套基础按钮、颜色或字体 |

Training 是紧凑工作区基准；Results 是分析阅读基准；Log 是简洁原生对话框基准。三者并非同一种密度，不能把 Results 的大字号铺满所有页面，也不能把 Training 的紧凑控件强加给 Results。

页面特例先按原样记录，不能因数值不同就认定需要统一。任何后续样式迁移须保持已验收页面的布局、视觉和业务交互；调整作用域或优先级也属于需要验收的实现变更。

## 2. 已有样式设施

| 设施 | 当前能力 | 复用限制 / 待处理项 |
| --- | --- | --- |
| [ui_theme](../src/common/ui/ui_theme.cpp) | QApplication 单次加载主题资源 | 当前顺序为 base → workflow → controls → selection → input → workspace → annotation → results；不可随意重排 |
| [base.qss](../src/common/ui/styles/base.qss) | 应用底色、工具栏、Dock、GroupBox、基础文字角色及状态 | 全局 QWidget 规则覆盖面大；新增规则必须检查子控件影响 |
| [controls.qss](../src/common/ui/styles/controls.qss) | 按钮、输入、列表/表格、状态徽章、图标按钮、统一进度条 | 可直接复用；没有每一种输入错误状态的完整语义目录 |
| [selection.qss](../src/common/ui/styles/selection.qss)、[input.qss](../src/common/ui/styles/input.qss) | 生产默认选择控件、输入状态、步进器和禁用主按钮样式 | compact=true 保留紧凑规格；页面局部覆盖需保留箭头空间 |
| [workspace.qss](../src/common/ui/styles/workspace.qss) | 卡片、紧凑任务布局、Training、ModelList 外容器、JobQueue、增强配置 | 混合通用属性和页面 objectName；不是所有规则都能跨页面直接使用 |
| [annotation.qss](../src/common/ui/styles/annotation.qss)、[workflow.qss](../src/common/ui/styles/workflow.qss) | 标注工具栏、视口及工作流专用规则 | 保留业务作用域，不作为所有页面的默认密度 |
| [results.qss](../src/common/ui/styles/results.qss) | 少量推理/结果视口规则 | 当前 Results 主体样式不在这里；其中若干 results* 视口名称未在当前 C++ 中检出创建点，属于待核实的历史规则 |
| [ThemeTokens / UiMetrics](../src/common/ui/ui_metrics.h) | 间距常量、基于字体与 QStyle 的控件尺寸计算、语义按钮尺寸应用 | ThemeTokens 只有间距，没有颜色/字体/圆角 token；apply_semantic_metrics 仅处理后代按钮的 iconTool/compact，不自动规范所有控件或未来新增子控件 |
| [IconProvider](../src/common/ui/icon_provider.h) | 加载现有图标；配置无文字按钮、tooltip、accessibleName 和 iconTool 属性 | configure 默认图标逻辑尺寸 20；icon 当前把 SVG 渲染为 24×24 pixmap，高 DPI 清晰度需要后续视觉核验 |
| 页面局部 QSS | Results、WeightConversionPopup 拥有自身样式 | 已验收特例先保留；新页面不得复制它们再形成另一份主题 |

QSS 通过 [studio_theme.qrc](../src/common/ui/studio_theme.qrc) 进入资源。图标位于 [resources/icons](../resources/icons)，由应用资源提供。新展示设施必须加载真实主题与图标资源。

## 3. 建议保留的视觉资产

### 字体与信息层级

[公共主题入口 studio_ui_font](../src/common/ui/ui_theme.cpp) 提供 Studio 与 Gallery 共用的字体选择，MainWindow 保持原有调用时序：中文优先 Microsoft YaHei UI / Microsoft YaHei，英文优先 Segoe UI Variable Text / Segoe UI，后备含 Noto Sans；基准字号为 8.5 pt。各角色 QSS 的 px 值不等于应用字体 pt，不能直接互换。

| 角色 / 场景 | 当前值或行为 | 入口 |
| --- | --- | --- |
| 全局页标题 / 分节标题 | 20 px / 16 px，粗体 | pageTitle / sectionTitle |
| 通用辅助文字 | meta 为 11 px；muted 控制次要文字颜色 | base.qss |
| Task 工作区分节标题 | 13 px；工作区标题 12 px | workspace.qss 的 taskWorkspace 作用域 |
| Training 表单 | 字段标签主要 12 px；监控指标 14 px | trainingSettingsPanel / embeddedTrainingMonitor |
| Results | 页标题 23 px、分节 17 px、正文与控件 14 px、说明 13 px、主指标 29 px、支持指标 15 px | ResultsWorkspace 内部作用域 QSS |
| Log | 继承应用字体与原生输入控件样式 | ActivityLog；没有独立的 Log 字体或配色主题 |

新页面选择已有文字角色；没有覆盖的角色先记录用途和最近的现有基准，不直接写一个新的字号。

### 配色与圆角

以下是现有实现的角色目录，**不是已经存在的 C++ token API**。

| 用途 | 已使用的值 | 保留原则 |
| --- | --- | --- |
| 应用底色 / 分析页底色 | #F6F8FA / #F4F7F8 | 保留不同页面背景层级 |
| 卡片表面 / Training 侧栏背景 | #FFFFFF / #EAF0F2 | 用卡片边界区分内容区域 |
| 主文字 / 深青色强调文字 | #172B32 / #173F46 | 复用主题角色 |
| 次要文字 | #667A83；Results 使用 #5B707C 等作用域变体 | 不机械合并已验收差异 |
| 主操作 / hover | #0EA67A / #0A8E69 | primary |
| 进度填充 / 轨道 | #008F78 / #E4ECEA | 全局 QProgressBar，连续填充，不使用原生蓝色分块 |
| 通用边框 / Training 卡片边框 | #DCE4E7 / #D7E1E5 | 对应现有卡片类型 |
| 选择态 | 通用 #DDF5EE；Results #E1F5F1 | 保持作用域 |
| 警告 / 错误 | #C9821E、#8A5A10 / #C0392B | inlineWarning、status、statusBadge |
| 圆角 | 输入 4；按钮与 Training 卡片 5；通用面板 7；Results 面板 9；进度条 2 | 已有变体，不规定全软件单一圆角 |

Training LossChart 的曲线颜色和 Results delegate 的表格辅助绘制属于图表/数据呈现，不应直接变成全局按钮或背景颜色。

### 间距、尺寸与布局

ThemeTokens 已定义 Space1…Space5 = 4、8、12、16、24。新组合优先使用这些常量。Training 卡片还使用 8/6 内边距，Results 使用 14 的节间距、18/12/18/16 的 Performance 内边距等验收值；先登记为布局模式，不批量取整或替换。

UiMetrics::for_widget 根据字体和边框计算 control_height、compact_control_height、icon_button_extent、page_margin、section_gap。不要把 UiMetricSet 的成员初始值当成所有机器上的最终尺寸。固定宽高仅用于已有的图标、进度细条等明确场景；输入和正文使用布局、size policy、字体度量、最小宽度及滚动容器适配。

Training 的主进度条为 5 高、无内嵌文字；Job 进度保留百分比。两者共享颜色，但没有相同高度的要求。

## 4. 可立即复用的控件和组件

### Qt 原生控件 + 主题属性

| 对象 | 现有入口 | 使用约束 |
| --- | --- | --- |
| 主按钮 / 次要强调 / 危险操作 | QPushButton + primary / accentSecondary / destructive | 不再创建同义按钮包装类 |
| 紧凑按钮 / 图标操作 | compact；IconProvider::configure + iconTool | 构建完成后按需调用 UiMetrics::apply_semantic_metrics |
| 面板命令 | QToolButton + panelCommand | 现有 hover / checked 状态 |
| 输入 | QLineEdit、QComboBox、QSpinBox、QDoubleSpinBox 等 | 继承全局主题；业务校验信息由页面提供 |
| 状态 / 警告 / 空状态 | statusBadge + runtimeState；inlineWarning；emptyHint | 属性变化按既有方式刷新 polish；状态含义由业务决定 |
| 通用卡片 / 指标卡 / 分隔线 | QFrame + sectionPanel / metricCard / sectionDivider | 先复用属性和布局，不创建纯换皮类 |
| 进度 | QProgressBar / QProgressDialog | 全局外观已存在；取消权限和任务生命周期不由 QSS 决定 |
| 表格 | QTableWidget、QHeaderView、既有主题 | 列含义、排序、选择、格式化留在所属页面 |

图标能明确表达的操作优先只显示图标，使用既有 folder、export、save、refresh、trash、settings、previous/next、zoom-in/out、fit 等资源。tooltip 与 accessibleName 必须保留；不使用 emoji 或字符画替代图标，不堆叠“? Help”式重复表达。存在歧义的业务提交、不同删除范围、必要的确认按钮保留能说明意图的文字；这不授权批量改变已验收页面的按钮。

### 已有组合实现

| 实现 | 当前归属 | 建议 |
| --- | --- | --- |
| [RangeSlider](../src/common/ui/range_slider.h) | common/ui | 直接复用双端范围交互；Gallery 展示键盘与边界值 |
| [ImagePreview / install_thumbnails](../src/common/ui/image_preview.h) | common/ui | 复用异步预览/缩略图能力；不是新的图片容器样式 |
| [confirm_transition](../src/common/ui/editing/confirm_transition.h) | common/ui/editing | 复用编辑过渡确认；保存策略仍归调用者 |
| [CollapsibleSplitter / task_page helpers](../src/modules/task/ui/pages/task_page_ui.h) | task/ui/pages | 已有折叠交互、helper_label、metric_card、set_runtime_state；先在任务模块内复用 |
| [ProjectModelBrowser](../src/modules/task/ui/models/project_model_browser.h) | task/ui/models | 真实 ModelList 组件，保留模型/权重选择接口及业务归属 |
| [JobQueuePanel](../src/modules/task/ui/job_queue_panel.h) | task/ui | 复用队列展示与操作回调；不移动到全局基础控件层 |
| [ResourceMonitorWidget](../src/modules/task/ui/monitoring/resource_monitor.h) | task/ui/monitoring | 现有资源监控组件；构造会查询资源并启动采样，Gallery 不能假定它是纯展示对象 |
| [SampleFilter](../src/modules/task/ui/samples/sample_filter.h) | task/ui/samples | 复用任务筛选语义；不包装成任意业务筛选器 |
| [result_metrics_view](../src/modules/task/ui/results/result_metrics_view.h) | task/ui/results | 复用指标格式和混淆矩阵填充；不复制统计算法 |
| [ActivityLog](../src/modules/diagnostics/activity_log.h) | diagnostics | 保留路径栏 + 只读内容 + 标准按钮的简洁布局；构造会创建日志文件，不宜直接当无副作用 Gallery 样例 |

## 5. 典型布局模式

- **Training 工作区**：横向 CollapsibleSplitter；左侧设置卡片内放滚动表单，中间监控与曲线，右侧 ModelList 卡片及资源监控。侧栏外边距 8，卡片内容常用 8/6。结构可作为模式，模型绑定和训练命令不提取到通用容器。
- **Results 分析页**：居中内容最大宽 1424，顶栏为标题、Model/Weight 和操作，下接 Performance，再接带筛选顶栏与底栏的结果表。保留较大文字、稀疏分隔和指标层级。当前局部 QSS 未提取之前，不给新页面伪造 resultsWorkspace objectName 来借用样式。
- **Log / 简单 Dialog**：原生 QDialog + QVBoxLayout + 可伸展正文 + QDialogButtonBox；Log 的路径和只读内容就是业务主体，不额外包多层卡片。
- **配置 Dialog**：参考 NewProject / SaveProjectAs 的表单与标准按钮区域，以及已验收 Export 的范围、内容选项、可用性提示。必要字段标签保留；浏览等明确动作可复用图标按钮。没有通用 Dialog 基类的必要。
- **增强配置 / 折叠区域**：保留已存在的分类、展开、选中及参数区分层；折叠交互是候选复用对象，参数内容仍归业务页面。

## 6. 发现的问题与候选公共能力

| 优先级 | 证据 / 问题 | 建议边界 |
| --- | --- | --- |
| P1 | Results 主体为构造函数中的 setStyleSheet，公共 results.qss 未承载它 | 后续先原样提取到资源，保持作用域与优先级；验证嵌套 Dialog 继承效果，再考虑供新页面使用的变体 |
| P1 | WeightConversionPopup 重复声明 primary 颜色和禁用态 | 记录为局部覆盖；后续逐项确认可移除的重复，保留居中等真实差异 |
| P1 | ProjectProgressDialog 与 ExportProgressDialog 重复不可关闭的忙碌 UI | 候选公共 Busy Dialog；只统一展示、模态及明确的取消策略，不把任意任务执行/异常处理塞进通用框架 |
| P1 | Training 设置卡片与 ModelList 卡片一致，但依赖不同 objectName；其他 sectionPanel/metricCard 又是不同变体 | 优先提取语义 QSS 变体或小型布局辅助函数，不优先建 Card 类层级 |
| P2 | 多处折叠按钮、箭头、内容显隐重复 | 只有跨页面一致的交互才提取 DisclosureSection；不改变默认展开状态或业务控件 |
| P2 | 颜色、字号、圆角散落在 QSS 与自绘代码；ThemeTokens 仅含间距 | 先建立本目录与使用规则，再按真实调用需求补充少量语义值；不引入主题引擎或大规模生成体系 |
| P2 | 输入校验、错误文字、空状态和 loading 组合没有统一示例 | 先规定原生组合模式及状态展示；确认多处重复后再决定是否封装 |
| P2 | QSS 专用 objectName 与当前创建点可能脱节 | Gallery/源码交叉核对；仅清理证明无用途的规则，不能凭文件名删除 |

ResultsCellDelegate、LossChart、模型转换选择器、任务统计算法不因视觉相似就合并。通用基础按钮、输入框、下拉框、表格不各自新增包装类。已有模块组件也不因被列入目录就搬到 common/ui。

## 7. Component Gallery

最小 Gallery 位于 [src/developer/component_gallery.cpp](../src/developer/component_gallery.cpp)，编入现有 Studio 目标。通过显式启动参数开启，不新增可执行文件或测试项目，不添加产品菜单，不保存启用状态。

在 PowerShell 中打开：

```powershell
& 'D:\cProj\MyDeepLearningQT\DeepLearningQt\Release\DeepLearningStudio.exe' --component-gallery
```

也可以为同一 exe 创建快捷方式，在“目标”的 exe 路径后追加 ` --component-gallery`。不带参数进入正常 Studio。Gallery 在 MainWindow 创建前分支，不创建 ProjectManager、ExecutionModule 或 ActivityLog。生产与 Gallery 使用相同字体、主题、图标与公共交互；不再保留仅在候选列生效的样式副本。

当前提供六个页签：

- **Selection states**：公共主题和尺寸示例，展示下拉、复选、单选及禁用/半选状态。
- **Input & range states**：真实输入框、整数/小数步进器、主按钮和 RangeSlider；展示 standard/compact、只读、禁用、焦点及重叠手柄。
- **Controls**：原生控件、文字角色、卡片、图标与各状态。
- **Feedback & tables**：状态徽章、警告、空状态、确定/不确定进度与原生表格。
- **Components**：真实 RangeSlider、CollapsibleSplitter、ProjectModelBrowser 和 JobQueuePanel；操作只更新内存示例。
- **Dialogs & scope**：原生表单、只读文本及可关闭进度 Dialog，并列出当前未覆盖组件。

### 生产覆盖与复用入口

[selection.qss](../src/common/ui/styles/selection.qss) 和 [input.qss](../src/common/ui/styles/input.qss) 在公共 controls 之后、业务 workspace 样式之前加载。原生 QComboBox、QCheckBox、QRadioButton、QLineEdit、QSpinBox/QDoubleSpinBox 和 primary 按钮自动使用这些规则；不需要 Gallery 属性。使用 compact=true 选择紧凑规格，表格内编辑器也采用紧凑内边距。嵌入下拉或步进器的 QLineEdit 不重复增加边框、高度和内边距。

[selection_controls.cpp](../src/common/ui/selection_controls.cpp) 由主题入口安装一次。普通下拉沿用 QComboBox 的数据模型、选择信号、弹出定位与键盘行为，Qt 默认 popup 使用 QListView 和只调整行高的 delegate；已有业务专用 view/delegate 保留。弹出列表使用 studioComboPopup 属性匹配共享 QSS。悬停可查看原文，已有业务 tooltip 优先；下拉或列表聚焦时 Alt+I 显示当前值或高亮项的全文，不注册系统热键，不占用 F1，不改写数据模型。输入框和步进器的编辑、步进及取值范围仍由 Qt 与业务代码负责。

SVG 状态标记放在 resources/icons/control-*.svg，通过 :/studio/controls/ 访问。QSS 图片依赖 Release 的 imageformats/qsvg.dll 和 Qt5Svg.dll；运行库部署包含这两个依赖。Gallery 保留 QImageReader 解码检查以提示标记缺失。

RangeSlider 默认采用青绿色局部 palette、半径 8 的手柄、14 的命中半径和 32 的逻辑高度；支持 Space 切换、左右键微调及重叠拖动。setHandleSize 可调整几何，active_handle_changed 可绑定当前手柄信息；现有 low/high 值及 range_changed 语义保持不变。

页面布局与业务数据流保持原有结构。Training 紧凑字段显式使用 compact，GPU 专用开关保留原指示器；Results 与增强配置保留页面字号和布局，并为新箭头预留右侧空间；模型转换窗口的禁用主按钮复用全局状态。业务专用绘制和其他局部样式不在本次重设计范围。

Gallery 表单示例设置了受字体度量与可用屏幕宽度约束的最小宽度（以 440 为起点）、ThemeTokens 间距和可换行表单。此尺寸只作用于示例，不批量设置业务 Dialog 的最小宽度。

### 已有验证依据

用户在当前 Release 环境完成 Gallery 局部抽查：选择标记与禁用标记可见；方向键/Enter、Esc 保持原值、列表滚轮、复选标签/Space、单选标签/上方向键和禁用复选不响应正常。Alt+I 可显示高亮的完整中英文文本，并在切换高亮后更新。

输入焦点、只读/禁用灰阶、禁用主按钮及青绿色滑块获得正面反馈；可编辑输入可改写，只读可选择不可改写；整数步进 50→51、方向键返回与 0/100 边界未越界。RangeSlider 的拖动、Space 切换、键盘调整和重叠双向分离正常。收窄列后控件可见；表单文字与控件无截断，下拉键盘选择及 Esc 关闭正常，但整体仍偏小。

上述证据来自推广前的当前环境 Gallery 抽查。生产接入后的业务页面、高 DPI、多缩放和辅助技术仍需后续验证，不得把构建成功或允许推广表述为全面验收通过。

ActivityLog、ResourceMonitorWidget、依赖业务 service 的 SampleFilter、Results 私有 delegate 和 Training LossChart 暂未纳入独立 Gallery 样例。原生 Log 示例不创建 ActivityLog 或日志文件。

展示内容按“基础样式、组合组件、布局模式”分组，每个样例标明真实类型、头文件/来源、必要动态属性、作用域、适用场景和数据依赖。

| 展示组 | 内容与状态 |
| --- | --- |
| 文字 / 表面 | 当前角色字号、表面、边框、不同卡片变体；同屏比较而非强制统一 |
| 基础控件 | 普通/主/危险/图标按钮，输入、下拉、复选、滑块；normal、hover、pressed、focus、checked、disabled、read-only；未有主题定义的状态如实暴露 |
| 反馈 | 确定/不确定进度，运行/暂停/错误等状态，空内容、校验提示、忙碌 Dialog；取消策略明确区分 |
| 表格 | 表头、数值对齐、选中、排序、空表、长文本和缺失指标；保留真实 delegate 的绘制 |
| 组合组件 | 实际 ProjectModelBrowser、JobQueuePanel、RangeSlider、CollapsibleSplitter 等，传入最小内存展示数据 |
| 布局 | Training 紧凑三栏、Results 分析页、标准表单 Dialog、Log 正文 Dialog；展示尺寸变化与滚动边界 |

Gallery 不启动训练/推理、不打开用户 Project、不绑定模型删除/导出等真实副作用回调。展示数据是内存样例，不是新测试项目。ActivityLog、ResourceMonitorWidget 等有副作用的构造先明确隔离方式；确需改接口时只加入窄的展示数据入口，不能为了 Gallery 搭建依赖注入框架。受业务耦合限制暂不能独立展示的样例要标注限制，不绘制假的替代品并称其为真实组件。

视觉验收覆盖应用中英文、长文本、键盘焦点与 tooltip、100%/150%/200% 缩放、窄窗口、滚动、展开/折叠和所有已支持状态。这是后续人工验收清单，不表示本轮已经验证。

## 8. 后续实施顺序与准入

1. **盘点验收（已完成）**：确认基准、设施目录、候选优先级及 Gallery 边界。
2. **最小 Gallery（已实现，当前环境局部抽测）**：展示已有基础主题和可直接实例化的组件，建立同环境视觉对照；记录不能独立展示的依赖。
3. **无视觉变化的收敛**：逐项处理局部 QSS、重复忙碌 Dialog 和卡片变体；每次检查主题级联、动态属性和布局尺寸，避免同时改页面结构。
4. **扩展与按需复用**：完善 Gallery 的组合状态；新页面从目录选择组件与模式。只有遇到已证实的重复需求才增加新组件。

新增 UI 开发前先查本文、对应 QSS 和最近的已验收页面，明确采用的角色/变体。复用优先级为 Qt 原生控件 + 已有主题属性 → 已有组合组件 → 有真实缺口的小型公共实现。新颜色、字体、尺寸、局部 QSS 或组件抽象必须说明现有方案为何不能满足，并获得项目负责人确认。历史验收特例保留，不以该规则为理由擅自整改。

## 9. 后续优化与验证清单

| 项目 | 当前依据 / 缺口 | 后续工作 |
| --- | --- | --- |
| 表单示例整体偏小 | 当前环境未截断、交互可用，但用户认为整体仍小 | 调整示例初始尺寸和留白；逐个评估实际业务 Dialog，不统一强加宽高 |
| 高 DPI、多缩放和多屏 | 尚未验证 | 检查 100%/150%/200%、跨屏移动、图标清晰度、焦点边框和弹出边缘定位 |
| 业务页面覆盖 | 公共主题已推广，业务页面未全面抽查 | 逐页检查 Training、Results、推理、标注、导入及配置弹窗；重点关注紧凑字段、长名称、嵌入表格编辑器和局部 QSS |
| 下拉交互回归 | Gallery 已抽测，公共行为接入后需业务确认 | 验证 Alt+I、tooltip、滚动、Esc 保值和定制 view/delegate；保留业务专用说明 |
| RangeSlider 可访问性 | 键盘与重叠拖动已抽测；未建立双手柄专用辅助技术接口 | 验证读屏、手柄值宣告、焦点与禁用外观；按实际需求补充接口 |
| 输入与按钮状态 | 当前环境抽测通过 | 补查小数步进、无按钮步进器、禁用箭头、长文本及各页面局部覆盖 |

以上作为持续优化项，不阻塞本次生产覆盖，也不意味着相关场景已经验证。


### 目标输入尺寸

目标宽高允许非对齐整数，控件按 1 px 步进；发起训练时任一目标边长小于 32 px，提示「请输入足够大的目标尺寸」。分块训练检查实际作为网络目标的 Patch 宽高。用户设置原样交给 Core；计算最小尺寸和向上对齐由 Core 处理，不放入常驻说明、Tooltip 或错误提示，也不以尺寸调整日志公开内部规则。原始图像导入及加载不受目标尺寸输入下限影响。


学习率输入上限为 1，沿用现有输入控件及布局，不增加边界说明或提示。用户输入与内部执行值允许合理差异，不因存在差异就新增用户反馈。
