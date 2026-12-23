#include "modules/label_analysis/ui/sg_label_analysis_dialog.h"
#include "modules/label_analysis/application/sg_analysis_filter.h"
#include "modules/label_analysis/ui/sg_feature_histogram_plot.h"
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
#include <QSignalBlocker>
#include <QSpinBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <optional>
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
    const std::vector<SgFeatureChoice>& features = sg_feature_choices();
    const auto populate_features = [&features](QComboBox* combo) {
        for (const SgFeatureChoice& choice : features) {
            combo->addItem(QString::fromLatin1(choice.name), static_cast<int>(choice.id));
        }
    };
    const auto create_table = [](QWidget* page, const QStringList& headers) {
        QTableWidget* table = new QTableWidget(0, headers.size(), page);
        table->setHorizontalHeaderLabels(headers);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setAlternatingRowColors(true);
        return table;
    };

    QWidget* statistics_page = new QWidget(tabs);
    QVBoxLayout* statistics_layout = new QVBoxLayout(statistics_page);
    QHBoxLayout* statistics_options = new QHBoxLayout();
    statistics_options->addWidget(new QLabel(tr("Feature"), statistics_page));
    stats_feature_ = new QComboBox(statistics_page);
    populate_features(stats_feature_);
    statistics_options->addWidget(stats_feature_, 1);
    statistics_layout->addLayout(statistics_options);
    summary_hint_ = new QLabel(tr("Click Analyze to extract features and inspect statistics."), statistics_page);
    summary_hint_->setWordWrap(true);
    statistics_layout->addWidget(summary_hint_);
    summary_table_ = create_table(statistics_page, {
        tr("Group"), tr("Class"), tr("Samples"), tr("Regions"), tr("Area (px)"),
        tr("Orientation valid"), tr("LBP valid"), tr("GLCM valid"),
        tr("Feature valid"), tr("Mean"), tr("Std"), tr("Median"), tr("IQR")
    });
    statistics_layout->addWidget(summary_table_, 1);
    tabs->addTab(statistics_page, tr("Class statistics"));

    QWidget* separation_page = new QWidget(tabs);
    QVBoxLayout* separation_layout = new QVBoxLayout(separation_page);
    QHBoxLayout* separation_options = new QHBoxLayout();
    separation_options->addWidget(new QLabel(tr("Feature"), separation_page));
    separation_feature_ = new QComboBox(separation_page);
    populate_features(separation_feature_);
    separation_feature_->setCurrentIndex(static_cast<int>(SgScalarFeature::GrayMean));
    separation_options->addWidget(separation_feature_, 1);
    separation_layout->addLayout(separation_options);
    separation_hint_ = new QLabel(tr("Click Analyze to compare selected classes."), separation_page);
    separation_hint_->setWordWrap(true);
    separation_layout->addWidget(separation_hint_);
    separation_table_ = create_table(separation_page, {
        tr("Group"), tr("Class A"), tr("Class B"), tr("Valid A"), tr("Valid B"),
        tr("Mean distance"), tr("Fisher ratio")
    });
    separation_layout->addWidget(separation_table_, 1);
    tabs->addTab(separation_page, tr("Class separability"));

    QWidget* distribution_page = new QWidget(tabs);
    QVBoxLayout* distribution_layout = new QVBoxLayout(distribution_page);
    QHBoxLayout* distribution_options = new QHBoxLayout();
    distribution_options->addWidget(new QLabel(tr("Class"), distribution_page));
    distribution_class_ = new QComboBox(distribution_page);
    distribution_options->addWidget(distribution_class_, 1);
    distribution_options->addWidget(new QLabel(tr("Feature"), distribution_page));
    distribution_feature_ = new QComboBox(distribution_page);
    populate_features(distribution_feature_);
    distribution_options->addWidget(distribution_feature_, 1);
    distribution_options->addWidget(new QLabel(tr("Bins"), distribution_page));
    distribution_bins_ = new QSpinBox(distribution_page);
    distribution_bins_->setRange(4, 64);
    distribution_bins_->setValue(16);
    distribution_options->addWidget(distribution_bins_);
    distribution_layout->addLayout(distribution_options);
    distribution_hint_ = new QLabel(tr("Click Analyze to inspect feature distributions."), distribution_page);
    distribution_hint_->setWordWrap(true);
    distribution_layout->addWidget(distribution_hint_);
    distribution_plot_ = new SgFeatureHistogramPlot(distribution_page);
    distribution_layout->addWidget(distribution_plot_, 2);
    distribution_table_ = create_table(distribution_page, {
        tr("Group"), tr("Valid regions"), tr("Mean"), tr("Std"),
        tr("Median"), tr("Q1"), tr("Q3"), tr("IQR")
    });
    distribution_layout->addWidget(distribution_table_, 1);
    tabs->addTab(distribution_page, tr("Feature distribution"));

    QWidget* outlier_page = new QWidget(tabs);
    QVBoxLayout* outlier_layout = new QVBoxLayout(outlier_page);
    QHBoxLayout* outlier_options = new QHBoxLayout();
    outlier_options->addWidget(new QLabel(tr("Class"), outlier_page));
    outlier_class_ = new QComboBox(outlier_page);
    outlier_options->addWidget(outlier_class_, 1);
    outlier_options->addWidget(new QLabel(tr("Feature"), outlier_page));
    outlier_feature_ = new QComboBox(outlier_page);
    populate_features(outlier_feature_);
    outlier_options->addWidget(outlier_feature_, 1);
    outlier_options->addWidget(new QLabel(tr("Method"), outlier_page));
    outlier_method_ = new QComboBox(outlier_page);
    outlier_method_->addItems({tr("IQR fence"), tr("MAD score"), tr("KNN distance")});
    outlier_options->addWidget(outlier_method_);
    outlier_layout->addLayout(outlier_options);
    outlier_hint_ = new QLabel(tr("Click Analyze to rank region-level outliers."), outlier_page);
    outlier_hint_->setWordWrap(true);
    outlier_layout->addWidget(outlier_hint_);
    outlier_table_ = create_table(outlier_page, {
        tr("Group"), tr("Sample"), tr("Region"), tr("Class"),
        tr("Feature value"), tr("Score"), tr("Bounds (x,y,w,h)")
    });
    outlier_layout->addWidget(outlier_table_, 1);
    tabs->addTab(outlier_page, tr("Outlier samples"));
    root->addWidget(tabs, 1);

    connect(stats_feature_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this] { update_statistics(); });
    connect(separation_feature_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this] { update_separation(); });
    connect(distribution_class_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this] { update_distribution(); });
    connect(distribution_feature_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this] { update_distribution(); });
    connect(distribution_bins_, QOverload<int>::of(&QSpinBox::valueChanged),
            this, [this] { update_distribution(); });
    connect(outlier_class_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this] { update_outliers(); });
    connect(outlier_feature_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this] { update_outliers(); });
    connect(outlier_method_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this] { update_outliers(); });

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
        active_groups_ = sg_scope_groups(selection.filter.scope);
        active_classes_ = selection.filter.classes;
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

