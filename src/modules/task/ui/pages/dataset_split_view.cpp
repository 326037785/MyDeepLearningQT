#include "modules/task/ui/samples/sample_rows.h"
#include "modules/task/ui/pages/dataset_split_view.h"

#include "common/ui/ui_metrics.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/ui/samples/sample_browser.h"
#include "modules/task/ui/pages/task_page_ui.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace studio {

using task_page::metric_card;

namespace {
class AssignmentDelegate final : public QStyledItemDelegate {
public:
    explicit AssignmentDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&,
                          const QModelIndex&) const override {
        auto* field = new QComboBox(parent);
        field->setProperty("compact", true);
        field->addItem(DatasetSplitView::tr("Automatic"), "auto");
        field->addItem(DatasetSplitView::tr("Train"), "train");
        field->addItem(DatasetSplitView::tr("Validation"), "validation");
        field->addItem(DatasetSplitView::tr("Test"), "test");
        auto* delegate = const_cast<AssignmentDelegate*>(this);
        connect(field, qOverload<int>(&QComboBox::activated), delegate, [delegate, field] {
            Q_EMIT delegate->commitData(field);
            Q_EMIT delegate->closeEditor(field);
        });
        return field;
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        auto* field = static_cast<QComboBox*>(editor);
        field->setItemText(0, index.data(Qt::UserRole + 1).toString());
        field->setCurrentIndex(field->findData(index.data(Qt::UserRole)));
    }

    void setModelData(QWidget* editor, QAbstractItemModel* model,
                      const QModelIndex& index) const override {
        model->setData(index, static_cast<QComboBox*>(editor)->currentData(), Qt::UserRole);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        QStyledItemDelegate::paint(painter, option, index);
        QStyleOption arrow;
        arrow.rect = QRect(option.rect.right() - 16, option.rect.center().y() - 5, 10, 10);
        arrow.state = option.state;
        arrow.palette = option.palette;
        option.widget->style()->drawPrimitive(QStyle::PE_IndicatorArrowDown, &arrow, painter);
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        return QStyledItemDelegate::sizeHint(option, index) + QSize(22, 0);
    }
};
} // namespace

