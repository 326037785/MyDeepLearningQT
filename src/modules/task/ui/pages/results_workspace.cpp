#include "modules/task/ui/pages/results_workspace.h"

#include "common/ui/ui_metrics.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/ui/pages/task_page_ui.h"
#include "modules/task/ui/results/result_metrics_view.h"
#include "modules/task/integration/exchange/results_export.h"

#include <metric/od/od_metric.h>

#include <QAbstractItemView>
#include <QComboBox>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialogButtonBox>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QMessageBox>
#include <QProgressDialog>
#include <QtConcurrent/QtConcurrentRun>
#include <QDesktopServices>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QFontMetrics>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QPainter>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QShortcut>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace studio {

using task_page::weight_type_label;

namespace {

QString classification_class_name(
    int label, const jocelin::model::ModelEntry* model)
{
    if (label < 0) {
        return QObject::tr("Unknown");
    }
    if (model && static_cast<size_t>(label) < model->classes.size()) {
        return QString::fromStdString(model->classes[static_cast<size_t>(label)].name);
    }
    return QObject::tr("Class %1").arg(label);
}

QString result_image_path(const ResultReference& reference) {
    return std::visit([](const auto& value) {
        return QString::fromStdString(value.image_path);
    }, reference.result);
}

class ExportProgressDialog final : public QProgressDialog {
public:
    using QProgressDialog::QProgressDialog;
    void reject() override {}
protected:
    void closeEvent(QCloseEvent* event) override { event->ignore(); }
};

class ResultsCellDelegate final : public QStyledItemDelegate {
public:
    explicit ResultsCellDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        QStyledItemDelegate::paint(painter, option, index);
        painter->save();
        painter->setPen(QColor("#EDF1F3"));
        painter->drawLine(option.rect.bottomLeft(), option.rect.bottomRight());
        if (index.column() == 0 && (option.state & QStyle::State_Selected)) {
            painter->fillRect(QRect(option.rect.left(), option.rect.top(), 3, option.rect.height()),
                              QColor("#0A8E69"));
        }
        const QVariant fraction = index.data(Qt::UserRole + 1);
        if (fraction.isValid()) {
            const int text_width = option.fontMetrics.horizontalAdvance(index.data(Qt::DisplayRole).toString());
            const int bar_width = std::min(46, option.rect.width() - text_width - 42);
            if (bar_width >= 28) {
                const QRectF track(option.rect.left() + 12, option.rect.center().y() - 2.5, bar_width, 5);
                painter->setRenderHint(QPainter::Antialiasing);
                painter->setPen(Qt::NoPen);
                painter->setBrush(QColor("#DAE6E7"));
                painter->drawRoundedRect(track, 2.5, 2.5);
                const double value = std::clamp(fraction.toDouble(), 0.0, 1.0);
                if (value > 0.0) {
                    painter->setBrush(QColor("#49AC9C"));
                    painter->drawRoundedRect(QRectF(track.left(), track.top(),
                                                    track.width() * value, track.height()), 2.5, 2.5);
                }
            }
        }
        painter->restore();
    }
};

} // namespace

