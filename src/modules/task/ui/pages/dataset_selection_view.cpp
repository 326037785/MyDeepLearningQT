#include "modules/task/ui/pages/dataset_selection_view.h"

#include "common/ui/icon_provider.h"
#include "common/ui/image_preview.h"
#include "common/ui/ui_metrics.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/integration/exchange/annotation_exchange.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/ui/pages/task_page_ui.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFutureWatcher>
#include <QProgressDialog>
#include <QtConcurrentRun>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QStringList>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace studio {

using task_page::helper_label;
using task_page::metric_card;

DatasetSelectionView::DatasetSelectionView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                             ThemeTokens::Space2, ThemeTokens::Space2);
    root->setSpacing(ThemeTokens::Space1);

    auto* exchange = new QFrame(this);
    exchange->setObjectName("taskAnnotationExchange");
    exchange->setProperty("sectionPanel", true);
    auto* exchange_layout = new QHBoxLayout(exchange);
    exchange_layout->setContentsMargins(
        ThemeTokens::Space2, ThemeTokens::Space1,
        ThemeTokens::Space2, ThemeTokens::Space1);
    exchange_layout->setSpacing(ThemeTokens::Space1);

    auto* open_dataset = new QPushButton(tr("Dataset…"), exchange);
    open_dataset->setObjectName("taskOpenDatasetButton");
    open_dataset->setProperty("compact", true);
    open_dataset->setToolTip(tr("Open the connected source Dataset"));
    annotation_exchange_ = new QWidget(exchange);
    QHBoxLayout* annotation_layout = new QHBoxLayout(annotation_exchange_);
    annotation_layout->setContentsMargins(ThemeTokens::Space2, 0, 0, 0);
    annotation_layout->setSpacing(ThemeTokens::Space1);
    QLabel* exchange_label = new QLabel(tr("Annotations"), annotation_exchange_);
    exchange_label->setProperty("eyebrow", true);
    QPushButton* import_annotations = new QPushButton(tr("Import…"), annotation_exchange_);
    import_annotations->setObjectName("taskAnnotationImportButton");
    import_annotations->setProperty("compact", true);
    import_annotations->setToolTip(
        tr("Import Native (Studio or images/masks) or LabelMe segmentation."));
    QComboBox* export_format = new QComboBox(annotation_exchange_);
    export_format->setObjectName("taskAnnotationExportFormat");
    export_format->setToolTip(tr("Annotation export format"));
    export_format->addItem(
        tr("Studio bundle"),
        static_cast<int>(AnnotationExchangeFormat::StudioNative));
    QPushButton* export_annotations = new QPushButton(tr("Export…"), annotation_exchange_);
    export_annotations->setObjectName("taskAnnotationExportButton");
    export_annotations->setProperty("compact", true);
    exchange_layout->addWidget(open_dataset);
    annotation_layout->addWidget(exchange_label);
    annotation_layout->addWidget(import_annotations);
    annotation_layout->addWidget(export_format);
    annotation_layout->addWidget(export_annotations);
    exchange_layout->addWidget(annotation_exchange_);
    exchange_layout->addStretch();
    root->addWidget(exchange);

    auto* metrics = new QGridLayout;
    metrics->setSpacing(ThemeTokens::Space2);
    metrics->addWidget(metric_card(tr("SAMPLES"), sample_value_, this), 0, 0);
    metrics->addWidget(metric_card(tr("IMAGES"), image_value_, this), 0, 1);
    metrics->addWidget(metric_card(tr("SELECTED"), selected_value_, this), 0, 2);
    metrics->addWidget(metric_card(tr("NEEDS REVIEW"), quality_value_, this), 0, 3);
    for (int column = 0; column < 4; ++column) metrics->setColumnStretch(column, 1);
    root->addLayout(metrics);

    issue_banner_ = helper_label({}, this);
    issue_banner_->setObjectName("taskDataIssueBanner");
    issue_banner_->setProperty("inlineWarning", true);
    issue_banner_->hide();
    root->addWidget(issue_banner_);

    QSplitter* content = new QSplitter(Qt::Horizontal, this);
    content->setObjectName("taskDataContentSplitter");
    QFrame* sample_panel = new QFrame(content);
    sample_panel->setProperty("sectionPanel", true);
    QVBoxLayout* sample_layout = new QVBoxLayout(sample_panel);
    sample_layout->setContentsMargins(
        ThemeTokens::Space2, ThemeTokens::Space2,
        ThemeTokens::Space2, ThemeTokens::Space2);
    sample_layout->setSpacing(ThemeTokens::Space1);

    search_ = new QLineEdit(sample_panel);
    search_->setObjectName("taskDataSearch");
    search_->setPlaceholderText(tr("Search samples..."));
    search_->setToolTip(tr("Search sample id, filename, split, or issue"));
    filter_ = new QComboBox(sample_panel);
    filter_->setObjectName("taskDataFilter");
    filter_->addItem(tr("All samples"), "all");
    filter_->addItem(tr("Selected"), "selected");
    filter_->addItem(tr("Annotated"), "annotated");
    filter_->addItem(tr("Needs review"), "issues");
    sample_layout->addWidget(search_);
    sample_layout->addWidget(filter_);

    table_ = new QTableWidget(sample_panel);
    table_->setObjectName("taskDataTable");
    table_->setColumnCount(6);
    table_->setHorizontalHeaderLabels(
        {tr("Use"), tr("Sample"), tr("Images"), tr("Split"), tr("Annotation"), tr("Issues")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    table_->horizontalHeader()->hide();
    table_->verticalHeader()->hide();
    table_->setAlternatingRowColors(true);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setShowGrid(false);
    install_thumbnails(table_, 1, Qt::UserRole + 1);
    table_->setIconSize(QSize(72, 54));
    for (int column = 2; column < table_->columnCount(); ++column) {
        table_->setColumnHidden(column, true);
    }
    sample_layout->addWidget(table_, 1);

    QFrame* preview_panel = new QFrame(content);
    preview_panel->setProperty("sectionPanel", true);
    QVBoxLayout* preview_layout = new QVBoxLayout(preview_panel);
    preview_layout->setContentsMargins(
        ThemeTokens::Space2, ThemeTokens::Space2,
        ThemeTokens::Space2, ThemeTokens::Space2);
    preview_layout->setSpacing(ThemeTokens::Space1);
    preview_ = new QLabel(tr("Select a sample"), preview_panel);
    display_ = new ImagePreview(preview_);
    preview_->setObjectName("taskDataPreview");
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumSize(200, 150);
    preview_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    preview_->setProperty("imagePreview", true);
    preview_layout->addWidget(preview_, 1);

    QHBoxLayout* image_navigation = new QHBoxLayout;
    previous_image_ = new QToolButton(preview_panel);
    previous_image_->setObjectName("taskDataPreviousImage");
    IconProvider::configure(previous_image_, "previous", tr("Previous image"), 16);
    previous_image_->setEnabled(false);
    preview_position_ = new QLabel(tr("0 / 0"), preview_panel);
    preview_position_->setObjectName("taskDataImagePosition");
    preview_position_->setAlignment(Qt::AlignCenter);
    next_image_ = new QToolButton(preview_panel);
    next_image_->setObjectName("taskDataNextImage");
    IconProvider::configure(next_image_, "next", tr("Next image"), 16);
    next_image_->setEnabled(false);
    image_navigation->addStretch();
    image_navigation->addWidget(previous_image_);
    image_navigation->addWidget(preview_position_);
    image_navigation->addWidget(next_image_);
    image_navigation->addStretch();
    preview_layout->addLayout(image_navigation);
    preview_filename_ = new QLabel(preview_panel);
    preview_filename_->setObjectName("taskDataImageFilename");
    preview_filename_->setAlignment(Qt::AlignCenter);
    preview_filename_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    preview_layout->addWidget(preview_filename_);

    content->addWidget(sample_panel);
    content->addWidget(preview_panel);
    content->setCollapsible(0, false);
    content->setCollapsible(1, false);
    content->setStretchFactor(0, 0);
    content->setStretchFactor(1, 1);
    content->setSizes({300, 700});
    root->addWidget(content, 1);

    connect(search_, &QLineEdit::textChanged, this, [this] { apply_filter(); });
    connect(filter_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this] { apply_filter(); });
    connect(table_, &QTableWidget::currentCellChanged, this,
            [this](int row, int, int previous_row, int) {
        if (!rebuilding_ && row != previous_row) {
            preview_image_index_ = 0;
            refresh_bucket_preview();
        }
    });
    connect(previous_image_, &QToolButton::clicked, this, [this] {
        if (preview_image_index_ > 0) {
            --preview_image_index_;
            refresh_bucket_preview();
        }
    });
    connect(next_image_, &QToolButton::clicked, this, [this] {
        ++preview_image_index_;
        refresh_bucket_preview();
    });
    connect(open_dataset, &QPushButton::clicked, this, [this] {
        if (service_ && open_dataset_requested)
            open_dataset_requested(service_->source_node_id());
    });
    connect(
        import_annotations, &QPushButton::clicked,
        this, [this] {
            if (!service_) return;
            if (service_->task().task != "sg") {
                QMessageBox::warning(this, tr("Import"), tr("Annotation import requires a segmentation task."));
                return;
            }
            QDialog options(this);
            options.setWindowTitle(tr("Import annotations"));
            QVBoxLayout layout(&options);
            layout.addWidget(new QLabel(tr("Source format"), &options));
            QComboBox formats(&options);
            formats.addItems({"Native", "LabelMe"});
            layout.addWidget(&formats);
            QCheckBox only(tr("Annotation only"), &options);
            only.setToolTip(tr("Replace matching annotations only. Keep the current images and unmatched annotations."));
            layout.addWidget(&only);
            QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &options);
            layout.addWidget(&buttons);
            connect(&buttons, &QDialogButtonBox::accepted, &options, &QDialog::accept);
            connect(&buttons, &QDialogButtonBox::rejected, &options, &QDialog::reject);
            if (options.exec() != QDialog::Accepted) { return; }
            const QString format = formats.currentText();
            const QString source = QFileDialog::getExistingDirectory(
                this, tr("Select annotation package"));
            if (source.isEmpty()) return;
            try {
                if (only.isChecked()) {
                    const AnnotationExchangeFormat codec = format == "LabelMe"
                        ? AnnotationExchangeFormat::LabelMe : AnnotationExchangeFormat::StudioNative;
                    QProgressDialog progress(tr("Matching annotations…"), tr("Cancel"), 0, 0, this);
                    progress.setWindowModality(Qt::ApplicationModal);
                    progress.setMinimumDuration(0);
                    struct ReadResult {
                        TaskDatasetBinding updates;
                        QString error;
                    };
                    QFutureWatcher<ReadResult> watcher;
                    connect(&watcher, &QFutureWatcher<ReadResult>::finished, &progress, &QDialog::accept);
                    TaskWorkspaceService* owner = service_;
                    const int node = owner->node_id();
                    const int total = static_cast<int>(owner->binding().samples.size());
                    // The reader needs identities and paths only, never the existing pixel runs.
                    TaskDatasetBinding inventory;
                    inventory.classes = owner->binding().classes;
                    inventory.samples.reserve(total);
                    for (const TaskSampleBinding& sample : owner->binding().samples) {
                        TaskSampleBinding& input = inventory.samples.emplace_back();
                        input.sample_id = sample.sample_id;
                        input.image_paths = sample.image_paths;
                    }
                    watcher.setFuture(QtConcurrent::run([source, codec, data = std::move(inventory)]() -> ReadResult {
                        try {
                            return {AnnotationExchange::annotations_only(source, codec, data), {}};
                        } catch (const std::exception& error) {
                            return {{}, QString::fromUtf8(error.what())};
                        }
                    }));
                    if (progress.exec() != QDialog::Accepted || service_ != owner || !service_ ||
                        service_->node_id() != node) { return; }
                    ReadResult result = watcher.result();
                    if (!result.error.isEmpty()) { throw std::runtime_error(result.error.toStdString()); }
                    const int matched = service_->apply_annotation_updates(std::move(result.updates));
                    if (matched > 0) {
                        refresh();
                        if (changed) { changed(); }
                    }
                    QMessageBox::information(this, tr("Annotations imported"),
                        tr("%1 updated · %2 skipped").arg(matched).arg(total - matched));
                    return;
                }
                auto imported =
                    format == "LabelMe" ? AnnotationExchange::import_labelme(source)
                                        : AnnotationExchange::import_auto(source);
                if (format == "LabelMe") {
                    for (int i = 0; i < imported.warnings.size(); ++i) {
                        QMessageBox prompt(QMessageBox::Warning, tr("LabelMe import"),
                            tr("Cannot import annotation (%1 of %2)").arg(i + 1).arg(imported.warnings.size()),
                            QMessageBox::Cancel, this);
                        prompt.setTextFormat(Qt::PlainText);
                        prompt.setInformativeText(imported.warnings.at(i) + tr("\n\nSkip this JSON and keep any "
                            "matching images unannotated, or cancel the entire import?"));
                        QPushButton* skip = prompt.addButton(tr("Skip"), QMessageBox::AcceptRole);
                        if (i + 1 < imported.warnings.size()) {
                            prompt.setCheckBox(new QCheckBox(tr("Apply to all remaining problems"), &prompt));
                        }
                        prompt.setDefaultButton(QMessageBox::Cancel);
                        prompt.exec();
                        if (prompt.clickedButton() != skip) {
                            return;
                        }
                        if (prompt.checkBox() && prompt.checkBox()->isChecked()) {
                            break;
                        }
                    }
                }
                const auto stats =
                    AnnotationExchange::import_stats(imported);
                if (!dataset_replace_requested)
                    throw std::runtime_error("Dataset replacement handler unavailable");
                if (!dataset_replace_requested(service_->source_node_id(), std::move(imported.dataset),
                                               service_->node_id(), &imported.binding)) return;
                refresh();
                if (changed) changed();
                QString summary =
                    tr("%1 images · %2 masks · %3 unannotated · %4 classes")
                        .arg(stats.image_count)
                        .arg(stats.mask_count)
                        .arg(stats.unannotated_count)
                        .arg(stats.class_count);
                if (stats.review_count > 0)
                    summary += tr("\n%1 item(s) need review.")
                                   .arg(stats.review_count);
                QMessageBox::information(
                    this,
                    tr("Annotations imported"),
                    summary);
            } catch (const std::exception& error) {
                QMessageBox::critical(
                    this,
                    tr("Cannot import annotations"),
                    QString::fromUtf8(error.what()));
            }
        });
    connect(
        export_annotations, &QPushButton::clicked,
        this, [this, export_format] {
            if (!service_) return;
            if (service_->task().task != "sg") {
                QMessageBox::warning(this, tr("Export"), tr("Native requires a segmentation task."));
                return;
            }
            const QString destination =
                QFileDialog::getExistingDirectory(
                    this,
                    tr("Select annotation export destination"));
            if (destination.isEmpty()) return;
            try {
                const auto format =
                    static_cast<AnnotationExchangeFormat>(
                        export_format->currentData().toInt());
                const QString manifest =
                    AnnotationExchange::export_task(
                        service_->binding(),
                        destination,
                        format);
                QMessageBox::information(
                    this,
                    tr("Annotations exported"),
                    tr("%1 written to %2")
                        .arg(
                            AnnotationExchange::format_name(format),
                            manifest));
            } catch (const std::exception& error) {
                QMessageBox::critical(
                    this,
                    tr("Cannot export annotations"),
                    QString::fromUtf8(error.what()));
            }
        });
    connect(table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (rebuilding_ || !service_ || !item || item->column() != 0) return;
        const QString sample_id = table_->item(item->row(), 1)->data(Qt::UserRole).toString();
        try {
            service_->set_sample_selected(
                sample_id.toStdString(), item->checkState() == Qt::Checked);
            if (changed) changed();
            refresh();
        } catch (const std::exception& error) {
            QMessageBox::warning(this, tr("Selection failed"), QString::fromUtf8(error.what()));
        }
    });
    UiMetrics::apply_semantic_metrics(this);
}

