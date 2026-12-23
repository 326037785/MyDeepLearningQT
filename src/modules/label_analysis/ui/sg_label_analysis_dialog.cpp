#include "modules/label_analysis/ui/sg_label_analysis_dialog.h"
#include "modules/label_analysis/application/sg_analysis_filter.h"
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <utility>

namespace studio {
namespace {
QString group_title(SgAnalysisGroup group) {
    switch (group) {
    case SgAnalysisGroup::TrainVal: return QObject::tr("Train + Val");
    case SgAnalysisGroup::Train: return QObject::tr("Train");
    case SgAnalysisGroup::Val: return QObject::tr("Val");
    case SgAnalysisGroup::Test: return QObject::tr("Test");
    }
    return {};
}

void put_cell(QTableWidget* table, int row, int column, const QString& value) {
    QTableWidgetItem* item = new QTableWidgetItem(value);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    table->setItem(row, column, item);
}

struct ClassSummary {
    std::set<size_t> samples;
    size_t regions = 0;
    double area = 0.0;
    size_t orientation_valid = 0;
    size_t lbp_valid = 0;
    size_t glcm_valid = 0;
};
}

SgLabelAnalysisDialog::SgLabelAnalysisDialog(const TaskDatasetBinding& binding, QWidget* parent)
    : QDialog(parent), binding_(binding) {
    setWindowTitle(tr("Label Analysis - Semantic Segmentation"));
    resize(1080, 650);
    QHBoxLayout* root = new QHBoxLayout(this);
    QGroupBox* filter_box = new QGroupBox(tr("Dataset Filter"), this);
    filter_box->setProperty("sectionCard", true);
    filter_box->setMinimumWidth(260);
    QVBoxLayout* left = new QVBoxLayout(filter_box);
    left->addWidget(new QLabel(tr("Annotated samples only"), filter_box));

    QComboBox* scope = new QComboBox(filter_box);
    scope->addItems({tr("Train + Val"), tr("Train"), tr("Val"), tr("Test"),
                     tr("Train vs. Val"), tr("Train + Val vs. Test")});
    left->addWidget(new QLabel(tr("Dataset scope"), filter_box));
    left->addWidget(scope);
    left->addWidget(new QLabel(tr("Foreground classes"), filter_box));
    QCheckBox* all = new QCheckBox(tr("Select all"), filter_box);
    all->setChecked(true);
    left->addWidget(all);

    QListWidget* classes = new QListWidget(filter_box);
    for (int i = 1; i < static_cast<int>(binding_.classes.size()); ++i) {
        QListWidgetItem* item = new QListWidgetItem(
            QString::fromStdString(binding_.classes[i].name), classes);
        item->setData(Qt::UserRole, i);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
    }
    left->addWidget(classes, 1);
    QComboBox* feature = new QComboBox(filter_box);
    feature->addItem(tr("Handcrafted features"));
    left->addWidget(new QLabel(tr("Feature source"), filter_box));
    left->addWidget(feature);

    QLabel* count = new QLabel(filter_box);
    count->setWordWrap(true);
    left->addWidget(count);
    analyze_button_ = new QPushButton(tr("Analyze"), filter_box);
    analyze_button_->setProperty("primary", true);
    left->addWidget(analyze_button_);
    progress_ = new QProgressBar(filter_box);
    progress_->setVisible(false);
    progress_->setTextVisible(true);
    left->addWidget(progress_);
    status_ = new QLabel(tr("Select samples and click Analyze."), filter_box);
    status_->setWordWrap(true);
    left->addWidget(status_);
    root->addWidget(filter_box);

    QTabWidget* tabs = new QTabWidget(this);
    const QStringList titles = {tr("Class statistics"), tr("Class separability"),
                                tr("Feature distribution"), tr("Outlier samples")};
    const QList<QStringList> headers = {
        {tr("Group"), tr("Class"), tr("Samples"), tr("Regions"), tr("Area (px)"),
         tr("Orientation valid"), tr("LBP valid"), tr("GLCM valid")},
        {tr("Group"), tr("Class A"), tr("Class B"), tr("Distance")},
        {}, {tr("Sample"), tr("Region"), tr("Class"), tr("Score")}};
    for (int i = 0; i < titles.size(); ++i) {
        QWidget* page = new QWidget(tabs);
        QVBoxLayout* layout = new QVBoxLayout(page);
        QLabel* empty = new QLabel(i == 0
            ? tr("Click Analyze to extract features and inspect counts.")
            : tr("Statistical analysis will be available in a later phase."), page);
        empty->setWordWrap(true);
        layout->addWidget(empty);
        if (i == 0) {
            summary_hint_ = empty;
        }
        if (!headers[i].isEmpty()) {
            QTableWidget* table = new QTableWidget(0, headers[i].size(), page);
            table->setHorizontalHeaderLabels(headers[i]);
            table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
            table->horizontalHeader()->setStretchLastSection(true);
            table->setEditTriggers(QAbstractItemView::NoEditTriggers);
            table->setSelectionBehavior(QAbstractItemView::SelectRows);
            layout->addWidget(table, 1);
            if (i == 0) {
                summary_table_ = table;
            }
        } else {
            layout->addStretch();
        }
        tabs->addTab(page, titles[i]);
    }
    root->addWidget(tabs, 1);

    const SgAnalysisIndex index(binding_);
    const std::function<SgAnalysisSelection()> current_selection = [index, scope, classes] {
        SgAnalysisFilter selected_filter;
        selected_filter.scope = static_cast<SgAnalysisScope>(scope->currentIndex());
        for (int i = 0; i < classes->count(); ++i) {
            if (classes->item(i)->checkState() == Qt::Checked) {
                selected_filter.classes.insert(classes->item(i)->data(Qt::UserRole).toInt());
            }
        }
        return index.select(selected_filter);
    };
    const auto refresh = [this, current_selection, scope, classes, count, all] {
        const SgAnalysisSelection selection = current_selection();
        all->blockSignals(true);
        all->setChecked(classes->count() > 0 &&
            selection.filter.classes.size() == static_cast<size_t>(classes->count()));
        all->blockSignals(false);
        switch (selection.filter.scope) {
        case SgAnalysisScope::TrainVsVal:
            count->setText(tr("Train: %1 | Val: %2")
                .arg(static_cast<qulonglong>(selection.count(SgAnalysisGroup::Train)))
                .arg(static_cast<qulonglong>(selection.count(SgAnalysisGroup::Val))));
            break;
        case SgAnalysisScope::TrainValVsTest:
            count->setText(tr("Train + Val: %1 | Test: %2")
                .arg(static_cast<qulonglong>(selection.count(SgAnalysisGroup::TrainVal)))
                .arg(static_cast<qulonglong>(selection.count(SgAnalysisGroup::Test))));
            break;
        default:
            count->setText(tr("%1 candidate samples")
                .arg(static_cast<qulonglong>(selection.samples.size())));
            break;
        }
        analyze_button_->setEnabled(!running_ && !selection.samples.empty());
        if (!running_) {
            clear_results();
        }
    };
    connect(scope, QOverload<int>::of(&QComboBox::currentIndexChanged), this, refresh);
    connect(classes, &QListWidget::itemChanged, this, refresh);
    connect(all, &QCheckBox::toggled, this, [classes, refresh](bool checked) {
        classes->blockSignals(true);
        for (int i = 0; i < classes->count(); ++i) {
            classes->item(i)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        }
        classes->blockSignals(false);
        refresh();
    });
    connect(analyze_button_, &QPushButton::clicked, this, [this, scope, classes, all,
                                                            current_selection] {
        if (running_) {
            return;
        }
        const SgAnalysisSelection selection = current_selection();
        if (selection.samples.empty()) {
            return;
        }
        std::vector<SgAnalysisTask> tasks;
        tasks.reserve(selection.samples.size());
        for (const SgAnalysisCandidate& candidate : selection.samples) {
            const TaskSampleBinding& source = binding_.samples[candidate.sample_index];
            SgAnalysisTask task;
            task.sample_index = candidate.sample_index;
            task.sample_id = candidate.sample_id;
            task.group = candidate.group;
            task.classes = candidate.classes;
            task.single_image = source.image_paths.size() == 1;
            if (!source.image_paths.empty()) {
                task.image_path = source.image_paths[0];
            }
            task.annotations = source.regions;
            tasks.push_back(std::move(task));
        }

        clear_results();
        running_ = true;
        scope->setEnabled(false);
        classes->setEnabled(false);
        all->setEnabled(false);
        analyze_button_->setEnabled(false);
        progress_->setRange(0, static_cast<int>(tasks.size()));
        progress_->setValue(0);
        progress_->setVisible(true);
        status_->setText(tr("Extracting features..."));
        QFutureWatcher<SgAnalysisOutcome>* watcher = new QFutureWatcher<SgAnalysisOutcome>(this);
        connect(watcher, &QFutureWatcher<SgAnalysisOutcome>::finished,
            this, [this, watcher, scope, classes, all, current_selection] {
                outcome_ = watcher->result();
                watcher->deleteLater();
                running_ = false;
                scope->setEnabled(true);
                classes->setEnabled(true);
                all->setEnabled(true);
                analyze_button_->setEnabled(!current_selection().samples.empty());
                progress_->setVisible(false);
                show_outcome();
            });
        const QPointer<SgLabelAnalysisDialog> guarded(this);
        watcher->setFuture(QtConcurrent::run(
            [tasks = std::move(tasks), guarded]() {
                return execute_sg_analysis(tasks, [guarded](size_t done, size_t total) {
                    QCoreApplication* application = QCoreApplication::instance();
                    if (application != nullptr) {
                        QMetaObject::invokeMethod(application, [guarded, done, total] {
                            if (guarded) {
                                guarded->progress_->setMaximum(static_cast<int>(total));
                                guarded->progress_->setValue(static_cast<int>(done));
                            }
                        }, Qt::QueuedConnection);
                    }
                });
            }));
    });
    refresh();
}

void SgLabelAnalysisDialog::clear_results() {
    outcome_ = {};
    if (summary_table_ != nullptr) {
        summary_table_->setRowCount(0);
    }
    if (summary_hint_ != nullptr) {
        summary_hint_->setText(tr("Click Analyze to extract features and inspect counts."));
    }
    if (status_ != nullptr) {
        status_->setText(tr("Select samples and click Analyze."));
        status_->setToolTip({});
    }
}

void SgLabelAnalysisDialog::show_outcome() {
    std::map<std::pair<SgAnalysisGroup, int>, ClassSummary> summaries;
    for (const SgAnalysisRegionRecord& record : outcome_.regions) {
        ClassSummary& summary = summaries[{record.group, record.features.class_id}];
        summary.samples.insert(record.sample_index);
        ++summary.regions;
        summary.area += record.features.area;
        if (record.features.orientation_valid) {
            ++summary.orientation_valid;
        }
        if (record.features.lbp_centers > 0) {
            ++summary.lbp_valid;
        }
        const bool has_glcm = std::any_of(record.features.glcm.begin(), record.features.glcm.end(),
            [](const jocelin::processor::GLCMDirection& value) { return value.pairs > 0; });
        if (has_glcm) {
            ++summary.glcm_valid;
        }
    }
    summary_table_->setRowCount(static_cast<int>(summaries.size()));
    int row = 0;
    for (const auto& entry : summaries) {
        const int class_id = entry.first.second;
        const ClassSummary& value = entry.second;
        const QString class_name = class_id >= 0 &&
            static_cast<size_t>(class_id) < binding_.classes.size()
            ? QString::fromStdString(binding_.classes[static_cast<size_t>(class_id)].name)
            : QString::number(class_id);
        put_cell(summary_table_, row, 0, group_title(entry.first.first));
        put_cell(summary_table_, row, 1, class_name);
        put_cell(summary_table_, row, 2, QString::number(static_cast<qulonglong>(value.samples.size())));
        put_cell(summary_table_, row, 3, QString::number(static_cast<qulonglong>(value.regions)));
        put_cell(summary_table_, row, 4, QString::number(value.area, 'f', 0));
        put_cell(summary_table_, row, 5, QString::number(static_cast<qulonglong>(value.orientation_valid)));
        put_cell(summary_table_, row, 6, QString::number(static_cast<qulonglong>(value.lbp_valid)));
        put_cell(summary_table_, row, 7, QString::number(static_cast<qulonglong>(value.glcm_valid)));
        ++row;
    }
    summary_hint_->setText(tr("Feature extraction finished. Validity columns count regions with available features."));
    status_->setText(tr("%1/%2 samples processed, %3 regions extracted, %4 failed.")
        .arg(static_cast<qulonglong>(outcome_.successful_samples))
        .arg(static_cast<qulonglong>(outcome_.completed_samples))
        .arg(static_cast<qulonglong>(outcome_.regions.size()))
        .arg(static_cast<qulonglong>(outcome_.errors.size())));
    if (!outcome_.errors.empty()) {
        QStringList failures;
        for (const std::string& error : outcome_.errors) {
            failures.push_back(QString::fromStdString(error));
        }
        status_->setToolTip(failures.join("\n"));
        const QString details = failures.mid(0, 5).join("\n");
        QMessageBox::warning(this, tr("Label Analysis"),
            tr("%1 sample(s) could not be analyzed:\n%2")
                .arg(static_cast<qulonglong>(outcome_.errors.size()))
                .arg(details));
    }
}

void SgLabelAnalysisDialog::reject() {
    if (!running_) {
        QDialog::reject();
    }
}

void SgLabelAnalysisDialog::closeEvent(QCloseEvent* event) {
    if (running_) {
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}
}