ResultsWorkspace::ResultsWorkspace(QWidget* parent) : QWidget(parent) {
    setObjectName("resultsWorkspace");
    setStyleSheet(QStringLiteral(R"(
        QWidget#resultsWorkspace { background: #F4F7F8; }
        QWidget#resultsWorkspace QLabel { font-size: 14px; color: #263B47; }
        QWidget#resultsWorkspace QLabel[resultsTitle=true] { font-size: 23px; font-weight: 700; }
        QWidget#resultsWorkspace QLabel[resultsSectionTitle=true] { font-size: 17px; font-weight: 600; }
        QWidget#resultsWorkspace QLabel[resultsCaption=true] { font-size: 13px; color: #5B707C; }
        QWidget#resultsWorkspace QLabel[resultsMetricValue=true] { font-size: 29px; font-weight: 700; color: #173F46; }
        QWidget#resultsWorkspace QLabel[resultsMetricValue=true][resultsPrimary=true] { color: #087A5C; }
        QWidget#resultsWorkspace QLabel[resultsSupportValue=true] { font-size: 15px; font-weight: 600; color: #263B47; }
        QWidget#resultsWorkspace QFrame[resultsPanel=true] { background: white; border: 1px solid #DCE4E7; border-radius: 9px; }
        QWidget#resultsWorkspace QFrame[resultsMetricBlock=true] { border: 0; border-right: 1px solid #E6EBED; }
        QWidget#resultsWorkspace QComboBox, QWidget#resultsWorkspace QDoubleSpinBox,
        QWidget#resultsWorkspace QPushButton, QWidget#resultsWorkspace QToolButton {
            font-size: 14px; padding: 5px 10px; border-radius: 5px;
        }
        QWidget#resultsWorkspace QComboBox { padding-right: 32px; }
        QWidget#resultsWorkspace QDoubleSpinBox { padding-right: 34px; }
        QWidget#resultsWorkspace QToolButton { background: white; border: 1px solid #C8D6DA; }
        QWidget#resultsWorkspace QToolButton:hover { border-color: #70BFAE; }
        QWidget#resultsWorkspace QPushButton#resultsMetricToggle:checked {
            background: #E0F6F1; color: #087A5C; border-color: #92D3C5;
        }
        QWidget#resultsWorkspace QTableWidget#taskResultsTable {
            border: 0; border-radius: 0; background: white; font-size: 14px;
        }
        QWidget#resultsWorkspace QTableWidget#taskResultsTable::item { padding: 0 12px; }
        QWidget#resultsWorkspace QTableWidget#taskResultsTable::item:selected { background: #E1F5F1; color: #123C35; }
        QWidget#resultsWorkspace QTableWidget#taskResultsTable QHeaderView::section {
            background: #F2F6F7; color: #49616E; font-size: 13px;
            font-weight: 600; padding: 6px 12px; border: 0; border-bottom: 1px solid #DCE4E7;
        }
        QWidget#resultsWorkspace QFrame#resultsFooter { border: 0; border-top: 1px solid #DEE7EA; }
    )"));

    QHBoxLayout* centered = new QHBoxLayout(this);
    centered->setContentsMargins(12, 0, 12, 16);
    centered->setSpacing(0);
    QWidget* body = new QWidget(this);
    body->setMaximumWidth(1424);
    centered->addStretch(1);
    centered->addWidget(body, 1000);
    centered->addStretch(1);
    QVBoxLayout* root = new QVBoxLayout(body);
    root->setContentsMargins(0, 12, 0, 0);
    root->setSpacing(14);

    QHBoxLayout* top = new QHBoxLayout;
    top->setSpacing(10);
    QLabel* title = new QLabel(tr("Results"), body);
    title->setProperty("resultsTitle", true);
    top->addWidget(title);
    top->addSpacing(8);
    top->addWidget(new QLabel(tr("Model"), body));
    model_combo_ = new QComboBox(body);
    model_combo_->setObjectName("resultsModelSelector");
    model_combo_->setMinimumContentsLength(14);
    model_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    model_combo_->setMinimumWidth(150);
    model_combo_->setMaximumWidth(300);
    top->addWidget(model_combo_, 1);
    top->addWidget(new QLabel(tr("Weight"), body));
    weight_combo_ = new QComboBox(body);
    weight_combo_->setObjectName("resultsWeightBranch");
    weight_combo_->setMinimumContentsLength(22);
    weight_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    weight_combo_->setMinimumWidth(220);
    weight_combo_->setMaximumWidth(330);
    top->addWidget(weight_combo_, 1);
    top->addStretch();
    open_folder_ = new QPushButton(tr("Open folder"), body);
    open_folder_->setObjectName("openTaskResultsFolderButton");
    open_folder_->setToolTip(tr("Open the persisted result directory"));
    top->addWidget(open_folder_);
    export_button_ = new QPushButton(tr("Export"), body);
    export_button_->setObjectName("exportTaskResultsButton");
    export_button_->setProperty("primary", true);
    export_button_->setToolTip(tr("Export the selected persisted result"));
    top->addWidget(export_button_);
    root->addLayout(top);

    content_ = new QWidget(body);
    content_->setObjectName("taskResultsContent");
    QVBoxLayout* content_layout = new QVBoxLayout(content_);
    content_layout->setContentsMargins(0, 0, 0, 0);
    content_layout->setSpacing(14);

    performance_panel_ = new QFrame(content_);
    performance_panel_->setObjectName("taskResultsPerformance");
    performance_panel_->setProperty("resultsPanel", true);
    QVBoxLayout* performance_layout = new QVBoxLayout(performance_panel_);
    performance_layout->setContentsMargins(18, 12, 18, 16);
    performance_layout->setSpacing(12);
    QHBoxLayout* performance_header = new QHBoxLayout;
    QLabel* performance_title = new QLabel(tr("Performance"), performance_panel_);
    performance_title->setProperty("resultsSectionTitle", true);
    performance_header->addWidget(performance_title);
    performance_header->addStretch();
    performance_header->addWidget(new QLabel(tr("Scope"), performance_panel_));
    performance_scope_ = new QComboBox(performance_panel_);
    performance_scope_->setObjectName("resultsPerformanceScope");
    performance_scope_->addItem(tr("All"), QStringLiteral("all"));
    performance_scope_->addItem(tr("Train"), QStringLiteral("train"));
    performance_scope_->addItem(tr("Validation"), QStringLiteral("validation"));
    performance_scope_->addItem(tr("Test"), QStringLiteral("test"));
    performance_scope_->setToolTip(tr("Only selected, inferred images matching the table filters are included. "
                                      "Supervised metrics require confirmed annotations. Test includes unassigned images."));
    performance_scope_->setMinimumWidth(140);
    performance_header->addWidget(performance_scope_);
    performance_layout->addLayout(performance_header);
    performance_layout_ = new QGridLayout;
    performance_layout_->setHorizontalSpacing(0);
    performance_layout_->setVerticalSpacing(12);
    performance_layout->addLayout(performance_layout_);
    content_layout->addWidget(performance_panel_);

    QFrame* samples_panel = new QFrame(content_);
    samples_panel->setProperty("resultsPanel", true);
    QVBoxLayout* samples_layout = new QVBoxLayout(samples_panel);
    samples_layout->setContentsMargins(1, 1, 1, 1);
    samples_layout->setSpacing(0);
    QWidget* toolbar = new QWidget(samples_panel);
    QVBoxLayout* toolbar_layout = new QVBoxLayout(toolbar);
    toolbar_layout->setContentsMargins(16, 12, 16, 12);
    toolbar_layout->setSpacing(8);
    QHBoxLayout* samples_header = new QHBoxLayout;
    QLabel* samples_title = new QLabel(tr("Sample results"), toolbar);
    samples_title->setProperty("resultsSectionTitle", true);
    samples_header->addWidget(samples_title);
    state_ = new QLabel(toolbar);
    state_->setObjectName("taskResultsState");
    state_->setProperty("resultsCaption", true);
    samples_header->addWidget(state_);
    samples_header->addStretch();

    sample_filter_ = new SampleFilter(toolbar);
    sample_filter_->setObjectName("resultsSampleFilter");
    sample_filter_->setMinimumWidth(250);
    sample_filter_->setMaximumWidth(340);
    for (QToolButton* button : sample_filter_->findChildren<QToolButton*>()) {
        button->setFixedHeight(std::max(34, button->fontMetrics().height() + 16));
    }
    samples_header->addWidget(sample_filter_);
    metric_toggle_ = new QPushButton(tr("Metric filter +"), toolbar);
    metric_toggle_->setObjectName("resultsMetricToggle");
    metric_toggle_->setCheckable(true);
    samples_header->addWidget(metric_toggle_);
    toolbar_layout->addLayout(samples_header);

    metric_rule_ = new QWidget(toolbar);
    QHBoxLayout* filters = new QHBoxLayout(metric_rule_);
    filters->setContentsMargins(0, 0, 0, 0);
    filters->setSpacing(8);
    filters->addStretch();
    metric_filter_ = new QComboBox(metric_rule_);
    metric_filter_->setObjectName("resultsMetricFilter");
    metric_filter_->setMinimumWidth(175);
    metric_filter_->setEnabled(false);
    filters->addWidget(metric_filter_);
    metric_condition_ = new QComboBox(metric_rule_);
    metric_condition_->setObjectName("resultsMetricCondition");
    metric_condition_->addItem(tr("≥"), 0);
    metric_condition_->addItem(tr("≤"), 1);
    metric_condition_->setMinimumWidth(64);
    metric_condition_->setEnabled(false);
    filters->addWidget(metric_condition_);
    metric_value_ = new QDoubleSpinBox(metric_rule_);
    metric_value_->setObjectName("resultsMetricValue");
    metric_value_->setDecimals(4);
    metric_value_->setRange(-1000000.0, 1000000.0);
    metric_value_->setSingleStep(0.1);
    metric_value_->setKeyboardTracking(false);
    metric_value_->setMinimumWidth(125);
    metric_value_->setEnabled(false);
    filters->addWidget(metric_value_);
    QPushButton* clear_filter = new QPushButton(tr("Clear"), metric_rule_);
    filters->addWidget(clear_filter);
    toolbar_layout->addWidget(metric_rule_);
    metric_rule_->hide();
    samples_layout->addWidget(toolbar);

    table_ = new QTableWidget(samples_panel);
    table_->setObjectName("taskResultsTable");
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->verticalHeader()->hide();
    table_->setSortingEnabled(false);
    table_->setAlternatingRowColors(false);
    table_->setShowGrid(false);
    table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    table_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table_->horizontalHeader()->setMinimumSectionSize(72);
    table_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table_->horizontalHeader()->setMinimumHeight(39);
    table_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    table_->verticalHeader()->setDefaultSectionSize(std::max(40, table_->fontMetrics().height() + 16));
    table_->horizontalHeader()->setSortIndicatorShown(false);
    table_->horizontalHeader()->setSectionsClickable(true);
    table_->setItemDelegate(new ResultsCellDelegate(table_));
    samples_layout->addWidget(table_, 1);

    QFrame* footer = new QFrame(samples_panel);
    footer->setObjectName("resultsFooter");
    QHBoxLayout* footer_layout = new QHBoxLayout(footer);
    footer_layout->setContentsMargins(16, 10, 16, 10);
    selected_sample_ = new QLabel(tr("Selected: —"), footer);
    selected_sample_->setProperty("resultsCaption", true);
    footer_layout->addWidget(selected_sample_);
    footer_layout->addStretch();
    QLabel* shortcut_hint = new QLabel(tr("Double-click a row or press Enter"), footer);
    shortcut_hint->setProperty("resultsCaption", true);
    footer_layout->addWidget(shortcut_hint);
    open_annotation_ = new QPushButton(tr("Open in Annotation"), footer);
    open_annotation_->setObjectName("resultsOpenAnnotation");
    open_annotation_->setProperty("primary", true);
    open_annotation_->setEnabled(false);
    footer_layout->addWidget(open_annotation_);
    samples_layout->addWidget(footer);
    content_layout->addWidget(samples_panel, 1);
    root->addWidget(content_, 1);

    const QList<QWidget*> controls{model_combo_, weight_combo_, open_folder_, export_button_,
                                  performance_scope_, metric_toggle_, metric_filter_, metric_condition_,
                                  metric_value_, clear_filter, open_annotation_};
    for (QWidget* control : controls) {
        control->setMinimumHeight(std::max(34, control->fontMetrics().height() + 16));
    }

    empty_state_ = new QFrame(body);
    empty_state_->setObjectName("taskResultsEmptyState");
    empty_state_->setProperty("emptyState", true);
    QHBoxLayout* empty_layout = new QHBoxLayout(empty_state_);
    empty_layout->setContentsMargins(18, 12, 18, 12);
    QLabel* empty_copy = new QLabel(
        tr("No persisted result for this model and weight format."), empty_state_);
    empty_copy->setProperty("resultsCaption", true);
    empty_layout->addWidget(empty_copy);
    empty_layout->addStretch();
    empty_state_->hide();
    root->addWidget(empty_state_);

    empty_filler_ = new QWidget(body);
    empty_filler_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    empty_filler_->hide();
    root->addWidget(empty_filler_, 1);

    connect(metric_toggle_, &QPushButton::toggled, this, [this](bool expanded) {
        metric_rule_->setVisible(expanded);
        if (!expanded) {
            const bool was_active = metric_filter_->currentIndex() > 0;
            const QSignalBlocker blocker(metric_filter_);
            metric_filter_->setCurrentIndex(0);
            metric_condition_->setEnabled(false);
            metric_value_->setEnabled(false);
            metric_toggle_->setText(tr("Metric filter +"));
            if (was_active && !rebuilding_) {
                refresh_table();
            }
        }
    });
    connect(clear_filter, &QPushButton::clicked, this, [this] {
        metric_toggle_->setChecked(false);
    });

    connect(model_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (rebuilding_ || !service_) {
            return;
        }
        const QString model_id = model_combo_->currentData().toString();
        if (service_->selected_model_id() != model_id) {
            service_->select_inference_model(model_id);
            if (!service_->inference_selection_changed) {
                refresh();
            }
        }
    });
    connect(weight_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (rebuilding_ || !service_ || model_combo_->currentIndex() < 0 ||
            weight_combo_->currentIndex() < 0) {
            return;
        }
        const QString model_id = model_combo_->currentData().toString();
        const QString weight_id = weight_combo_->currentData().toString();
        if (service_->selected_model_id() != model_id ||
            service_->selected_weight_id() != weight_id) {
            service_->select_inference_result(model_id, weight_id);
            if (!service_->inference_selection_changed) {
                refresh();
            }
        }
    });
    connect(performance_scope_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (!rebuilding_) {
            refresh_performance();
        }
    });
    sample_filter_->changed = [this] {
        if (!rebuilding_) {
            refresh_table();
        }
    };
    connect(metric_filter_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        const bool active = metric_filter_->currentIndex() > 0;
        metric_condition_->setEnabled(active);
        metric_value_->setEnabled(active);
        metric_toggle_->setText(active ? tr("Metric filter · 1") : tr("Metric filter +"));
        if (!rebuilding_) {
            refresh_table();
        }
    });
    connect(metric_condition_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        if (!rebuilding_) {
            refresh_table();
        }
    });
    connect(metric_value_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double) {
        if (!rebuilding_) {
            refresh_table();
        }
    });
    connect(table_->horizontalHeader(), &QHeaderView::sectionClicked, this, [this](int column) {
        if (column < 0 || column >= columns_.size()) {
            return;
        }
        if (sort_column_ == column) {
            sort_descending_ = !sort_descending_;
        } else {
            sort_column_ = column;
            sort_descending_ = false;
        }
        table_->horizontalHeader()->setSortIndicatorShown(true);
        table_->horizontalHeader()->setSortIndicator(
            sort_column_, sort_descending_ ? Qt::DescendingOrder : Qt::AscendingOrder);
        refresh_table();
    });
    connect(open_folder_, &QPushButton::clicked, this, [this] {
        const auto* result = selected_result_set();
        if (!result) {
            return;
        }
        QDesktopServices::openUrl(
            QUrl::fromLocalFile(QString::fromStdString(result->result_directory)));
    });
    connect(export_button_, &QPushButton::clicked, this, [this] {
        export_results();
    });
    const auto open_sample = [this](int row) {
        if (!open_annotation_requested || row < 0 ||
            row >= static_cast<int>(rows_.size())) {
            return;
        }
        const QString sample_id = rows_[static_cast<size_t>(row)].sample_id;
        if (sample_id.isEmpty() || !rows_[static_cast<size_t>(row)].openable) {
            return;
        }
        QStringList working_set;
        QSet<QString> seen;
        for (const RowData& data : rows_) {
            if (data.openable && !data.sample_id.isEmpty() && !seen.contains(data.sample_id)) {
                seen.insert(data.sample_id);
                working_set.push_back(data.sample_id);
            }
        }
        open_annotation_requested(sample_id, working_set);
    };
    connect(table_, &QTableWidget::cellDoubleClicked, this, [open_sample](int row, int) {
        open_sample(row);
    });
    connect(open_annotation_, &QPushButton::clicked, this, [this, open_sample] {
        open_sample(table_->currentRow());
    });
    for (int key : {int(Qt::Key_Return), int(Qt::Key_Enter)}) {
        QShortcut* shortcut = new QShortcut(QKeySequence(key), table_);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, this, [this, open_sample] {
            open_sample(table_->currentRow());
        });
    }
    connect(table_, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
        const bool valid = row >= 0 && row < static_cast<int>(rows_.size());
        selected_sample_->setText(valid
            ? tr("Selected: %1").arg(rows_[static_cast<size_t>(row)].cells.value(0))
            : tr("Selected: —"));
        open_annotation_->setEnabled(valid && rows_[static_cast<size_t>(row)].openable &&
                                     static_cast<bool>(open_annotation_requested));
    });
    UiMetrics::apply_semantic_metrics(this);
    refresh();
}