void DatasetSelectionView::set_service(TaskWorkspaceService* service) {
    service_ = service;
    annotation_exchange_->setVisible(!service_ || (service_->task().task != "od" && service_->task().task != "ad"));
    refresh();
}

void DatasetSelectionView::refresh() {
    rebuilding_ = true;
    QString current_sample_id;
    if (QTableWidgetItem* current = table_->item(table_->currentRow(), 1)) {
        current_sample_id = current->data(Qt::UserRole).toString();
    }
    table_->setRowCount(0);
    if (!service_) {
        sample_value_->setText("0");
        image_value_->setText("0");
        selected_value_->setText("0");
        quality_value_->setText("0");
        preview_image_index_ = 0;
        rebuilding_ = false;
        refresh_bucket_preview();
        return;
    }
    try {
        service_->refresh_quality();
        const TaskDatasetStats stats = service_->dataset_stats();
        sample_value_->setText(QString::number(stats.samples));
        image_value_->setText(QString::number(stats.images));
        selected_value_->setText(tr("%1 / %2").arg(stats.selected).arg(stats.samples));
        quality_value_->setText(QString::number(stats.quality_issues));
        issue_banner_->setVisible(stats.invalid > 0 || stats.quality_issues > 0);
        issue_banner_->setText(tr("%1 invalid sample(s), %2 sample(s) need annotation review. "
                                  "Bucket capacity is %3 image(s) per sample.")
                                   .arg(stats.invalid).arg(stats.quality_issues)
                                   .arg(stats.bucket_capacity));
        const std::vector<TaskSampleBinding>& samples = service_->binding().samples;
        table_->setRowCount(static_cast<int>(samples.size()));
        int current_row = -1;
        for (int row = 0; row < static_cast<int>(samples.size()); ++row) {
            const TaskSampleBinding& sample = samples[static_cast<size_t>(row)];
            const QString display_name = image_display_name(row, sample);
            const QString annotation_text = annotation_label(sample);
            const QString tooltip = sample_image_tooltip(
                display_name, sample, annotation_text);
            QStringList issues;
            for (const std::string& issue : sample.quality_issues) {
                issues.push_back(QString::fromStdString(issue));
            }
            const QString split_text = split_label(normalized_split(sample.split));
            const QString image_count = sample.image_paths.size() == 1
                ? tr("1 image")
                : tr("%1 images").arg(sample.image_paths.size());
            QString row_text = display_name + "\n" +
                tr("%1 · %2").arg(image_count, split_text) +
                "\n" + annotation_text;
            if (!issues.isEmpty()) {
                row_text += "\n" + tr("Needs review");
            }

            QTableWidgetItem* use = new QTableWidgetItem;
            use->setFlags((use->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
            use->setCheckState(sample.selected ? Qt::Checked : Qt::Unchecked);
            QTableWidgetItem* id = new QTableWidgetItem(row_text);
            id->setData(Qt::UserRole, QString::fromStdString(sample.sample_id));
            id->setToolTip(issues.isEmpty() ? tooltip : tooltip + "\n" + issues.join("\n"));
            if (!sample.image_paths.empty()) {
                id->setData(Qt::UserRole + 1, QString::fromStdString(sample.image_paths.front()));
            }
            QTableWidgetItem* images = new QTableWidgetItem(QString::number(sample.image_paths.size()));
            images->setToolTip(tooltip);
            QTableWidgetItem* split = new QTableWidgetItem(split_text);
            QTableWidgetItem* annotation = new QTableWidgetItem(annotation_text);
            QTableWidgetItem* issue = new QTableWidgetItem(issues.join("; "));
            issue->setToolTip(issues.join("\n"));
            for (QTableWidgetItem* value : {id, images, split, annotation, issue}) {
                value->setFlags(value->flags() & ~Qt::ItemIsEditable);
            }
            table_->setItem(row, 0, use);
            table_->setItem(row, 1, id);
            table_->setItem(row, 2, images);
            table_->setItem(row, 3, split);
            table_->setItem(row, 4, annotation);
            table_->setItem(row, 5, issue);
            table_->setRowHeight(row, issues.isEmpty() ? 72 : 88);
            if (id->data(Qt::UserRole).toString() == current_sample_id) {
                current_row = row;
            }
        }
        if (current_row < 0 && !samples.empty()) {
            current_row = 0;
            preview_image_index_ = 0;
        }
        if (current_row >= 0) {
            table_->setCurrentCell(current_row, 1);
        }
    } catch (const std::exception& error) {
        issue_banner_->setText(QString::fromUtf8(error.what()));
        issue_banner_->show();
    }
    rebuilding_ = false;
    apply_filter();
    refresh_bucket_preview();
}

void DatasetSelectionView::apply_filter() {
    if (!table_) {
        return;
    }
    const QString needle = search_->text().trimmed();
    const QString mode = filter_->currentData().toString();
    for (int row = 0; row < table_->rowCount(); ++row) {
        QString haystack;
        for (int column = 1; column < table_->columnCount(); ++column) {
            if (table_->item(row, column)) {
                haystack += " " + table_->item(row, column)->text();
            }
        }
        if (table_->item(row, 1)) {
            haystack += " " + table_->item(row, 1)->data(Qt::UserRole).toString();
            haystack += " " + table_->item(row, 1)->toolTip();
        }
        if (!table_->item(row, 0) || !table_->item(row, 4) || !table_->item(row, 5)) {
            table_->setRowHidden(row, true);
            continue;
        }
        const bool text_match = needle.isEmpty() ||
            haystack.contains(needle, Qt::CaseInsensitive);
        const bool selected = table_->item(row, 0)->checkState() == Qt::Checked;
        const QString annotation = table_->item(row, 4)->text();
        const bool has_issue = !table_->item(row, 5)->text().isEmpty();
        const bool mode_match = mode == "all" ||
            (mode == "selected" && selected) ||
            (mode == "annotated" &&
             annotation == tr("Annotated")) ||
            (mode == "issues" && has_issue);
        table_->setRowHidden(row, !text_match || !mode_match);
    }
    if (table_->currentRow() >= 0 && table_->isRowHidden(table_->currentRow())) {
        int visible_row = -1;
        for (int row = 0; row < table_->rowCount(); ++row) {
            if (!table_->isRowHidden(row)) {
                visible_row = row;
                break;
            }
        }
        table_->setCurrentCell(visible_row, visible_row >= 0 ? 1 : -1);
    } else if (table_->currentRow() < 0) {
        for (int row = 0; row < table_->rowCount(); ++row) {
            if (!table_->isRowHidden(row)) {
                table_->setCurrentCell(row, 1);
                break;
            }
        }
    }
}

void DatasetSelectionView::refresh_bucket_preview() {
    const QTableWidgetItem* selected = table_->item(table_->currentRow(), 1);
    const TaskSampleBinding* sample = nullptr;
    if (service_ && selected) {
        const std::string sample_id = selected->data(Qt::UserRole).toString().toStdString();
        for (const TaskSampleBinding& candidate : service_->binding().samples) {
            if (candidate.sample_id == sample_id) {
                sample = &candidate;
                break;
            }
        }
    }
    if (!sample || sample->image_paths.empty()) {
        display_->clear();
        preview_->clear();
        preview_->setText(sample ? tr("No images in this sample") : tr("Select a sample"));
        preview_position_->setText(tr("0 / 0"));
        preview_filename_->clear();
        preview_filename_->setToolTip({});
        previous_image_->setEnabled(false);
        next_image_->setEnabled(false);
        return;
    }

    const int count = static_cast<int>(sample->image_paths.size());
    preview_image_index_ = std::clamp(preview_image_index_, 0, count - 1);
    const std::string& image_path = sample->image_paths[static_cast<size_t>(preview_image_index_)];
    const QString path = QString::fromStdString(image_path);
    preview_position_->setText(tr("%1 / %2").arg(preview_image_index_ + 1).arg(count));
    preview_filename_->setText(QFileInfo(path).fileName());
    preview_filename_->setToolTip(path);
    previous_image_->setEnabled(preview_image_index_ > 0);
    next_image_->setEnabled(preview_image_index_ + 1 < count);

    display_->load(path, tr("Cannot decode this image"));
}

} // namespace studio