namespace {
QString metric_number(double value) {
    if (std::isinf(value)) {
        return value > 0 ? QString::fromUtf8("∞") : QString::fromUtf8("-∞");
    }
    if (!std::isfinite(value)) { return QString::fromUtf8("—"); }
    return QString::number(value,'g',6);
}
QString optional_number(const std::optional<double>& value) {
    return value.has_value() ? metric_number(*value) : QString::fromUtf8("—");
}
SgScalarFeature chosen_feature(const QComboBox* choice) {
    return static_cast<SgScalarFeature>(choice->currentData().toInt());
}
}

QString SgLabelAnalysisDialog::class_label(int class_id) const {
    if (class_id >= 0 && static_cast<size_t>(class_id) < binding_.classes.size()) {
        return QString::fromStdString(binding_.classes[static_cast<size_t>(class_id)].name);
    }
    return QString::number(class_id);
}

void SgLabelAnalysisDialog::clear_results() {
    outcome_ = {};
    active_groups_.clear();
    active_classes_.clear();
    if (summary_table_ != nullptr) { summary_table_->setRowCount(0); }
    if (separation_table_ != nullptr) { separation_table_->setRowCount(0); }
    if (distribution_table_ != nullptr) { distribution_table_->setRowCount(0); }
    if (outlier_table_ != nullptr) { outlier_table_->setRowCount(0); }
    if (distribution_plot_ != nullptr) { distribution_plot_->set_distribution({}); }
    if (distribution_class_ != nullptr) {
        const QSignalBlocker blocker(distribution_class_);
        distribution_class_->clear();
    }
    if (outlier_class_ != nullptr) {
        const QSignalBlocker blocker(outlier_class_);
        outlier_class_->clear();
    }
    if (summary_hint_ != nullptr) {
        summary_hint_->setText(tr("Click Analyze to extract features and inspect statistics."));
    }
    if (separation_hint_ != nullptr) {
        separation_hint_->setText(tr("Click Analyze to compare selected classes."));
    }
    if (distribution_hint_ != nullptr) {
        distribution_hint_->setText(tr("Click Analyze to inspect feature distributions."));
    }
    if (outlier_hint_ != nullptr) {
        outlier_hint_->setText(tr("Click Analyze to rank region-level outliers."));
    }
    if (status_ != nullptr) {
        status_->setText(tr("Select samples and click Analyze."));
        status_->setToolTip({});
    }
}