const InferenceResultSet* ResultsWorkspace::selected_result_set() const {
    return service_ ? service_->selected_inference_result() : nullptr;
}

void ResultsWorkspace::bind_sample_filter() {
    if (!sample_filter_) {
        return;
    }
    SampleFilterState* state = filter_state ? filter_state : &local_filter_state_;
    if (bound_filter_service_ == service_ && bound_filter_state_ == state) {
        return;
    }
    bound_filter_service_ = service_;
    bound_filter_state_ = state;
    sample_filter_->bind(service_, state);
}

void ResultsWorkspace::set_service(TaskWorkspaceService* service) {
    const bool changed = service_ != service;
    service_ = service;
    if (changed) {
        configured_task_.clear();
        configured_table_task_.clear();
        columns_.clear();
        rows_.clear();
        table_->setRowCount(0);
        sort_column_ = -1;
        sort_descending_ = false;
    }
    bind_sample_filter();
    refresh();
}

void ResultsWorkspace::set_models(const std::vector<jocelin::model::ModelEntry>& models) {
    (void)models;
    if (service_) {
        rebuild_selectors();
    }
}

void ResultsWorkspace::rebuild_selectors() {
    if (!model_combo_ || !weight_combo_) {
        return;
    }
    const QSignalBlocker model_blocker(model_combo_);
    const QSignalBlocker weight_blocker(weight_combo_);
    model_combo_->clear();
    weight_combo_->clear();
    if (!service_) {
        model_combo_->setEnabled(false);
        weight_combo_->setEnabled(false);
        return;
    }
    const auto& models = service_->models();
    for (const auto& model : models) {
        model_combo_->addItem(QString::fromStdString(model.name),
                              QString::fromStdString(model.id));
    }
    model_combo_->setEnabled(!models.empty());
    const int model_index = model_combo_->findData(service_->selected_model_id());
    if (model_index >= 0) {
        model_combo_->setCurrentIndex(model_index);
    }
    const auto* model = service_->find_model(service_->selected_model_id());
    if (model) {
        for (const auto& weight : model->weights) {
            weight_combo_->addItem(
                QString::fromStdString(weight.id) + " · " + weight_type_label(weight.format),
                QString::fromStdString(weight.id));
        }
    }
    weight_combo_->setEnabled(weight_combo_->count() > 0);
    const int weight_index = weight_combo_->findData(service_->selected_weight_id());
    if (weight_index >= 0) {
        weight_combo_->setCurrentIndex(weight_index);
    }
}