DatasetSplitView::DatasetSplitView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                             ThemeTokens::Space2, ThemeTokens::Space2);
    root->setSpacing(ThemeTokens::Space1);

    auto* metrics = new QGridLayout;
    metrics->setSpacing(ThemeTokens::Space2);
    metrics->addWidget(metric_card(tr("TRAIN"), train_value_, this), 0, 0);
    metrics->addWidget(metric_card(tr("VALIDATION"), validation_value_, this), 0, 1);
    metrics->addWidget(metric_card(tr("TEST"), test_value_, this), 0, 2);
    for (int column = 0; column < 3; ++column) metrics->setColumnStretch(column, 1);
    root->addLayout(metrics);

    auto* generator = new QFrame(this);
    generator->setProperty("sectionPanel", true);
    auto* generator_layout = new QHBoxLayout(generator);
    generator_layout->setContentsMargins(ThemeTokens::Space3, ThemeTokens::Space2,
                                         ThemeTokens::Space3, ThemeTokens::Space2);
    train_percent_ = new QSpinBox(generator);
    train_percent_->setObjectName("splitTrainPercent");
    validation_percent_ = new QSpinBox(generator);
    validation_percent_->setObjectName("splitValidationPercent");
    test_percent_ = new QSpinBox(generator);
    test_percent_->setObjectName("splitTestPercent");
    seed_ = new QSpinBox(generator);
    seed_->setObjectName("splitRandomSeed");
    for (auto* value : {train_percent_, validation_percent_, test_percent_}) {
        value->setRange(0, 100);
        value->setSuffix("%");
    }
    train_percent_->setValue(80);
    validation_percent_->setValue(20);
    test_percent_->setValue(0);
    seed_->setRange(0, 999999999);
    seed_->setValue(42);
    auto* apply = new QPushButton(tr("Apply smart split"), generator);
    apply->setObjectName("applySmartSplitButton");
    apply->setProperty("primary", true);
    auto* reset = new QPushButton(tr("Reset manual overrides"), generator);
    reset->setObjectName("resetSplitOverridesButton");
    reset->setProperty("compact", true);
    generator_layout->addWidget(new QLabel(tr("Train"), generator));
    generator_layout->addWidget(train_percent_);
    generator_layout->addWidget(new QLabel(tr("Validation"), generator));
    generator_layout->addWidget(validation_percent_);
    generator_layout->addWidget(new QLabel(tr("Test"), generator));
    generator_layout->addWidget(test_percent_);
    generator_layout->addWidget(new QLabel(tr("Seed"), generator));
    generator_layout->addWidget(seed_);
    generator_layout->addStretch();
    generator_layout->addWidget(reset);
    generator_layout->addWidget(apply);
    root->addWidget(generator);

    warning_ = new QLabel(this);
    warning_->setObjectName("splitAnnotationWarning");
    warning_->setProperty("inlineWarning", true);
    warning_->setWordWrap(true);
    root->addWidget(warning_);

    auto* content = new QSplitter(Qt::Horizontal, this);
    content->setObjectName("splitContentSplitter");
    auto* thumbnail_panel = new QFrame(content);
    thumbnail_panel->setProperty("sectionPanel", true);
    auto* thumbnail_layout = new QVBoxLayout(thumbnail_panel);
    thumbnail_layout->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space2,
                                         ThemeTokens::Space2, ThemeTokens::Space2);
    auto* thumbnail_title = new QLabel(tr("SAMPLES"), thumbnail_panel);
    thumbnail_title->setProperty("eyebrow", true);
    thumbnail_layout->addWidget(thumbnail_title);
    thumbnails_ = new SampleBrowser(thumbnail_panel);
    thumbnails_->setObjectName("splitThumbnailList");
    thumbnails_->setIconSize(QSize(72, 54));
    thumbnail_layout->addWidget(thumbnails_->filter());
    thumbnail_layout->addWidget(thumbnails_, 1);

    table_ = new QTableWidget(content);
    table_->setObjectName("taskSplitTable");
    table_->setColumnCount(5);
    table_->setItemDelegateForColumn(3, new AssignmentDelegate(table_));
    connect(table_, &QTableWidget::cellClicked, this, [this](int row, int column) {
        if (column == 3) {
            table_->editItem(table_->item(row, column));
            if (auto* field = qobject_cast<QComboBox*>(table_->focusWidget())) {
                field->showPopup();
            }
        }
    });
    connect(table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (rebuilding_ || !service_ || item->column() != 3) {
            return;
        }
        const std::string id = table_->item(item->row(), 0)->data(Qt::UserRole).toString().toStdString();
        const QString value = item->data(Qt::UserRole).toString();
        if (value == "auto") {
            std::vector<std::string> scope = visible_sample_ids();
            if (scope.empty()) {
                scope.push_back(id);
            }
            service_->restore_automatic_split(id, scope);
        } else {
            service_->set_sample_split(id, value.toStdString());
        }
        refresh_assignments();
        if (changed) {
            changed();
        }
    });
    table_->setHorizontalHeaderLabels(
        {tr("Sample"), tr("Images"), tr("Annotation"), tr("Assignment"), tr("Source")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    table_->verticalHeader()->hide();
    table_->setAlternatingRowColors(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    content->addWidget(thumbnail_panel);
    content->addWidget(table_);
    content->setCollapsible(0, false);
    content->setStretchFactor(0, 0);
    content->setStretchFactor(1, 1);
    content->setSizes({240, 900});
    root->addWidget(content, 1);
    connect(apply, &QPushButton::clicked, this, [this] { apply_smart_split(); });
    connect(reset, &QPushButton::clicked, this, [this] {
        if (!service_) return;
        const std::vector<std::string> scope = visible_sample_ids();
        if (scope.empty()) {
            if (status) status(tr("No visible samples to reset."));
            return;
        }
        const auto settings = service_->binding().split_settings;
        service_->assign_reproducible_split(
            settings.train_percent, settings.validation_percent,
            settings.test_percent, settings.seed, true, scope);
        refresh_assignments();
        if (changed) changed();
        if (status) status(
            tr("Manual split overrides were reset for %1 visible sample(s) and the smart split was recalculated.")
                .arg(static_cast<qulonglong>(scope.size())));
    });
    thumbnails_->visibility_changed = [this] {
        const QSignalBlocker blocker(table_);
        table_->clearSelection();
        for (int row = 0; row < table_->rowCount(); ++row) {
            table_->setRowHidden(row, thumbnails_->isRowHidden(row));
        }
        if (thumbnails_->currentRow() >= 0) {
            table_->selectRow(thumbnails_->currentRow());
        } else {
            table_->setCurrentCell(-1, -1);
        }
    };
    thumbnails_->current_requested = [this](int row, const QString&) {
        if (row >= 0 && row < table_->rowCount()) table_->selectRow(row);
        return true;
    };
    connect(table_, &QTableWidget::currentCellChanged, this,
            [this](int row, int, int, int) {
        if (row >= 0 && row < thumbnails_->count())
            thumbnails_->set_current_source_index(row);
    });
    thumbnails_->split_requested = [this](const std::vector<std::string>& ids,
                                           const std::string& value) {
        if (!service_) return;
        for (const auto& id : ids) service_->set_sample_split(id, value);
        refresh_assignments();
        if (changed) changed();
    };
    UiMetrics::apply_semantic_metrics(this);
}

void DatasetSplitView::set_service(TaskWorkspaceService* service) {
    service_ = service;
    thumbnails_->bind_filter(service, filter_state);
    refresh_assignments(false);
}

void DatasetSplitView::refresh() {
    if (service_) {
        service_->refresh_quality();
    }
    refresh_assignments(false);
}

void DatasetSplitView::refresh_assignments(bool split_only) {
    rebuilding_ = true;
    const QSignalBlocker blocker(table_);
    std::vector<SampleBrowserEntry> browser_entries;
    if (!service_) {
        table_->setRowCount(0);
        thumbnails_->set_entries(browser_entries);
        rebuilding_ = false;
        refresh_stats();
        return;
    }
    thumbnails_->filter()->refresh_classes();
    const auto split_settings = service_->binding().split_settings;
    train_percent_->setValue(split_settings.train_percent);
    validation_percent_->setValue(split_settings.validation_percent);
    test_percent_->setValue(split_settings.test_percent);
    seed_->setValue(static_cast<int>(split_settings.seed));
    const auto& samples = service_->binding().samples;
    QStringList selected_ids;
    int malformed = 0;
    for (const auto& sample : samples) {
        if (!sample.selected) continue;
        selected_ids.append(QString::fromStdString(sample.sample_id));
        if (sample.split == "train" || sample.split == "validation") {
            malformed += sample.quality_issues.empty() ? 0 : 1;
        }
    }
    const QPersistentModelIndex anchor = reconcile_sample_rows(table_, selected_ids, Qt::UserRole);
    int row = 0;
    for (int sample_index = 0;
         sample_index < static_cast<int>(samples.size());
         ++sample_index) {
        const auto& sample = samples[static_cast<size_t>(sample_index)];
        if (!sample.selected) continue;
        const QString display_name = image_display_name(sample_index, sample);
        const QString annotation_text = annotation_label(sample);
        const QString tooltip = split_only && table_->item(row, 0)
            ? table_->item(row, 0)->toolTip()
            : sample_image_tooltip(display_name, sample, annotation_text);
        SampleBrowserEntry browser_entry;
        browser_entry.sample_id = sample.sample_id;
        browser_entry.image_path = sample.image_paths.empty()
            ? QString{}
            : QString::fromStdString(sample.image_paths.front());
        browser_entry.display_name = display_name;
        browser_entry.annotation_state = annotation_text;
        browser_entry.split_state = split_label(normalized_split(sample.split));
        browser_entry.tooltip = tooltip;
        browser_entry.source_index = row;
        browser_entries.push_back(std::move(browser_entry));
        const auto cell = [this, row](int column, const QString& text) {
            QTableWidgetItem* item = table_->item(row, column);
            if (!item) {
                item = new QTableWidgetItem;
                if (column != 3) {
                    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                }
                table_->setItem(row, column, item);
            }
            item->setText(text);
            return item;
        };
        QTableWidgetItem* id = cell(0, display_name);
        id->setData(Qt::UserRole, selected_ids[row]);
        id->setToolTip(tooltip);
        cell(1, QString::number(sample.image_paths.size()))->setToolTip(tooltip);
        cell(2, annotation_text);
        const std::string split = normalized_split(sample.split);
        const QString label = split_label(split);
        const QString automatic = tr("Automatic · %1").arg(label);
        QTableWidgetItem* assignment = cell(3, sample.split_manual ? label : automatic);
        assignment->setData(Qt::UserRole, sample.split_manual
            ? QString::fromStdString(split == "unassigned" ? "test" : split) : QStringLiteral("auto"));
        assignment->setData(Qt::UserRole + 1, automatic);
        cell(4, sample.split_manual ? tr("Manual") : tr("Automatic"));
        ++row;
    }
    thumbnails_->set_entries(browser_entries);
    restore_sample_anchor(table_, anchor);
    warning_->setVisible(malformed > 0);
    warning_->setText(
        tr("%1 sample(s) have quality issues that must be fixed or deselected before training.")
            .arg(malformed));
    rebuilding_ = false;
    refresh_stats();
}

void DatasetSplitView::refresh_stats() {
    const auto stats = service_ ? service_->split_stats() : TaskSplitStats{};
    train_value_->setText(QString::number(stats.train));
    validation_value_->setText(
        stats.derived_validation > 0
            ? tr("%1 (+%2 derived/shared)")
                  .arg(stats.validation)
                  .arg(stats.derived_validation)
            : QString::number(stats.validation));
    validation_value_->setToolTip(
        stats.derived_validation > 0
            ? tr("No validation split was explicitly assigned. %1 training sample(s) will also be evaluated as a deterministic derived validation set.")
                  .arg(stats.shared_validation)
            : tr("Explicit validation assignments"));
    test_value_->setText(QString::number(stats.test));
}

std::vector<std::string> DatasetSplitView::visible_sample_ids() const {
    std::vector<std::string> ids;
    if (!table_) {
        return ids;
    }
    for (int row = 0; row < table_->rowCount(); ++row) {
        if (table_->isRowHidden(row)) {
            continue;
        }
        const QTableWidgetItem* item = table_->item(row, 0);
        if (!item) {
            continue;
        }
        const QString id = item->data(Qt::UserRole).toString();
        if (!id.isEmpty()) {
            ids.push_back(id.toStdString());
        }
    }
    return ids;
}

void DatasetSplitView::apply_smart_split() {
    if (!service_) return;
    try {
        const std::vector<std::string> scope = visible_sample_ids();
        if (scope.empty()) {
            if (status) status(tr("No visible samples to split."));
            return;
        }
        const int seed = static_cast<int>(seed_->value());
        service_->assign_reproducible_split(
            train_percent_->value(), validation_percent_->value(),
            test_percent_->value(), static_cast<std::uint32_t>(seed), false, scope);
        refresh_assignments();
        if (changed) changed();
        if (status) status(
            tr("Smart split applied to %1 visible sample(s) with seed %2; manual overrides were preserved.")
                .arg(static_cast<qulonglong>(scope.size())).arg(seed));
    } catch (const std::exception& error) {
        QMessageBox::warning(this, tr("Cannot apply split"), QString::fromUtf8(error.what()));
    }
}

} // namespace studio