void SgLabelAnalysisDialog::show_outcome() {
    {
        const QSignalBlocker distribution_block(distribution_class_);
        const QSignalBlocker outlier_block(outlier_class_);
        distribution_class_->clear();
        outlier_class_->clear();
        for (int class_id : active_classes_) {
            const QString label=class_label(class_id);
            distribution_class_->addItem(label,class_id);
            outlier_class_->addItem(label,class_id);
        }
    }
    refresh_analysis_tabs();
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
        QMessageBox::warning(this,tr("Label Analysis"),
            tr("%1 sample(s) could not be analyzed:\n%2")
                .arg(static_cast<qulonglong>(outcome_.errors.size()))
                .arg(failures.mid(0,5).join("\n")));
    }
}

void SgLabelAnalysisDialog::refresh_analysis_tabs() {
    update_statistics();
    update_separation();
    update_distribution();
    update_outliers();
}

void SgLabelAnalysisDialog::update_statistics() {
    if (active_groups_.empty() || stats_feature_ == nullptr) { return; }
    const std::vector<SgClassStatistics> summaries=sg_class_statistics(
        outcome_,active_groups_,active_classes_,chosen_feature(stats_feature_));
    summary_table_->setRowCount(static_cast<int>(summaries.size()));
    int row=0;
    for(const SgClassStatistics& entry:summaries) {
        put_cell(summary_table_,row,0,group_title(entry.group));
        put_cell(summary_table_,row,1,class_label(entry.class_id));
        put_cell(summary_table_,row,2,QString::number(static_cast<qulonglong>(entry.samples)));
        put_cell(summary_table_,row,3,QString::number(static_cast<qulonglong>(entry.regions)));
        put_cell(summary_table_,row,4,metric_number(entry.total_area));
        put_cell(summary_table_,row,5,QString::number(static_cast<qulonglong>(entry.orientation_valid)));
        put_cell(summary_table_,row,6,QString::number(static_cast<qulonglong>(entry.lbp_valid)));
        put_cell(summary_table_,row,7,QString::number(static_cast<qulonglong>(entry.glcm_valid)));
        put_cell(summary_table_,row,8,QString::number(static_cast<qulonglong>(entry.valid)));
        put_cell(summary_table_,row,9,entry.summary.has_value()?
            metric_number(entry.summary->mean):QString::fromUtf8("—"));
        put_cell(summary_table_,row,10,entry.summary.has_value()?
            metric_number(entry.summary->stddev):QString::fromUtf8("—"));
        put_cell(summary_table_,row,11,entry.summary.has_value()?
            metric_number(entry.summary->median):QString::fromUtf8("—"));
        put_cell(summary_table_,row,12,entry.summary.has_value()?
            metric_number(entry.summary->iqr):QString::fromUtf8("—"));
        ++row;
    }
    summary_hint_->setText(tr("Per-region statistics; Samples counts distinct source samples. "
        "Missing class/group entries remain visible with zero regions. "
        "Orientation/LBP/GLCM columns denote feature availability."));
}

void SgLabelAnalysisDialog::update_separation() {
    if (active_groups_.empty() || separation_feature_ == nullptr) { return; }
    const std::vector<SgClassSeparation> rows=sg_class_separations(
        outcome_,active_groups_,active_classes_,chosen_feature(separation_feature_));
    separation_table_->setRowCount(static_cast<int>(rows.size()));
    int row=0;
    for (const SgClassSeparation& item:rows) {
        put_cell(separation_table_,row,0,group_title(item.group));
        put_cell(separation_table_,row,1,class_label(item.class_a));
        put_cell(separation_table_,row,2,class_label(item.class_b));
        put_cell(separation_table_,row,3,QString::number(static_cast<qulonglong>(item.count_a)));
        put_cell(separation_table_,row,4,QString::number(static_cast<qulonglong>(item.count_b)));
        put_cell(separation_table_,row,5,optional_number(item.mean_distance));
        put_cell(separation_table_,row,6,optional_number(item.fisher));
        ++row;
    }
    separation_hint_->setText(rows.empty()
        ? tr("Select at least two foreground classes to compare.")
        : tr("Comparison is within each group, one scalar feature at a time. "
             "Mean distance has the feature's units; Fisher ratio is dimensionless. "
             "Fisher requires at least two valid regions per class; — means undefined."));
}

