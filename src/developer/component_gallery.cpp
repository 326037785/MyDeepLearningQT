#include "developer/component_gallery.h"
#include "developer/selection_preview.h"

#include "common/ui/icon_provider.h"
#include "common/ui/range_slider.h"
#include "common/ui/ui_metrics.h"
#include "modules/task/ui/job_queue_panel.h"
#include "modules/task/ui/models/project_model_browser.h"
#include "modules/task/ui/pages/task_page_ui.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QFile>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QSplitterHandle>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace studio {
namespace {

QLabel* note(const QString& text, QWidget* parent) {
    QLabel* label = new QLabel(text, parent);
    label->setProperty("meta", true);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

QVBoxLayout* page(QTabWidget* tabs, const QString& title) {
    QScrollArea* scroll = new QScrollArea(tabs);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    QWidget* body = new QWidget(scroll);
    QVBoxLayout* layout = new QVBoxLayout(body);
    const UiMetricSet metrics = UiMetrics::for_widget(body);
    layout->setContentsMargins(metrics.page_margin, metrics.page_margin, metrics.page_margin, metrics.page_margin);
    layout->setSpacing(metrics.section_gap);
    scroll->setWidget(body);
    tabs->addTab(scroll, title);
    return layout;
}

QVBoxLayout* section(QVBoxLayout* page_layout, const QString& title, const QString& source) {
    QFrame* panel = new QFrame(page_layout->parentWidget());
    panel->setProperty("sectionPanel", true);
    QVBoxLayout* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(ThemeTokens::Space3, ThemeTokens::Space3, ThemeTokens::Space3, ThemeTokens::Space3);
    layout->setSpacing(ThemeTokens::Space2);
    QLabel* heading = new QLabel(title, panel);
    heading->setProperty("sectionTitle", true);
    layout->addWidget(heading);
    layout->addWidget(note(source, panel));
    page_layout->addWidget(panel);
    return layout;
}

void add_controls(QTabWidget* tabs) {
    QVBoxLayout* layout = page(tabs, QStringLiteral("Controls"));
    QVBoxLayout* typography = section(layout, "Typography & cards",
        "src/common/ui/styles/base.qss + workspace.qss | Existing global roles, not Results-specific typography.");
    for (const char* role : {"pageTitle", "sectionTitle", "heading", "meta", "muted"}) {
        QLabel* label = new QLabel(QString::fromLatin1(role) + QStringLiteral(" — Component Gallery / 中文文字"), typography->parentWidget());
        label->setProperty(role, true);
        typography->addWidget(label);
    }
    QLabel* metric_value = nullptr;
    typography->addWidget(task_page::metric_card("metricCard + metricValue", metric_value, typography->parentWidget()));
    metric_value->setText("0.925");

    QVBoxLayout* buttons = section(layout, "Buttons & icons",
        "QPushButton + primary / accentSecondary / destructive / compact; QToolButton + panelCommand / iconTool. "
        "Source: controls.qss, common/ui/icon_provider.h. Hover, press and Tab to inspect actual Qt states.");
    QHBoxLayout* row = new QHBoxLayout;
    for (const char* role : {"default", "primary", "accentSecondary", "destructive", "compact"}) {
        QPushButton* button = new QPushButton(QString::fromLatin1(role), buttons->parentWidget());
        if (QString::fromLatin1(role) != "default") {
            button->setProperty(role, true);
        }
        row->addWidget(button);
    }
    QPushButton* disabled = new QPushButton("Disabled primary", buttons->parentWidget());
    disabled->setProperty("primary", true);
    disabled->setEnabled(false);
    row->addWidget(disabled);
    row->addStretch();
    buttons->addLayout(row);
    QHBoxLayout* icons = new QHBoxLayout;
    for (const char* name : {"folder", "save", "export", "refresh", "trash", "settings", "previous", "next", "fit"}) {
        QToolButton* button = new QToolButton(buttons->parentWidget());
        IconProvider::configure(button, QString::fromLatin1(name), QString::fromLatin1(name));
        icons->addWidget(button);
    }
    QToolButton* checked = new QToolButton(buttons->parentWidget());
    IconProvider::configure(checked, "eye", "Toggle visibility — checked state");
    checked->setCheckable(true);
    checked->setChecked(true);
    icons->addWidget(checked);
    QToolButton* disabled_icon = new QToolButton(buttons->parentWidget());
    IconProvider::configure(disabled_icon, "lock", "Disabled iconTool");
    disabled_icon->setEnabled(false);
    icons->addWidget(disabled_icon);
    QToolButton* command = new QToolButton(buttons->parentWidget());
    command->setText("panelCommand");
    command->setProperty("panelCommand", true);
    command->setCheckable(true);
    icons->addWidget(command);
    icons->addStretch();
    buttons->addLayout(icons);

    QVBoxLayout* inputs = section(layout, "Inputs",
        "Qt native controls | controls.qss | Editable, read-only, disabled, checked and keyboard focus. No local QSS.");
    QFormLayout* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    QLineEdit* edit = new QLineEdit(inputs->parentWidget());
    edit->setPlaceholderText("Type here / 输入内容");
    form->addRow("Editable", edit);
    QLineEdit* readonly = new QLineEdit("Read-only value", inputs->parentWidget());
    readonly->setReadOnly(true);
    form->addRow("Read-only", readonly);
    QLineEdit* unavailable = new QLineEdit("Disabled value", inputs->parentWidget());
    unavailable->setEnabled(false);
    form->addRow("Disabled", unavailable);
    QComboBox* combo = new QComboBox(inputs->parentWidget());
    combo->addItems({"Normal option", "Long option — inspect resizing, clipping and keyboard navigation", "中文选项"});
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(14);
    form->addRow("Choice", combo);
    QSpinBox* count = new QSpinBox(inputs->parentWidget());
    count->setRange(0, 1000);
    count->setValue(24);
    form->addRow("Integer", count);
    QDoubleSpinBox* number = new QDoubleSpinBox(inputs->parentWidget());
    number->setRange(0, 1);
    number->setDecimals(4);
    number->setValue(0.925);
    form->addRow("Decimal", number);
    inputs->addLayout(form);
    QHBoxLayout* choices = new QHBoxLayout;
    QCheckBox* on = new QCheckBox("Checked", inputs->parentWidget());
    on->setChecked(true);
    choices->addWidget(on);
    QCheckBox* mixed = new QCheckBox("Partially checked", inputs->parentWidget());
    mixed->setTristate(true);
    mixed->setCheckState(Qt::PartiallyChecked);
    choices->addWidget(mixed);
    QCheckBox* off = new QCheckBox("Disabled", inputs->parentWidget());
    off->setEnabled(false);
    choices->addWidget(off);
    QRadioButton* first = new QRadioButton("Option A", inputs->parentWidget());
    QRadioButton* second = new QRadioButton("Option B", inputs->parentWidget());
    first->setChecked(true);
    choices->addWidget(first);
    choices->addWidget(second);
    choices->addStretch();
    inputs->addLayout(choices);
    layout->addStretch();
}

void add_feedback(QTabWidget* tabs) {
    QVBoxLayout* layout = page(tabs, "Feedback & tables");
    QVBoxLayout* status = section(layout, "Status & hints",
        "controls.qss: statusBadge + runtimeState, inlineWarning | base.qss: emptyHint. task_page::set_runtime_state refreshes dynamic styling.");
    QHBoxLayout* badges = new QHBoxLayout;
    for (const char* state : {"idle", "running", "pausing", "paused", "completed", "error", "stopped"}) {
        QLabel* badge = new QLabel(status->parentWidget());
        badge->setProperty("statusBadge", true);
        task_page::set_runtime_state(badge, QString::fromLatin1(state));
        badges->addWidget(badge);
    }
    badges->addStretch();
    status->addLayout(badges);
    QLabel* warning = new QLabel("Sample warning — choose an available option before continuing.", status->parentWidget());
    warning->setProperty("inlineWarning", true);
    warning->setWordWrap(true);
    status->addWidget(warning);
    QLabel* empty = new QLabel("No results in this sample scope.", status->parentWidget());
    empty->setProperty("emptyHint", true);
    status->addWidget(empty);

    QVBoxLayout* progress = section(layout, "Progress",
        "QProgressBar | controls.qss | Determinate and indeterminate share the production theme. Drag the slider to change the value.");
    QProgressBar* determinate = new QProgressBar(progress->parentWidget());
    determinate->setRange(0, 100);
    determinate->setValue(42);
    determinate->setAlignment(Qt::AlignCenter);
    progress->addWidget(determinate);
    QSlider* value = new QSlider(Qt::Horizontal, progress->parentWidget());
    value->setAccessibleName("Progress value");
    value->setRange(0, 100);
    value->setValue(42);
    QObject::connect(value, &QSlider::valueChanged, determinate, &QProgressBar::setValue);
    progress->addWidget(value);
    QProgressBar* busy = new QProgressBar(progress->parentWidget());
    busy->setRange(0, 0);
    progress->addWidget(busy);

    QVBoxLayout* tables = section(layout, "Native table",
        "QTableWidget / QHeaderView | controls.qss | This is the shared table style, not the Results-specific delegate or stylesheet.");
    QTableWidget* table = new QTableWidget(3, 3, tables->parentWidget());
    table->setHorizontalHeaderLabels({"Sample", "Metric", "State"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    const QStringList names = {"sample_001.png", "中文样本_002.png", "long_sample_name_for_resizing_and_tooltip_review.png"};
    for (int row = 0; row < names.size(); ++row) {
        QTableWidgetItem* name = new QTableWidgetItem(names[row]);
        name->setToolTip(names[row]);
        table->setItem(row, 0, name);
        QTableWidgetItem* metric = new QTableWidgetItem;
        if (row < 2) {
            metric->setData(Qt::DisplayRole, row == 0 ? 0.925 : 0.701);
        } else {
            metric->setText(QString::fromUtf8("—"));
        }
        metric->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        table->setItem(row, 1, metric);
        table->setItem(row, 2, new QTableWidgetItem(row < 2 ? "Evaluated" : "Unavailable"));
    }
    table->setSortingEnabled(true);
    table->selectRow(0);
    table->setMinimumHeight(UiMetrics::for_widget(table).control_height * 6);
    tables->addWidget(table);
    layout->addStretch();
}

void add_input_comparison(QTabWidget* tabs) {
    QVBoxLayout* layout = page(tabs, "Input & range states");
    layout->addWidget(note("Shared production controls. Inspect Tab focus, text selection, read-only and disabled states; "
        "use native spin arrows and keyboard at both limits. RangeSlider: Space switches Low/High, Left/Right adjusts. "
        "Resize the columns and compare at different display scales.", layout->parentWidget()));
    QFile file(":/studio/styles/input.qss");
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        layout->addWidget(note("Cannot load shared input stylesheet: " + file.errorString(), layout->parentWidget()));
        return;
    }
    QSplitter* split = new QSplitter(Qt::Horizontal, layout->parentWidget());
    split->setChildrenCollapsible(false);
    layout->addWidget(split);
    for (bool sizing_example : {false, true}) {
        QFrame* panel = new QFrame(split);
        panel->setProperty("sectionPanel", true);
        QVBoxLayout* column = new QVBoxLayout(panel);
        column->setContentsMargins(ThemeTokens::Space3, ThemeTokens::Space3, ThemeTokens::Space3, ThemeTokens::Space3);
        column->setSpacing(ThemeTokens::Space3);
        QLabel* title = new QLabel(sizing_example ? "Sizing examples / 尺寸示例" : "Shared theme / 公共主题", panel);
        title->setProperty("sectionTitle", true);
        column->addWidget(title);
        column->addWidget(note(sizing_example
            ? "src/common/ui/styles/input.qss | Native Qt inputs and buttons"
            : "Production theme and shared RangeSlider", panel));
        const auto size_control = [sizing_example](QWidget* control, bool compact = false) {
            if (sizing_example) {
                const UiMetricSet metrics = UiMetrics::for_widget(control);
                control->setMinimumHeight(compact ? qMax(24, metrics.compact_control_height) : qMax(32, metrics.control_height + 4));
                if (compact) {
                    control->setProperty("compact", true);
                }
            }
        };
        QFormLayout* form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setSpacing(ThemeTokens::Space2);
        column->addLayout(form);
        const QStringList states = {"Editable", "Read-only", "Disabled", "Compact"};
        for (int index = 0; index < states.size(); ++index) {
            QLineEdit* edit = new QLineEdit("Surface inspection / 长文本输入示例", panel);
            edit->setReadOnly(index == 1);
            edit->setEnabled(index != 2);
            edit->setAccessibleName(states[index] + " text");
            size_control(edit, index == 3);
            form->addRow(states[index], edit);
        }
        for (int index = 0; index < states.size(); ++index) {
            QSpinBox* spin = new QSpinBox(panel);
            spin->setRange(0, 100);
            spin->setValue(50);
            spin->setReadOnly(index == 1);
            spin->setEnabled(index != 2);
            spin->setAccessibleName(states[index] + " integer");
            size_control(spin, index == 3);
            form->addRow(states[index] + " integer", spin);
        }
        QDoubleSpinBox* decimal = new QDoubleSpinBox(panel);
        decimal->setRange(0.0, 1.0);
        decimal->setDecimals(3);
        decimal->setSingleStep(0.025);
        decimal->setValue(0.5);
        decimal->setAccessibleName("Decimal value");
        size_control(decimal);
        form->addRow("Decimal", decimal);
        for (bool enabled : {true, false}) {
            QPushButton* primary = new QPushButton(enabled ? "Primary action" : "Disabled primary", panel);
            primary->setProperty("primary", true);
            primary->setEnabled(enabled);
            size_control(primary);
            column->addWidget(primary);
        }
        column->addWidget(note("src/common/ui/range_slider.h | Actual shared RangeSlider", panel));
        RangeSlider* range = new RangeSlider(panel);
        range->setAccessibleName(sizing_example ? "Sizing example range" : "Shared theme range");
        range->setRangeValues(0.2, 0.8);
        QLabel* value = new QLabel(panel);
        const auto show_range = [range, value] {
            value->setText(QString("Low: %1   High: %2   Active: %3")
                .arg(range->low(), 0, 'f', 3).arg(range->high(), 0, 'f', 3)
                .arg(range->lowActive() ? "Low" : "High"));
        };
        range->range_changed = show_range;
        range->active_handle_changed = show_range;
        show_range();
        column->addWidget(range);
        column->addWidget(value);
        QPushButton* overlap = new QPushButton("Set overlapping handles", panel);
        QObject::connect(overlap, &QPushButton::clicked, range, [range, show_range] {
            range->setRangeValues(0.5, 0.5);
            show_range();
        });
        column->addWidget(overlap);
        column->addStretch();
        split->addWidget(panel);
    }
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);
    layout->addStretch();
}

void add_components(QTabWidget* tabs) {
    QVBoxLayout* layout = page(tabs, "Components");
    QVBoxLayout* range_section = section(layout, "RangeSlider",
        "src/common/ui/range_slider.h | Drag either handle. Tab to focus; Space switches handle; Left/Right adjusts its value.");
    RangeSlider* range = new RangeSlider(range_section->parentWidget());
    range->setAccessibleName("Sample range");
    range->setRangeValues(0.2, 0.8);
    QLabel* range_value = new QLabel(range_section->parentWidget());
    range->range_changed = [range, range_value] {
        range_value->setText(QString("low = %1, high = %2").arg(range->low(), 0, 'f', 3).arg(range->high(), 0, 'f', 3));
    };
    range->range_changed();
    range_section->addWidget(range);
    range_section->addWidget(range_value);

    QVBoxLayout* splitter_section = section(layout, "CollapsibleSplitter",
        "src/modules/task/ui/pages/task_page_ui.h | Actual splitter with sectionPanel children. Drag the handle or click it to fold/restore the left panel.");
    CollapsibleSplitter* split = new CollapsibleSplitter(Qt::Horizontal, splitter_section->parentWidget());
    for (const QString& title : {QStringLiteral("Left panel"), QStringLiteral("Main content")}) {
        QFrame* panel = new QFrame(split);
        panel->setProperty("sectionPanel", true);
        QVBoxLayout* panel_layout = new QVBoxLayout(panel);
        panel_layout->addWidget(new QLabel(title, panel));
        panel_layout->addWidget(task_page::helper_label("Resize this window to inspect layout behavior.", panel));
        split->addWidget(panel);
    }
    split->handle(1)->setProperty("collapsePanelIndex", 0);
    split->handle(1)->setProperty("restoreWidth", UiMetrics::for_widget(split).control_height * 8);
    splitter_section->addWidget(split);

    QVBoxLayout* models_section = section(layout, "ProjectModelBrowser",
        "src/modules/task/ui/models/project_model_browser.h | Real component with in-memory models. Selection and detail toggle work; asset management is disabled.");
    QCheckBox* empty_models = new QCheckBox("Show empty ModelList", models_section->parentWidget());
    models_section->addWidget(empty_models);
    ProjectModelBrowser* models = new ProjectModelBrowser(models_section->parentWidget());
    models->set_model_check_selection(true);
    models->set_management_actions_enabled(false);
    models->set_detail_visible(false);
    jocelin::model::ModelEntry model;
    model.id = "gallery-model";
    model.name = "Surface inspection / 表面检测";
    model.number = 1;
    model.image_width = 512;
    model.image_height = 512;
    model.completed_epochs = 80;
    model.best_epoch = 72;
    model.metric_name = "mIoU";
    model.metric = 0.925;
    model.classes = {{"background", "Background"}, {"defect", "Defect"}};
    jocelin::model::ModelWeight weight;
    weight.id = "libtorch_fp32";
    model.weights.push_back(weight);
    const std::vector<jocelin::model::ModelEntry> examples{model};
    models->set_models(examples);
    models->setMinimumHeight(UiMetrics::for_widget(models).control_height * 9);
    models_section->addWidget(models);
    QObject::connect(empty_models, &QCheckBox::toggled, models, [models, examples](bool empty) {
        models->set_models(empty ? std::vector<jocelin::model::ModelEntry>{} : examples);
    });

    QVBoxLayout* jobs_section = section(layout, "JobQueuePanel",
        "src/modules/task/ui/job_queue_panel.h | Real queue projection. Expand its header to see rows. Actions report intent below; no job is started.");
    QComboBox* scenario = new QComboBox(jobs_section->parentWidget());
    scenario->addItems({"Running + pending", "Paused + pending", "Stopping + pending", "Empty"});
    jobs_section->addWidget(scenario);
    JobQueuePanel* jobs = new JobQueuePanel(jobs_section->parentWidget());
    jobs_section->addWidget(jobs);
    QLabel* action = note("No sample action requested.", jobs_section->parentWidget());
    jobs_section->addWidget(action);
    jobs->action = [action](quint64 id, QueueAction command) {
        QString name;
        switch (command) {
        case QueueAction::MoveUp: name = "Move up"; break;
        case QueueAction::Cancel: name = "Cancel"; break;
        case QueueAction::Pause: name = "Pause"; break;
        case QueueAction::Resume: name = "Resume"; break;
        case QueueAction::Stop: name = "Stop"; break;
        }
        action->setText(QString("Sample action: %1, row %2 (display only)").arg(name).arg(id));
    };
    const auto show_jobs = [jobs](int index) {
        if (index == 3) {
            jobs->display({});
            return;
        }
        const QueueState state = index == 0 ? QueueState::Running : index == 1 ? QueueState::Paused : QueueState::Stopping;
        jobs->display({{1, "Surface inspection", true, state, 42, true},
            {2, "Batch inference", false, QueueState::Pending, 0, true},
            {3, "Review samples", false, QueueState::Pending, 0, true}});
    };
    QObject::connect(scenario, qOverload<int>(&QComboBox::currentIndexChanged), jobs, show_jobs);
    show_jobs(0);
    layout->addStretch();
}

void add_dialogs(QTabWidget* tabs) {
    QVBoxLayout* layout = page(tabs, "Dialogs & scope");
    QVBoxLayout* dialogs = section(layout, "Native dialog patterns",
        "QDialog + QFormLayout / QPlainTextEdit + QDialogButtonBox. Uses the current application theme; no ActivityLog instance or log file is created.");
    QPushButton* form_button = new QPushButton("Open form dialog", dialogs->parentWidget());
    dialogs->addWidget(form_button);
    QObject::connect(form_button, &QPushButton::clicked, tabs, [tabs] {
        QDialog dialog(tabs);
        dialog.setWindowTitle("Gallery — form dialog");
        const int desired_width = qMax(440, dialog.fontMetrics().horizontalAdvance("Sample configuration / 表单设置") + ThemeTokens::Space5 * 4);
        const QScreen* screen = tabs->screen();
        dialog.setMinimumWidth(screen ? qMin(desired_width, screen->availableGeometry().width() * 9 / 10) : desired_width);
        QVBoxLayout* root = new QVBoxLayout(&dialog);
        root->setContentsMargins(ThemeTokens::Space4, ThemeTokens::Space4, ThemeTokens::Space4, ThemeTokens::Space4);
        root->setSpacing(ThemeTokens::Space3);
        QFormLayout* form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setSpacing(ThemeTokens::Space3);
        QLineEdit* name = new QLineEdit("Sample configuration", &dialog);
        form->addRow("Name", name);
        QComboBox* choice = new QComboBox(&dialog);
        choice->addItems({"Option A", "Option B"});
        form->addRow("Choice", choice);
        root->addLayout(form);
        root->addWidget(note("In-memory sample only; accepting this dialog saves nothing.", &dialog));
        QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        root->addWidget(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.exec();
    });
    QPushButton* log_button = new QPushButton("Open read-only text dialog", dialogs->parentWidget());
    dialogs->addWidget(log_button);
    QObject::connect(log_button, &QPushButton::clicked, tabs, [tabs] {
        QDialog dialog(tabs);
        dialog.setWindowTitle("Gallery — native log layout");
        QVBoxLayout* root = new QVBoxLayout(&dialog);
        QLineEdit* source = new QLineEdit("In-memory sample (no log file)", &dialog);
        source->setReadOnly(true);
        root->addWidget(source);
        QPlainTextEdit* content = new QPlainTextEdit(&dialog);
        content->setReadOnly(true);
        content->setPlainText("[INFO] Component Gallery sample\n[INFO] Native read-only text / 中文日志示例\n[WARNING] Example diagnostic; no process is running.");
        root->addWidget(content, 1);
        QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        root->addWidget(buttons);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.exec();
    });
    QPushButton* progress_button = new QPushButton("Open busy dialog", dialogs->parentWidget());
    dialogs->addWidget(progress_button);
    QObject::connect(progress_button, &QPushButton::clicked, tabs, [tabs] {
        QProgressDialog dialog("Indeterminate progress sample; no background task is running.", "Close", 0, 0, tabs);
        dialog.setWindowTitle("Gallery — QProgressDialog");
        dialog.setWindowModality(Qt::WindowModal);
        dialog.setMinimumDuration(0);
        dialog.exec();
    });
    QVBoxLayout* scope = section(layout, "Included scope & current limits",
        "docs/ui-design-system.md | Developer mode: --component-gallery (not persisted).");
    scope->addWidget(note(
        "This gallery uses the production font, QSS, icons and actual public components. "
        "RangeSlider uses the shared teal palette and larger handles. CollapsibleSplitter retains its existing painting.\n\n"
        "Results page-local styling and delegate, Training LossChart, ActivityLog file writing, resource sampling and service-bound SampleFilter "
        "are not instantiated in this minimal gallery. The native dialog samples are layout patterns, not replacements for those business components.\n\n"
        "Hover, click, press Tab, resize and scroll to inspect native states. This gallery does not change application settings or load a project.", scope->parentWidget()));
    layout->addStretch();
}

} // namespace

ComponentGallery::ComponentGallery(QWidget* parent) : QWidget(parent) {
    setObjectName("componentGallery");
    setWindowTitle("Component Gallery — Developer");
    QVBoxLayout* root = new QVBoxLayout(this);
    const UiMetricSet metrics = UiMetrics::for_widget(this);
    root->setContentsMargins(metrics.page_margin, metrics.page_margin, metrics.page_margin, metrics.page_margin);
    root->setSpacing(metrics.section_gap);
    QLabel* title = new QLabel("Component Gallery", this);
    title->setProperty("pageTitle", true);
    root->addWidget(title);
    root->addWidget(note("Production components + shared theme states · In-memory samples · Sources are repository-relative", this));
    QTabWidget* tabs = new QTabWidget(this);
    root->addWidget(tabs, 1);
    add_selection_preview_tab(tabs);
    add_input_comparison(tabs);
    add_controls(tabs);
    add_feedback(tabs);
    add_components(tabs);
    add_dialogs(tabs);
    UiMetrics::apply_semantic_metrics(this);
    if (QScreen* screen = QGuiApplication::primaryScreen()) {
        const QSize available = screen->availableGeometry().size();
        resize(available.width() * 4 / 5, available.height() * 4 / 5);
    }
}

} // namespace studio