void ResultsWorkspace::rebuild_performance_cards(const QString& task) {
    if (!performance_layout_) {
        return;
    }
    rebuilding_ = true;
    while (QLayoutItem* item = performance_layout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    performance_cards_.clear();
    QVector<QPair<QString, QString>> fields;
    if (task == "cls") {
        fields = {{"accuracy", tr("Accuracy")}, {"precision", tr("Precision")},
                  {"recall", tr("Recall")}, {"f1", tr("F1")}};
    } else if (task == "sg") {
        fields = {{"mean_iou", tr("Mean IoU")}, {"precision", tr("Precision")},
                  {"recall", tr("Recall")}, {"f1", tr("F1")},
                  {"foreground_ratio", tr("Foreground ratio")}, {"mean_confidence", tr("Mean confidence")}};
    } else if (task == "od") {
        fields = {{"precision", tr("Precision")}, {"recall", tr("Recall")},
                  {"f1", tr("F1")}, {"mean_matched_iou", tr("Mean matched IoU")},
                  {"true_positives", tr("True positives")}, {"false_positives", tr("False positives")},
                  {"false_negatives", tr("False negatives")},
                  {"false_positives_per_negative_image", tr("FP / negative image")}};
    }
    if (!fields.isEmpty()) {
        fields.append({"result_count", tr("Inferred images")});
        fields.append({"supervised_count", tr("Evaluated images")});
        fields.append({"mean_time_ms", tr("Mean time (ms)")});
    }
    const int quality_count = fields.isEmpty() ? 0 : fields.size() - 3;
    const int quality_rows = (quality_count + 3) / 4;
    for (int index = 0; index < quality_count; ++index) {
        QFrame* card = new QFrame(performance_panel_);
        card->setProperty("resultsMetricBlock", true);
        QVBoxLayout* layout = new QVBoxLayout(card);
        layout->setContentsMargins(index % 4 == 0 ? 4 : 18, 0, 12, 0);
        layout->setSpacing(4);
        QLabel* name = new QLabel(fields[index].second, card);
        name->setProperty("resultsCaption", true);
        name->setWordWrap(true);
        QLabel* value = new QLabel(QStringLiteral("—"), card);
        value->setProperty("resultsMetricValue", true);
        if (fields[index].first == "mean_iou") {
            value->setProperty("resultsPrimary", true);
        }
        layout->addWidget(name);
        layout->addWidget(value);
        performance_layout_->addWidget(card, index / 4, index % 4);
        performance_cards_.push_back({fields[index].first, value});
    }
    if (!fields.isEmpty()) {
        QWidget* support = new QWidget(performance_panel_);
        QGridLayout* support_layout = new QGridLayout(support);
        support_layout->setContentsMargins(18, 0, 0, 0);
        support_layout->setHorizontalSpacing(14);
        support_layout->setVerticalSpacing(8);
        for (int index = quality_count; index < fields.size(); ++index) {
            QLabel* name = new QLabel(fields[index].second, support);
            name->setProperty("resultsCaption", true);
            QLabel* value = new QLabel(QStringLiteral("—"), support);
            value->setProperty("resultsSupportValue", true);
            value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            support_layout->addWidget(name, index - quality_count, 0);
            support_layout->addWidget(value, index - quality_count, 1);
            performance_cards_.push_back({fields[index].first, value});
        }
        performance_layout_->addWidget(support, 0, 4, quality_rows, 1, Qt::AlignVCenter);
    }
    for (int column = 0; column < 5; ++column) {
        performance_layout_->setColumnStretch(column, column == 4 ? 2 : 1);
    }
    rebuilding_ = false;
}

void ResultsWorkspace::configure_table(const QString& task) {
    if (!table_) {
        return;
    }
    rebuilding_ = true;
    columns_.clear();
    if (task == "ad") {
        columns_ = {
            {"sample", tr("Sample"), false}, {"split", tr("Split"), false},
            {"prediction", tr("Prediction"), false}, {"score", tr("Score"), true},
            {"threshold", tr("Threshold"), true}, {"recommended", tr("Recommended"), true},
            {"inference_time_ms", tr("Time (ms)"), true}};
    } else if (task == "cls") {
        columns_ = {
            {QStringLiteral("sample"), tr("Sample"), false},
            {QStringLiteral("split"), tr("Split"), false},
            {QStringLiteral("prediction"), tr("Prediction"), false},
            {QStringLiteral("target"), tr("Target"), false},
            {QStringLiteral("confidence"), tr("Confidence"), true},
            {QStringLiteral("accuracy"), tr("Accuracy"), true},
            {QStringLiteral("inference_time_ms"), tr("Time (ms)"), true}};
    } else if (task == "sg") {
        columns_ = {
            {QStringLiteral("sample"), tr("Sample"), false},
            {QStringLiteral("split"), tr("Split"), false},
            {QStringLiteral("mean_iou"), tr("Mean IoU"), true},
            {QStringLiteral("precision"), tr("Precision"), true},
            {QStringLiteral("recall"), tr("Recall"), true},
            {QStringLiteral("f1"), tr("F1"), true},
            {QStringLiteral("area"), tr("Area (px)"), true},
            {QStringLiteral("confidence"), tr("Confidence"), true},
            {QStringLiteral("inference_time_ms"), tr("Time (ms)"), true}};
    } else if (task == "od") {
        columns_ = {
            {QStringLiteral("sample"), tr("Sample"), false},
            {QStringLiteral("split"), tr("Split"), false},
            {QStringLiteral("detections"), tr("Detections"), true},
            {QStringLiteral("true_positives"), tr("TP"), true},
            {QStringLiteral("false_positives"), tr("FP"), true},
            {QStringLiteral("false_negatives"), tr("FN"), true},
            {QStringLiteral("precision"), tr("Precision"), true},
            {QStringLiteral("recall"), tr("Recall"), true},
            {QStringLiteral("f1"), tr("F1"), true},
            {QStringLiteral("mean_matched_iou"), tr("Mean matched IoU"), true},
            {QStringLiteral("inference_time_ms"), tr("Time (ms)"), true}};
    }
    QStringList headers;
    {
        const QSignalBlocker blocker(metric_filter_);
        metric_filter_->clear();
        metric_filter_->addItem(tr("No metric filter"), -1);
        for (int column = 0; column < columns_.size(); ++column) {
            headers.push_back(columns_[column].title);
            if (columns_[column].numeric) {
                metric_filter_->addItem(columns_[column].title, column);
            }
        }
        metric_filter_->setCurrentIndex(0);
        metric_filter_->setEnabled(!columns_.isEmpty());
        metric_condition_->setCurrentIndex(0);
        metric_condition_->setEnabled(false);
        metric_value_->setValue(0.0);
        metric_value_->setEnabled(false);
    }
    table_->setColumnCount(columns_.size());
    table_->setHorizontalHeaderLabels(headers);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    const QFontMetrics header_metrics(table_->horizontalHeader()->font());
    const QFontMetrics cell_metrics(table_->font());
    for (int column = 0; column < columns_.size(); ++column) {
        const Column& field = columns_[column];
        int width = std::max(header_metrics.horizontalAdvance(field.title) + 48,
                             cell_metrics.horizontalAdvance(QStringLiteral("0.0000")) + 32);
        if (field.key == "sample") {
            width = std::max(width, 260);
        } else if (field.key == "split") {
            width = std::max(width, 128);
        } else if (field.key == "mean_iou") {
            width = std::max(width, 150);
        } else if (field.numeric) {
            width = std::max(width, 110);
        } else {
            width = std::max(width, 150);
        }
        table_->setColumnWidth(column, width);
    }
    {
        const QSignalBlocker blocker(metric_toggle_);
        metric_toggle_->setChecked(false);
        metric_toggle_->setText(tr("Metric filter +"));
        metric_rule_->hide();
    }
    table_->horizontalHeader()->setSortIndicatorShown(sort_column_ >= 0 && sort_column_ < columns_.size());
    if (sort_column_ >= columns_.size()) {
        sort_column_ = -1;
        sort_descending_ = false;
    }
    rebuilding_ = false;
}

void ResultsWorkspace::set_performance_value(const QString& key, const QString& text) {
    for (const PerformanceCard& card : performance_cards_) {
        if (card.key == key && card.value) {
            card.value->setText(text);
            return;
        }
    }
}

void ResultsWorkspace::refresh_performance() {
    for (const PerformanceCard& card : performance_cards_) {
        if (card.value) {
            card.value->setText(QStringLiteral("—"));
        }
    }
    const auto* result_set = selected_result_set();
    if (!service_ || !result_set) {
        return;
    }
    const QString split = performance_scope_->currentData().toString();
    std::vector<const ResultReference*> selected;
    selected.reserve(rows_.size());
    std::size_t supervised_count = 0;
    std::size_t timed_count = 0;
    double total_time_ms = 0.0;
    for (const RowData& row : rows_) {
        if (!row.included || (split != "all" && split != row.split)) {
            continue;
        }
        const ResultReference& reference = result_set->samples.at(row.result_index);
        selected.push_back(&reference);
        supervised_count += std::visit([](const auto& value) -> bool {
            using Result = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<Result, jocelin::result::cls::ClsResult>) {
                return value.target_class.has_value();
            } else if constexpr (std::is_same_v<Result, jocelin::result::sg::SgResult>) {
                return value.metrics.available;
            } else if constexpr (std::is_same_v<Result, jocelin::result::ad::AdResult>) {
                return false;
            } else {
                return value.evaluation.has_value();
            }
        }, reference.result);
        if (reference.inference_time_ms) {
            total_time_ms += *reference.inference_time_ms;
            ++timed_count;
        }
    }
    set_performance_value("result_count", QString::number(static_cast<qulonglong>(selected.size())));
    set_performance_value("supervised_count", QString::number(static_cast<qulonglong>(supervised_count)));
    if (timed_count > 0) {
        set_performance_value("mean_time_ms", QString::number(total_time_ms / timed_count, 'f', 2));
    }
    std::optional<jocelin::inference::InferenceMetric> filtered;
    if (selected.size() != result_set->samples.size()) {
        filtered = service_->metrics(*result_set, selected);
    }
    const auto& result = filtered ? *filtered : service_->full_metrics(*result_set);
    const auto show_prf = [this](const jocelin::metric::PRF& prf) {
        set_performance_value("precision", metric_text(prf.precision));
        set_performance_value("recall", metric_text(prf.recall));
        set_performance_value("f1", metric_text(prf.f1));
    };
    if (const auto* cls = std::get_if<jocelin::metric::cls::ClsScopeMetrics>(&result)) {
        if (cls->available) {
            set_performance_value("accuracy", metric_text(true, cls->accuracy));
            show_prf({cls->precision, cls->recall, cls->f1});
        }
    } else if (const auto* sg = std::get_if<jocelin::metric::sg::SgMetrics>(&result)) {
        set_performance_value("foreground_ratio", metric_text(sg->prediction.foreground_ratio()));
        set_performance_value("mean_confidence", metric_text(sg->prediction.mean_confidence()));
        const auto* model = service_->find_model(QString::fromStdString(result_set->model_id));
        QStringList ious;
        if (model && model->classes.size() == sg->per_class_iou.size()) {
            for (size_t i = 0; i < model->classes.size(); ++i) {
                ious.append(QString::fromStdString(model->classes[i].name) + "  " + metric_text(sg->per_class_iou[i]));
            }
        }
        for (const auto& card : performance_cards_) {
            if (card.key == "mean_iou" && card.value) {
                card.value->setToolTip(ious.join(QChar('\n')));
            }
        }
        if (sg->available) {
            set_performance_value("mean_iou", metric_text(true, sg->mean_iou));
            show_prf({sg->precision, sg->recall, sg->f1});
        }
    } else if (std::holds_alternative<jocelin::metric::od::OdScopeMetrics>(result)) {
        const auto& od = std::get<jocelin::metric::od::OdScopeMetrics>(result);
        if (!od.available()) {
            return;
        }
        const auto overall = od.overall();
        show_prf(jocelin::metric::compute_prf({overall.tp, overall.fp, overall.fn}));
        set_performance_value("true_positives", QString::number(static_cast<qulonglong>(overall.tp)));
        set_performance_value("false_positives", QString::number(static_cast<qulonglong>(overall.fp)));
        set_performance_value("false_negatives", QString::number(static_cast<qulonglong>(overall.fn)));
        set_performance_value("mean_matched_iou", metric_text(overall.mean_matched_iou()));
        set_performance_value("false_positives_per_negative_image", metric_text(od.false_positives_per_negative_image()));
    }
}