void SgLabelAnalysisDialog::update_distribution() {
    if (active_groups_.empty() || distribution_class_->currentIndex()<0) { return; }
    const int class_id=distribution_class_->currentData().toInt();
    const SgDistribution result=sg_feature_distribution(
        outcome_,active_groups_,class_id,chosen_feature(distribution_feature_),
        static_cast<size_t>(distribution_bins_->value()));
    distribution_plot_->set_distribution(result);
    distribution_table_->setRowCount(static_cast<int>(result.groups.size()));
    int row=0;
    for (const SgDistributionRow& entry:result.groups) {
        put_cell(distribution_table_,row,0,group_title(entry.group));
        put_cell(distribution_table_,row,1,QString::number(static_cast<qulonglong>(entry.count)));
        put_cell(distribution_table_,row,2,entry.summary.has_value()?
                 metric_number(entry.summary->mean):QString::fromUtf8("—"));
        put_cell(distribution_table_,row,3,entry.summary.has_value()?
                 metric_number(entry.summary->stddev):QString::fromUtf8("—"));
        put_cell(distribution_table_,row,4,entry.summary.has_value()?
                 metric_number(entry.summary->median):QString::fromUtf8("—"));
        put_cell(distribution_table_,row,5,entry.summary.has_value()?
                 metric_number(entry.summary->q1):QString::fromUtf8("—"));
        put_cell(distribution_table_,row,6,entry.summary.has_value()?
                 metric_number(entry.summary->q3):QString::fromUtf8("—"));
        put_cell(distribution_table_,row,7,entry.summary.has_value()?
                 metric_number(entry.summary->iqr):QString::fromUtf8("—"));
        ++row;
    }
    if (result.wasserstein.has_value() && result.js_divergence.has_value()) {
        distribution_hint_->setText(tr("Wasserstein-1: %1 (raw units)  |  JS divergence: %2 "
            "(base 2, shared %3 bins). Each group is independently normalized by its region count.")
            .arg(metric_number(*result.wasserstein))
            .arg(metric_number(*result.js_divergence))
            .arg(distribution_bins_->value()));
    } else if (active_groups_.size()==2) {
        distribution_hint_->setText(tr("Cannot compare distributions: at least one group "
            "has no valid regions for this class and feature."));
    } else {
        distribution_hint_->setText(tr("Single-group histogram, shown as region frequencies. "
            "Select a comparison dataset scope to enable Wasserstein/JS."));
    }
}

void SgLabelAnalysisDialog::update_outliers() {
    if(active_groups_.empty() || outlier_class_->currentIndex()<0) { return; }
    const int class_id=outlier_class_->currentData().toInt();
    const SgOutlierMethod method=static_cast<SgOutlierMethod>(outlier_method_->currentIndex());
    const std::vector<SgOutlierRecord> ranked=sg_rank_outliers(
        outcome_,active_groups_,class_id,chosen_feature(outlier_feature_),method);
    std::vector<SgOutlierRecord> visible;
    visible.reserve(ranked.size());
    for(const SgOutlierRecord& record:ranked) {
        if(method==SgOutlierMethod::Iqr && record.score<=0) { continue; }
        visible.push_back(record);
        if(visible.size()==200) { break; }
    }
    outlier_table_->setRowCount(static_cast<int>(visible.size()));
    int row=0;
    for(const SgOutlierRecord& item:visible) {
        const SgAnalysisRegionRecord& record=outcome_.regions[item.region_index];
        put_cell(outlier_table_,row,0,group_title(record.group));
        put_cell(outlier_table_,row,1,QString::fromStdString(record.sample_id));
        put_cell(outlier_table_,row,2,QString::number(record.features.region_id));
        put_cell(outlier_table_,row,3,class_label(record.features.class_id));
        put_cell(outlier_table_,row,4,metric_number(item.value));
        put_cell(outlier_table_,row,5,metric_number(item.score));
        const cv::Rect& rect=record.features.bounds;
        put_cell(outlier_table_,row,6,tr("%1, %2, %3, %4")
                 .arg(rect.x).arg(rect.y).arg(rect.width).arg(rect.height));
        ++row;
    }
    if(visible.empty()) {
        outlier_hint_->setText(method==SgOutlierMethod::Iqr
            ? tr("No regions outside the IQR fence, or insufficient valid observations.")
            : tr("No valid outlier ranking (insufficient regions or zero MAD)."));
    } else {
        outlier_hint_->setText(tr("Showing %1 of %2 ranked regions. Scores are computed "
            "within each group and selected class; groups may have different scales. "
            "Region IDs are local to the class and source sample, and bounds are source-image pixels.")
            .arg(static_cast<qulonglong>(visible.size()))
            .arg(static_cast<qulonglong>(ranked.size())));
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
