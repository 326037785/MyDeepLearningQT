#include "modules/task/ui/pages/results_workspace.h"

#include "common/ui/ui_metrics.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/ui/pages/task_page_ui.h"
#include "modules/task/ui/results/result_metrics_view.h"

#include <metric/od/od_metric.h>

#include <QAbstractItemView>
#include <QComboBox>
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
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace studio {

using task_page::metric_card;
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

QString unique_destination(const QDir& directory, const QString& file_name) {
    const QFileInfo info(file_name);
    QString destination = directory.filePath(info.fileName());
    for (int suffix = 2; QFileInfo::exists(destination); ++suffix) {
        destination = directory.filePath(
            info.completeBaseName() + "-" + QString::number(suffix) +
            (info.suffix().isEmpty() ? QString{} : "." + info.suffix()));
    }
    return destination;
}

QString result_image_path(const ResultReference& reference) {
    return std::visit([](const auto& value) {
        return QString::fromStdString(value.image_path);
    }, reference.result);
}

} // namespace

ResultsWorkspace::ResultsWorkspace(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                             ThemeTokens::Space2, ThemeTokens::Space2);
    root->setSpacing(ThemeTokens::Space1);

    auto* top = new QHBoxLayout;
    top->setSpacing(ThemeTokens::Space1);
    top->addWidget(new QLabel(tr("Model"), this));
    model_combo_ = new QComboBox(this);
    model_combo_->setObjectName("resultsModelSelector");
    model_combo_->setMinimumContentsLength(14);
    model_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    model_combo_->setMaximumWidth(320);
    top->addWidget(model_combo_);
    top->addWidget(new QLabel(tr("Weight"), this));
    weight_combo_ = new QComboBox(this);
    weight_combo_->setObjectName("resultsWeightBranch");
    weight_combo_->setMinimumContentsLength(14);
    weight_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    weight_combo_->setMaximumWidth(280);
    top->addWidget(weight_combo_);
    top->addStretch();
    open_folder_ = new QPushButton(tr("Open folder"), this);
    open_folder_->setObjectName("openTaskResultsFolderButton");
    open_folder_->setProperty("compact", true);
    open_folder_->setToolTip(tr("Open the persisted result directory"));
    top->addWidget(open_folder_);
    export_button_ = new QPushButton(tr("Export"), this);
    export_button_->setObjectName("exportTaskResultsButton");
    export_button_->setProperty("accentSecondary", true);
    export_button_->setToolTip(tr("Export the selected persisted result"));
    top->addWidget(export_button_);
    root->addLayout(top);

    content_ = new QWidget(this);
    content_->setObjectName("taskResultsContent");
    auto* content_layout = new QVBoxLayout(content_);
    content_layout->setContentsMargins(0, 0, 0, 0);
    content_layout->setSpacing(ThemeTokens::Space1);

    performance_panel_ = new QFrame(content_);
    performance_panel_->setObjectName("taskResultsPerformance");
    performance_panel_->setProperty("sectionPanel", true);
    auto* performance_layout = new QVBoxLayout(performance_panel_);
    performance_layout->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                                           ThemeTokens::Space2, ThemeTokens::Space2);
    performance_layout->setSpacing(ThemeTokens::Space1);
    auto* performance_header = new QHBoxLayout;
    auto* performance_title = new QLabel(tr("PERFORMANCE"), performance_panel_);
    performance_title->setProperty("eyebrow", true);
    performance_header->addWidget(performance_title);
    performance_header->addStretch();
    performance_header->addWidget(new QLabel(tr("Scope"), performance_panel_));
    performance_scope_ = new QComboBox(performance_panel_);
    performance_scope_->setObjectName("resultsPerformanceScope");
    performance_scope_->addItem(tr("All"), QStringLiteral("all"));
    performance_scope_->addItem(tr("Train"), QStringLiteral("train"));
    performance_scope_->addItem(tr("Validation"), QStringLiteral("validation"));
    performance_scope_->addItem(tr("Test"), QStringLiteral("test"));
    performance_header->addWidget(performance_scope_);
    performance_layout->addLayout(performance_header);
    performance_layout_ = new QGridLayout;
    performance_layout_->setHorizontalSpacing(ThemeTokens::Space2);
    performance_layout_->setVerticalSpacing(ThemeTokens::Space1);
    performance_layout->addLayout(performance_layout_);
    content_layout->addWidget(performance_panel_);

    auto* samples_header = new QHBoxLayout;
    auto* samples_title = new QLabel(tr("SAMPLE RESULTS"), content_);
    samples_title->setProperty("eyebrow", true);
    samples_header->addWidget(samples_title);
    samples_header->addStretch();
    state_ = new QLabel(content_);
    state_->setObjectName("taskResultsState");
    state_->setProperty("meta", true);
    samples_header->addWidget(state_);
    content_layout->addLayout(samples_header);

    auto* filters = new QHBoxLayout;
    filters->setSpacing(ThemeTokens::Space1);
    sample_filter_ = new SampleFilter(content_);
    sample_filter_->setObjectName("resultsSampleFilter");
    sample_filter_->setMaximumWidth(360);
    filters->addWidget(sample_filter_);
    metric_filter_ = new QComboBox(content_);
    metric_filter_->setObjectName("resultsMetricFilter");
    metric_filter_->setEnabled(false);
    filters->addWidget(metric_filter_);
    metric_condition_ = new QComboBox(content_);
    metric_condition_->setObjectName("resultsMetricCondition");
    metric_condition_->addItem(tr("≥"), 0);
    metric_condition_->addItem(tr("≤"), 1);
    metric_condition_->setEnabled(false);
    filters->addWidget(metric_condition_);
    metric_value_ = new QDoubleSpinBox(content_);
    metric_value_->setObjectName("resultsMetricValue");
    metric_value_->setDecimals(4);
    metric_value_->setRange(-1000000.0, 1000000.0);
    metric_value_->setSingleStep(0.1);
    metric_value_->setKeyboardTracking(false);
    metric_value_->setEnabled(false);
    filters->addWidget(metric_value_);
    filters->addStretch();
    content_layout->addLayout(filters);

    table_ = new QTableWidget(content_);
    table_->setObjectName("taskResultsTable");
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->verticalHeader()->hide();
    table_->setSortingEnabled(false);
    table_->setAlternatingRowColors(true);
    table_->horizontalHeader()->setMinimumSectionSize(72);
    table_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    table_->horizontalHeader()->setSortIndicatorShown(true);
    table_->horizontalHeader()->setSectionsClickable(true);
    content_layout->addWidget(table_, 1);
    root->addWidget(content_, 1);

    empty_state_ = new QFrame(this);
    empty_state_->setObjectName("taskResultsEmptyState");
    empty_state_->setProperty("emptyState", true);
    empty_state_->setMaximumHeight(44);
    auto* empty_layout = new QHBoxLayout(empty_state_);
    empty_layout->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                                     ThemeTokens::Space2, ThemeTokens::Space1);
    auto* empty_copy = new QLabel(
        tr("No persisted result for this model and weight format."), empty_state_);
    empty_copy->setProperty("meta", true);
    empty_layout->addWidget(empty_copy);
    empty_layout->addStretch();
    empty_state_->hide();
    root->addWidget(empty_state_);

    empty_filler_ = new QWidget(this);
    empty_filler_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    empty_filler_->hide();
    root->addWidget(empty_filler_, 1);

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
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (!open_annotation_requested || row < 0 ||
            row >= static_cast<int>(rows_.size())) {
            return;
        }
        const QString sample_id = rows_[static_cast<size_t>(row)].sample_id;
        if (sample_id.isEmpty()) {
            return;
        }
        QStringList working_set;
        QSet<QString> seen;
        for (const RowData& data : rows_) {
            if (!data.sample_id.isEmpty() && !seen.contains(data.sample_id)) {
                seen.insert(data.sample_id);
                working_set.push_back(data.sample_id);
            }
        }
        open_annotation_requested(sample_id, working_set);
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
                  {"recall", tr("Recall")}, {"f1", tr("F1")}};
    } else if (task == "od") {
        fields = {{"precision", tr("Precision")}, {"recall", tr("Recall")},
                  {"f1", tr("F1")}, {"mean_matched_iou", tr("Mean matched IoU")},
                  {"true_positives", tr("True positives")}, {"false_positives", tr("False positives")},
                  {"false_negatives", tr("False negatives")},
                  {"false_positives_per_negative_image", tr("FP / negative image")}};
    }
    if (!fields.isEmpty()) {
        fields.append({"result_count", tr("Images")});
        fields.append({"mean_time_ms", tr("Mean time (ms)")});
    }
    const int columns = task == "od" ? 5 : 6;
    for (int index = 0; index < fields.size(); ++index) {
        QLabel* value = nullptr;
        QWidget* card = metric_card(fields[index].second, value, performance_panel_);
        const int row = index / columns;
        const int column = index % columns;
        performance_layout_->addWidget(card, row, column);
        performance_cards_.push_back({fields[index].first, value});
    }
    for (int column = 0; column < 6; ++column) {
        performance_layout_->setColumnStretch(column, column < columns ? 1 : 0);
    }
    rebuilding_ = false;
}