void ResultsWorkspace::sort_rows() {
    if (sort_column_ < 0 || sort_column_ >= columns_.size()) {
        return;
    }
    const int column = sort_column_;
    const bool numeric = columns_[column].numeric;
    const bool descending = sort_descending_;
    std::stable_sort(rows_.begin(), rows_.end(), [&](const RowData& left, const RowData& right) {
        const QVariant a = left.sort_values.value(column);
        const QVariant b = right.sort_values.value(column);
        const bool a_missing = !a.isValid() || a.isNull();
        const bool b_missing = !b.isValid() || b.isNull();
        if (a_missing != b_missing) {
            return !a_missing;
        }
        if (!a_missing) {
            int comparison = 0;
            if (numeric) {
                const double av = a.toDouble();
                const double bv = b.toDouble();
                comparison = av < bv ? -1 : av > bv ? 1 : 0;
            } else {
                comparison = QString::compare(a.toString(), b.toString(), Qt::CaseInsensitive);
            }
            if (comparison != 0) {
                return descending ? comparison > 0 : comparison < 0;
            }
        }
        return left.order < right.order;
    });
}

std::vector<ResultsWorkspace::RowData> ResultsWorkspace::collect_rows(bool filtered) const {
    std::vector<RowData> rows;
    const InferenceResultSet* result_set = selected_result_set();
    if (!service_ || !result_set) {
        return rows;
    }
    const QString task = QString::fromStdString(service_->task().task);
    const auto& binding = service_->binding();
    QHash<QString, const TaskSampleBinding*> samples_by_id;
    QHash<QString, int> sample_indices;
    for (int index = 0; index < static_cast<int>(binding.samples.size()); ++index) {
        const TaskSampleBinding& sample = binding.samples[static_cast<size_t>(index)];
        const QString id = QString::fromStdString(sample.sample_id);
        samples_by_id.insert(id, &sample);
        sample_indices.insert(id, index);
    }
    const auto* model = service_->find_model(QString::fromStdString(result_set->model_id));
    const int filter_column = metric_filter_->currentData().toInt();
    const bool filter_active = filtered && filter_column >= 0 && filter_column < columns_.size();
    const bool filter_less_equal = metric_condition_->currentIndex() == 1;
    const double filter_threshold = metric_value_->value();
    int order = 0;
    for (size_t index = 0; index < result_set->samples.size(); ++index) {
        const ResultReference& reference = result_set->samples[index];
        const QString sample_id = QString::fromStdString(reference.source_sample_id);
        const TaskSampleBinding* sample = samples_by_id.value(sample_id, nullptr);
        const int source_index = sample_indices.value(sample_id, -1);
        if (filtered && sample_filter_ && sample_filter_->active()) {
            if (!sample || !sample_filter_->matches(*sample)) {
                continue;
            }
        }
        const QString image_path = result_image_path(reference);
        QString sample_name = sample_id;
        QString split_name = QStringLiteral("—");
        QString tooltip = image_path;
        if (sample && source_index >= 0 && !sample->image_paths.empty()) {
            sample_name = image_display_name(source_index, *sample);
            split_name = split_label(sample->split);
            if (sample->image_paths.size() > 1) {
                const QString absolute_path = QFileInfo(image_path).absoluteFilePath();
                for (size_t i = 0; i < sample->image_paths.size(); ++i) {
                    if (QFileInfo(QString::fromStdString(sample->image_paths[i])).absoluteFilePath() == absolute_path) {
                        sample_name += tr(" · %1/%2").arg(i + 1).arg(sample->image_paths.size());
                        break;
                    }
                }
            }
            // Results consumes metadata, not image files. Never probe image headers per row.
            tooltip = tr("Sample: %1\nPath: %2\nSplit: %3\nAnnotation: %4")
                .arg(sample_name, image_path, split_name, annotation_label(*sample));
        }
        RowData row;
        row.result_index = index;
        row.included = sample && sample->selected;
        if (sample) {
            // Keep the same split convention as SampleFilter.
            row.split = QString::fromStdString(sample->split == "unassigned" ? "test" : sample->split);
        }
        row.sample_id = sample_id;
        row.image_path = image_path;
        row.openable = sample && !sample->image_paths.empty();
        row.tooltip = tooltip;
        row.order = order++;
        auto add_text = [&row](const QString& text) {
            row.cells.push_back(text);
            row.sort_values.push_back(text);
        };
        auto add_number = [&row](const std::optional<double>& value, const QString& text) {
            row.cells.push_back(value.has_value() ? text : QStringLiteral("—"));
            row.sort_values.push_back(value.has_value() ? QVariant(*value) : QVariant());
        };
        auto add_count = [&row](const std::optional<std::size_t>& value) {
            if (value.has_value()) {
                row.cells.push_back(QString::number(static_cast<qulonglong>(*value)));
                row.sort_values.push_back(QVariant::fromValue(static_cast<qulonglong>(*value)));
            } else {
                row.cells.push_back(QStringLiteral("—"));
                row.sort_values.push_back(QVariant());
            }
        };
        auto add_time = [&row](const std::optional<double>& value) {
            if (value.has_value()) {
                row.cells.push_back(QString::number(*value, 'f', 2));
                row.sort_values.push_back(*value);
            } else {
                row.cells.push_back(QStringLiteral("—"));
                row.sort_values.push_back(QVariant());
            }
        };
        if (task == "ad") {
            const auto* value = std::get_if<jocelin::result::ad::AdResult>(&reference.result);
            if (!value) { continue; }
            add_text(sample_name);
            add_text(split_name);
            add_text(value->ng ? "NG" : "OK");
            add_number(value->anomaly_score, QString::number(value->anomaly_score, 'g', 6));
            add_number(value->threshold, QString::number(value->threshold, 'g', 6));
            add_number(value->recommended_threshold, metric_text(value->recommended_threshold));
            add_time(reference.inference_time_ms);
        } else if (task == "cls") {
            const auto* value = std::get_if<jocelin::result::cls::ClsResult>(&reference.result);
            if (!value) {
                continue;
            }
            add_text(sample_name);
            add_text(split_name);
            add_text(classification_class_name(value->predicted_class, model));
            QString target_name = QStringLiteral("—");
            std::optional<double> accuracy;
            if (value->target_class.has_value()) {
                const int target = *value->target_class;
                target_name = classification_class_name(target, model);
                if (model && !model->classes.empty() && target >= 0 &&
                    target < static_cast<int>(model->classes.size()) &&
                    value->predicted_class >= -1 &&
                    value->predicted_class < static_cast<int>(model->classes.size())) {
                    accuracy = value->predicted_class == target ? 1.0 : 0.0;
                }
            }
            add_text(target_name);
            add_number(value->confidence,
                       QString::number(value->confidence, 'f', 4));
            add_number(accuracy, accuracy.has_value() ? QString::number(*accuracy, 'f', 4) : QString{});
            add_time(reference.inference_time_ms);
        } else if (task == "sg") {
            const auto* value = std::get_if<jocelin::result::sg::SgResult>(&reference.result);
            if (!value) {
                continue;
            }
            add_text(sample_name);
            add_text(split_name);
            const bool available = value->metrics.available;
            add_number(available ? std::optional<double>(value->metrics.mean_iou) : std::nullopt,
                       available ? QString::number(value->metrics.mean_iou, 'f', 4) : QString{});
            add_number(available ? std::optional<double>(value->metrics.precision) : std::nullopt,
                       available ? QString::number(value->metrics.precision, 'f', 4) : QString{});
            add_number(available ? std::optional<double>(value->metrics.recall) : std::nullopt,
                       available ? QString::number(value->metrics.recall, 'f', 4) : QString{});
            add_number(available ? std::optional<double>(value->metrics.f1) : std::nullopt,
                       available ? QString::number(value->metrics.f1, 'f', 4) : QString{});
            add_count(static_cast<std::size_t>(value->predicted_area));
            const auto confidence = value->metrics.prediction.mean_confidence();
            add_number(confidence, metric_text(confidence));
            add_time(reference.inference_time_ms);
        } else if (task == "od") {
            const auto* value = std::get_if<jocelin::result::od::OdResult>(&reference.result);
            if (!value) {
                continue;
            }
            add_text(sample_name);
            add_text(split_name);
            add_count(value->detections.size());
            std::optional<std::size_t> tp;
            std::optional<std::size_t> fp;
            std::optional<std::size_t> fn;
            std::optional<double> precision;
            std::optional<double> recall;
            std::optional<double> f1;
            std::optional<double> matched_iou;
            if (value->evaluation.has_value() && !value->evaluation->per_class.empty()) {
                const auto overall = value->evaluation->overall();
                tp = overall.tp;
                fp = overall.fp;
                fn = overall.fn;
                precision = overall.precision();
                recall = overall.recall();
                f1 = overall.f1();
                matched_iou = overall.mean_matched_iou();
            }
            add_count(tp);
            add_count(fp);
            add_count(fn);
            add_number(precision, metric_text(precision));
            add_number(recall, metric_text(recall));
            add_number(f1, metric_text(f1));
            add_number(matched_iou, metric_text(matched_iou));
            add_time(reference.inference_time_ms);
        } else {
            continue;
        }
        if (filter_active) {
            const QVariant raw = row.sort_values.value(filter_column);
            if (!raw.isValid() || raw.isNull()) {
                continue;
            }
            const double value = raw.toDouble();
            if (filter_less_equal ? value > filter_threshold : value < filter_threshold) {
                continue;
            }
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

void ResultsWorkspace::refresh_table() {
    if (!table_ || !service_) {
        if (table_) {
            table_->setRowCount(0);
        }
        return;
    }
    const auto* result_set = selected_result_set();
    const QString task = QString::fromStdString(service_->task().task);
    if (configured_table_task_ != task) {
        configure_table(task);
        configured_table_task_ = task;
    }
    QString previous_sample;
    QString previous_image;
    const int previous_row = table_->currentRow();
    if (previous_row >= 0 && previous_row < static_cast<int>(rows_.size())) {
        previous_sample = rows_[static_cast<size_t>(previous_row)].sample_id;
        previous_image = rows_[static_cast<size_t>(previous_row)].image_path;
    }
    rows_.clear();
    if (!result_set) {
        table_->setRowCount(0);
        state_->clear();
        return;
    }
    rows_ = collect_rows(true);
    refresh_performance();
    sort_rows();
    int selected_row = rows_.empty() ? -1 : 0;
    table_->setUpdatesEnabled(false);
    {
        const QSignalBlocker blocker(table_);
        table_->clearSelection();
        table_->setCurrentCell(-1, -1);
        table_->clearContents();
        table_->setRowCount(static_cast<int>(rows_.size()));
        for (int row = 0; row < static_cast<int>(rows_.size()); ++row) {
            const RowData& data = rows_[static_cast<size_t>(row)];
            if (data.sample_id == previous_sample && data.image_path == previous_image) {
                selected_row = row;
            }
            for (int column = 0; column < columns_.size(); ++column) {
                QTableWidgetItem* item = new QTableWidgetItem(data.cells.value(column));
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                if (columns_[column].numeric) {
                    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                }
                if (columns_[column].key == "mean_iou") {
                    item->setData(Qt::UserRole + 1, data.sort_values.value(column));
                }
                if (column == 0 && !data.tooltip.isEmpty()) {
                    item->setToolTip(data.tooltip);
                }
                table_->setItem(row, column, item);
            }
        }
    }
    selected_sample_->setText(tr("Selected: —"));
    open_annotation_->setEnabled(false);
    if (selected_row >= 0) {
        table_->setCurrentCell(selected_row, 0, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        table_->scrollToItem(table_->item(selected_row, 0), QAbstractItemView::EnsureVisible);
    }
    table_->setUpdatesEnabled(true);
    if (rows_.empty()) {
        state_->setText(tr("No matching sample results. 0 / %1").arg(result_set->samples.size()));
    } else {
        state_->setText(tr("%1 / %2").arg(rows_.size()).arg(result_set->samples.size()));
    }
}

void ResultsWorkspace::update_empty_state() {
    const auto* result = selected_result_set();
    if (content_) {
        content_->setVisible(result != nullptr);
    }
    if (empty_state_) {
        empty_state_->setVisible(result == nullptr);
    }
    if (empty_filler_) {
        empty_filler_->setVisible(result == nullptr);
    }
    if (open_folder_) {
        open_folder_->setEnabled(result != nullptr);
    }
    if (export_button_) {
        export_button_->setEnabled(result != nullptr);
    }
}

void ResultsWorkspace::set_active(bool active) {
    active_ = active;
    if (active_ && dirty_) {
        refresh();
    }
}

void ResultsWorkspace::refresh() {
    dirty_ = true;
    if (!active_ && service_) {
        return;
    }
    dirty_ = false;
    rebuilding_ = true;
    rebuild_selectors();
    rebuilding_ = false;
    const QString task = service_ ? QString::fromStdString(service_->task().task) : QString{};
    if (configured_task_ != task || (task.isEmpty() && !performance_cards_.isEmpty())) {
        configured_task_ = task;
        rebuild_performance_cards(task);
    }
    update_empty_state();
    if (!selected_result_set()) {
        rows_.clear();
        selected_sample_->setText(tr("Selected: —"));
        open_annotation_->setEnabled(false);
        if (table_) {
            table_->setRowCount(0);
        }
        if (state_) {
            state_->clear();
        }
        for (const PerformanceCard& card : performance_cards_) {
            if (card.value) {
                card.value->setText(QStringLiteral("—"));
            }
        }
        return;
    }
    sample_filter_->refresh_classes();
    refresh_table();
}

void ResultsWorkspace::export_results() {
    const InferenceResultSet* current = selected_result_set();
    if (!service_ || !current) {
        return;
    }
    // Capture one branch and its visible order before opening a nested event loop.
    const InferenceResultSet source = *current;
    const std::vector<RowData> filtered_rows = rows_;
    const std::vector<RowData> all_rows = collect_rows(false);
    ResultsExportRequest request;
    request.task = QString::fromStdString(service_->task().task);
    request.model_id = QString::fromStdString(source.model_id);
    request.weight_id = QString::fromStdString(source.weight_id);
    request.weight_format = QString::fromStdString(source.weight_format);
    const jocelin::model::ModelEntry* model = service_->find_model(request.model_id);
    if (model) {
        request.model_name = QString::fromStdString(model->name);
        request.classes = model->classes;
    }
    for (const Column& column : columns_) {
        request.columns.append(column.key);
    }
    const SampleFilterState& filters = filter_state ? *filter_state : local_filter_state_;
    const auto json_set = [](const QSet<QString>& set) {
        QStringList values = set.values();
        values.sort();
        return QJsonArray::fromStringList(values);
    };
    request.filters = {{"splits", json_set(filters.splits)}, {"classes", json_set(filters.classes)}};
    const int metric_column = metric_filter_->currentData().toInt();
    if (metric_column >= 0 && metric_column < columns_.size()) {
        request.filters.insert("metric", columns_[metric_column].key);
        request.filters.insert("condition", metric_condition_->currentIndex() == 1 ? "<=" : ">=");
        request.filters.insert("threshold", metric_value_->value());
    }
    // Compute both selectable scopes against this snapshot using the same Core accumulators.
    const auto scope_metrics = [this, &source](const std::vector<RowData>& rows) {
        std::vector<const ResultReference*> references;
        references.reserve(rows.size());
        for (const RowData& row : rows) {
            references.push_back(&source.samples.at(row.result_index));
        }
        return service_->metrics(source, references);
    };
    const jocelin::inference::InferenceMetric filtered_metrics = scope_metrics(filtered_rows);
    const jocelin::inference::InferenceMetric all_metrics = scope_metrics(all_rows);

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Export Results"));
    dialog.setMinimumWidth(470);
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QLabel* context = new QLabel(tr("%1 · %2 · %3").arg(request.task.toUpper(),
        request.model_name.isEmpty() ? request.model_id : request.model_name, request.weight_id), &dialog);
    context->setWordWrap(true);
    layout->addWidget(context);
    QComboBox* scope = new QComboBox(&dialog);
    scope->setObjectName("resultsExportScope");
    scope->addItem(tr("Current filtered results (%1 images)").arg(static_cast<qulonglong>(filtered_rows.size())));
    scope->addItem(tr("All results for this Model/Weight (%1 images)").arg(static_cast<qulonglong>(all_rows.size())));
    layout->addWidget(scope);
    QLabel* explanation = new QLabel(tr("CSV, metrics and prediction files use the same image set. "
        "Summary metrics are recomputed for this set, independently of the Performance Scope selector."), &dialog);
    explanation->setWordWrap(true);
    layout->addWidget(explanation);
    QCheckBox* results = new QCheckBox(tr("Results table (CSV)"), &dialog);
    results->setObjectName("resultsExportTable");
    results->setChecked(true);
    layout->addWidget(results);
    QCheckBox* performance = new QCheckBox(tr("Summary metrics (CSV)"), &dialog);
    performance->setObjectName("resultsExportPerformance");
    performance->setChecked(true);
    layout->addWidget(performance);
    QCheckBox* predictions = new QCheckBox(request.task == "od" ? tr("Detection boxes (CSV)") :
        request.task == "ad" ? tr("Anomaly maps") : tr("Prediction masks"), &dialog);
    predictions->setObjectName("resultsExportPredictions");
    predictions->setVisible(request.task != "cls");
    layout->addWidget(predictions);
    QCheckBox* visualizations = new QCheckBox(request.task == "cls" ? tr("Existing heatmaps") : tr("Existing visualizations"), &dialog);
    visualizations->setObjectName("resultsExportVisualizations");
    visualizations->setVisible(request.task != "od");
    layout->addWidget(visualizations);
    QLabel* availability = new QLabel(&dialog);
    availability->setWordWrap(true);
    layout->addWidget(availability);
    QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Save)->setText(tr("Export"));
    layout->addWidget(buttons);
    const auto update_options = [&] {
        const std::vector<RowData>& rows = scope->currentIndex() == 0 ? filtered_rows : all_rows;
        size_t masks = 0;
        size_t visuals = 0;
        for (const RowData& row : rows) {
            std::visit([&](const auto& value) {
                using Result = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<Result, jocelin::result::sg::SgResult>) {
                    masks += QFileInfo(QString::fromStdString(value.mask_path)).isFile();
                    visuals += QFileInfo(QString::fromStdString(value.visualization_path)).isFile();
                } else if constexpr (std::is_same_v<Result, jocelin::result::ad::AdResult>) {
                    masks += QFileInfo(QString::fromStdString(value.map_path)).isFile();
                    visuals += QFileInfo(QString::fromStdString(value.heatmap_path)).isFile();
                } else if constexpr (std::is_same_v<Result, jocelin::result::cls::ClsResult>) {
                    visuals += QFileInfo(QString::fromStdString(value.heatmap_path)).isFile();
                }
            }, source.samples.at(row.result_index).result);
        }
        const qulonglong count = static_cast<qulonglong>(rows.size());
        QString text;
        if (request.task == "ad") {
            text = tr("Available maps: %1/%2; visualizations: %3/%2.")
                .arg(static_cast<qulonglong>(masks)).arg(count).arg(static_cast<qulonglong>(visuals));
        } else if (request.task == "sg") {
            text = tr("Available masks: %1/%2; visualizations: %3/%2.")
                .arg(static_cast<qulonglong>(masks)).arg(count).arg(static_cast<qulonglong>(visuals));
        } else if (request.task == "cls") {
            text = tr("Available heatmaps: %1/%2.").arg(static_cast<qulonglong>(visuals)).arg(count);
        }
        const bool missing = (predictions->isChecked() && (request.task == "sg" || request.task == "ad") && masks != rows.size()) ||
            (visualizations->isChecked() && visuals != rows.size());
        if (missing) {
            text += '\n' + tr("Some requested files are missing. Change the filter or uncheck that content to export.");
        }
        availability->setText(text);
        buttons->button(QDialogButtonBox::Save)->setEnabled(!rows.empty() && !missing &&
            (results->isChecked() || performance->isChecked() || predictions->isChecked() || visualizations->isChecked()));
    };
    connect(scope, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, update_options);
    for (QCheckBox* option : {results, performance, predictions, visualizations}) {
        connect(option, &QCheckBox::toggled, &dialog, update_options);
    }
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    update_options();
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const QString directory = QFileDialog::getExistingDirectory(this, tr("Choose export parent folder"));
    if (directory.isEmpty()) {
        return;
    }
    const bool filtered = scope->currentIndex() == 0;
    request.scope = filtered ? "current_filtered_results" : "all_results_for_model_weight";
    request.metrics = filtered ? filtered_metrics : all_metrics;
    if (!filtered) {
        request.filters = {};
    }
    request.results = results->isChecked();
    request.performance = performance->isChecked();
    request.predictions = predictions->isChecked();
    request.visualizations = visualizations->isChecked();
    const std::vector<RowData>& rows = filtered ? filtered_rows : all_rows;
    request.rows.reserve(rows.size());
    for (const RowData& row : rows) {
        ResultsExportRow exported;
        exported.image_id = QString("image_%1").arg(static_cast<qulonglong>(row.result_index + 1), 6, 10, QLatin1Char('0'));
        exported.values = row.sort_values;
        exported.reference = source.samples.at(row.result_index);
        for (int index = 0; index < request.columns.size(); ++index) {
            if (request.columns[index] == "split") {
                exported.values[index] = row.split;
            }
            if (request.columns[index] == "target") {
                const auto* classification = std::get_if<jocelin::result::cls::ClsResult>(&exported.reference.result);
                if (classification && !classification->target_class) {
                    exported.values[index] = QVariant{};
                }
            }
        }
        request.rows.push_back(std::move(exported));
    }
    ExportProgressDialog progress(tr("Exporting results…"), QString{}, 0, 0, this);
    progress.setWindowTitle(tr("Export Results"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
    progress.setCancelButton(nullptr);
    progress.setMinimumDuration(0);
    progress.setMinimumWidth(360);
    progress.setAutoClose(false);
    QFutureWatcher<QPair<QString, QString>> watcher;
    connect(&watcher, &QFutureWatcher<QPair<QString, QString>>::finished, &progress, &QDialog::accept);
    watcher.setFuture(QtConcurrent::run([request = std::move(request), directory]() -> QPair<QString, QString> {
        try {
            return {export_results_package(request, directory), {}};
        } catch (const std::exception& error) {
            return {{}, QString::fromUtf8(error.what())};
        } catch (...) {
            return {{}, QStringLiteral("Unexpected result export failure.")};
        }
    }));
    progress.exec();
    watcher.waitForFinished();
    const QPair<QString, QString> outcome = watcher.result();
    if (!outcome.second.isEmpty()) {
        QMessageBox::critical(this, tr("Export failed"), outcome.second);
        return;
    }
    const QString message = tr("Exported %1 image result(s) to %2.")
        .arg(static_cast<qulonglong>(rows.size())).arg(outcome.first);
    if (state_) {
        state_->setText(message);
    }
    QMessageBox::information(this, tr("Export complete"), message);
}

} // namespace studio