void ResultsWorkspace::configure_table(const QString& task) {
    if (!table_) {
        return;
    }
    rebuilding_ = true;
    columns_.clear();
    if (task == "cls") {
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
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    if (columns_.size() > 1) {
        table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
        table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
        table_->setColumnWidth(0, 200);
        table_->setColumnWidth(1, 110);
    }
    if (sort_column_ >= columns_.size()) {
        sort_column_ = -1;
        sort_descending_ = false;
    }
    rebuilding_ = false;
}

std::optional<QSet<QString>> ResultsWorkspace::performance_scope_samples() const {
    if (!service_ || !performance_scope_) {
        return std::nullopt;
    }
    const QString scope = performance_scope_->currentData().toString();
    if (scope == "all" || scope.isEmpty()) {
        return std::nullopt;
    }
    QSet<QString> ids;
    for (const TaskSampleBinding& sample : service_->binding().samples) {
        const std::string split = normalized_split(sample.split);
        const QString effective = QString::fromStdString(split == "unassigned" ? "test" : split);
        if (effective == scope) {
            ids.insert(QString::fromStdString(sample.sample_id));
        }
    }
    return ids;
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
    const QString task = QString::fromStdString(service_->task().task);
    const std::optional<QSet<QString>> scope = performance_scope_samples();
    const QSet<QString>* filter = scope.has_value() ? &*scope : nullptr;
    std::size_t result_count = 0;
    std::size_t timed_count = 0;
    double total_time_ms = 0.0;
    for (const ResultReference& reference : result_set->samples) {
        if (filter && !filter->contains(QString::fromStdString(reference.source_sample_id))) {
            continue;
        }
        ++result_count;
        if (reference.inference_time_ms) {
            total_time_ms += *reference.inference_time_ms;
            ++timed_count;
        }
    }
    set_performance_value("result_count", QString::number(static_cast<qulonglong>(result_count)));
    if (timed_count > 0) {
        set_performance_value("mean_time_ms", QString::number(total_time_ms / timed_count, 'f', 2));
    }
    if (task == "cls") {
        const auto metrics = service_->classification_metrics(*result_set, filter);
        if (!metrics.available) {
            return;
        }
        set_performance_value("accuracy", metric_text(true, metrics.accuracy));
        set_performance_value("precision", metric_text(true, metrics.precision));
        set_performance_value("recall", metric_text(true, metrics.recall));
        set_performance_value("f1", metric_text(true, metrics.f1));
    } else if (task == "sg") {
        const auto metrics = service_->segmentation_metrics(*result_set, filter);
        if (!metrics.available) {
            return;
        }
        set_performance_value("mean_iou", metric_text(true, metrics.mean_iou));
        set_performance_value("precision", metric_text(true, metrics.precision));
        set_performance_value("recall", metric_text(true, metrics.recall));
        set_performance_value("f1", metric_text(true, metrics.f1));
    } else if (task == "od") {
        const auto metrics = service_->detection_metrics(*result_set, filter);
        if (!metrics.available()) {
            return;
        }
        const auto overall = metrics.overall();
        set_performance_value("true_positives", QString::number(static_cast<qulonglong>(overall.tp)));
        set_performance_value("false_positives", QString::number(static_cast<qulonglong>(overall.fp)));
        set_performance_value("false_negatives", QString::number(static_cast<qulonglong>(overall.fn)));
        set_performance_value("precision", metric_text(overall.precision()));
        set_performance_value("recall", metric_text(overall.recall()));
        set_performance_value("f1", metric_text(overall.f1()));
        set_performance_value("mean_matched_iou", metric_text(overall.mean_matched_iou()));
        set_performance_value(
            "false_positives_per_negative_image",
            metric_text(metrics.false_positives_per_negative_image()));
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
    rows_.clear();
    if (!result_set) {
        table_->setRowCount(0);
        state_->clear();
        return;
    }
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
    const bool filter_active = filter_column >= 0 && filter_column < columns_.size();
    const bool filter_less_equal = metric_condition_->currentIndex() == 1;
    const double filter_threshold = metric_value_->value();
    int order = 0;
    for (const ResultReference& reference : result_set->samples) {
        const QString sample_id = QString::fromStdString(reference.source_sample_id);
        const TaskSampleBinding* sample = samples_by_id.value(sample_id, nullptr);
        const int source_index = sample_indices.value(sample_id, -1);
        if (sample_filter_ && sample_filter_->active()) {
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
        row.sample_id = sample_id;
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
                row.sort_values.push_back(static_cast<double>(*value));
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
        if (task == "cls") {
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
            add_number(value->mean_confidence, QString::number(value->mean_confidence, 'f', 4));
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
                const auto scope = jocelin::metric::od::aggregate(
                    {*value->evaluation},
                    static_cast<int>(value->evaluation->per_class.size()));
                const auto overall = scope.overall();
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
        rows_.push_back(std::move(row));
    }
    sort_rows();
    table_->setUpdatesEnabled(false);
    table_->clearContents();
    table_->setRowCount(static_cast<int>(rows_.size()));
    for (int row = 0; row < static_cast<int>(rows_.size()); ++row) {
        const RowData& data = rows_[static_cast<size_t>(row)];
        for (int column = 0; column < columns_.size(); ++column) {
            auto* item = new QTableWidgetItem(data.cells.value(column));
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            if (columns_[column].numeric) {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            if (column == 0 && !data.tooltip.isEmpty()) {
                item->setToolTip(data.tooltip);
            }
            table_->setItem(row, column, item);
        }
    }
    table_->setUpdatesEnabled(true);
    if (rows_.empty()) {
        state_->setText(tr("No matching sample results."));
    } else {
        state_->setText(tr("%1 result(s)").arg(rows_.size()));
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
    refresh_performance();
    refresh_table();
}

void ResultsWorkspace::export_results() {
    const auto* result_set = selected_result_set();
    if (!result_set) {
        return;
    }
    const QString selected = QFileDialog::getExistingDirectory(
        this, tr("Export selected result"));
    if (selected.isEmpty()) {
        return;
    }
    const QDir destination(selected);
    std::set<QString> sources;
    const QString manifest =
        QDir(QString::fromStdString(result_set->result_directory)).filePath("result.json");
    if (QFileInfo(manifest).isFile()) {
        sources.insert(manifest);
    }
    for (const auto& result : result_set->samples) {
        std::visit([&](const auto& task_result) {
            std::vector<std::string> paths;
            using Result = std::decay_t<decltype(task_result)>;
            if constexpr (!std::is_same_v<Result, jocelin::result::od::OdResult>) {
                paths.push_back(task_result.metadata_path);
            }
            if constexpr (std::is_same_v<Result, jocelin::result::sg::SgResult>) {
                paths.push_back(task_result.mask_path);
                paths.push_back(task_result.visualization_path);
            } else if constexpr (std::is_same_v<Result, jocelin::result::cls::ClsResult>) {
                paths.push_back(task_result.heatmap_path);
            }
            for (const auto& source : paths) {
                const QString path = QString::fromStdString(source);
                if (QFileInfo(path).isFile()) {
                    sources.insert(path);
                }
            }
        }, result.result);
    }
    int copied = 0;
    for (const auto& path : sources) {
        copied += QFile::copy(path, unique_destination(destination, path)) ? 1 : 0;
    }
    if (state_) {
        state_->setText(tr("Exported %1 file(s) to %2.").arg(copied).arg(selected));
    }
}

} // namespace studio
