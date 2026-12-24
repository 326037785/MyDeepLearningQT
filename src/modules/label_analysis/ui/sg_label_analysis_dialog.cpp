#include "modules/label_analysis/ui/sg_analysis_help.h"
#include <QWhatsThis>
#include <QEvent>
#include "modules/label_analysis/ui/sg_label_analysis_dialog.h"
#include "modules/label_analysis/application/sg_analysis_filter.h"
#include "modules/label_analysis/ui/sg_feature_histogram_plot.h"
#include "modules/label_analysis/ui/sg_analysis_views.h"
#include <QToolButton>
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
    resize(1280, 820);
    setMinimumSize(1024, 680);
    QHBoxLayout* root = new QHBoxLayout(this);
    QGroupBox* filter_box = new QGroupBox(tr("Dataset Filter"), this);
    filter_box->setProperty("sectionCard", true);
    filter_box->setFixedWidth(230);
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
    tabs->setObjectName("analysisViews");
    const auto create_table = [](QWidget* page, const QStringList& headers) {
        QTableWidget* table = new QTableWidget(0, headers.size(), page);
        table->setHorizontalHeaderLabels(headers);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setAlternatingRowColors(true);
        table->verticalHeader()->hide();
        return table;
    };
    const auto add_fold = [](QVBoxLayout* layout, const QString& title, QWidget* body) {
        QToolButton* toggle = new QToolButton(body->parentWidget());
        toggle->setText(title);
        toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        toggle->setArrowType(Qt::RightArrow);
        toggle->setCheckable(true);
        body->hide();
        layout->addWidget(toggle);
        layout->addWidget(body);
        QObject::connect(toggle, &QToolButton::toggled, body, [body, toggle](bool open) {
            body->setVisible(open);
            toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        });
    };
    const auto add_feature = [this](QVBoxLayout* layout, const QString& axis, QComboBox*& choice, int initial) {
        QWidget* container = new QWidget(this);
        QVBoxLayout* feature_layout = new QVBoxLayout(container);
        feature_layout->setContentsMargins(0, 0, 0, 0);
        QHBoxLayout* row = new QHBoxLayout();
        row->addWidget(new QLabel(axis, container));
        QComboBox* category = new QComboBox(container);
        category->addItems({tr("Shape"), tr("Color"), tr("Texture")});
        row->addWidget(category);
        choice = new QComboBox(container);
        QComboBox* metric = choice;
        row->addWidget(metric, 1);
        feature_layout->addLayout(row);
        QLabel* explanation = new QLabel(container);
        explanation->setWordWrap(true);
        explanation->setMinimumHeight(36);
        feature_layout->addWidget(explanation);
        const auto populate = [metric](int group) {
            const QSignalBlocker blocker(metric);
            metric->clear();
            for (const SgFeatureChoice& feature : sg_feature_choices()) {
                const int id = static_cast<int>(feature.id);
                const int family = id <= 4 ? 0 : (id == 7 || id >= 14 ? 2 : 1);
                if (family == group) {
                    metric->addItem(QString::fromLatin1(feature.name), id);
                    metric->setItemData(metric->count()-1, sg_feature_explanation(id), Qt::ToolTipRole);
                }
            }
        };
        const int initial_group = initial <= 4 ? 0 : (initial == 7 || initial >= 14 ? 2 : 1);
        category->setCurrentIndex(initial_group);
        populate(initial_group);
        metric->setCurrentIndex(metric->findData(initial));
        explanation->setText(sg_feature_explanation(initial));
        connect(metric, QOverload<int>::of(&QComboBox::currentIndexChanged), explanation, [metric, explanation] {
            explanation->setText(sg_feature_explanation(metric->currentData().toInt()));
        });
        connect(category, QOverload<int>::of(&QComboBox::currentIndexChanged), metric, [populate, metric](int group) {
            populate(group);
            // Consumers receive one complete selection, never the transient empty combo.
            metric->currentIndexChanged(metric->currentIndex());
        });
        layout->addWidget(container);
    };

    QWidget* outlier_page = new QWidget(tabs);
    QVBoxLayout* outlier_layout = new QVBoxLayout(outlier_page);
    QHBoxLayout* outlier_options = new QHBoxLayout();
    outlier_options->addWidget(new QLabel(tr("Class"), outlier_page));
    outlier_class_ = new QComboBox(outlier_page);
    outlier_options->addWidget(outlier_class_, 1);
    outlier_options->addWidget(new QLabel(tr("Review group"), outlier_page));
    outlier_group_ = new QComboBox(outlier_page);
    outlier_options->addWidget(outlier_group_, 1);
    outlier_layout->addLayout(outlier_options);
    add_feature(outlier_layout, tr("Inspect by"), outlier_feature_, 0);
    QWidget* outlier_advanced = new QWidget(outlier_page);
    QHBoxLayout* method_row = new QHBoxLayout(outlier_advanced);
    method_row->addWidget(new QLabel(tr("Ranking method"), outlier_advanced));
    outlier_method_ = new QComboBox(outlier_advanced);
    outlier_method_->addItems({tr("IQR fence"), tr("MAD score"), tr("KNN distance")});
    method_row->addWidget(outlier_method_);
    QLabel* method_hint = new QLabel(tr("One feature, within one class and group. Scores are not error probabilities."), outlier_advanced);
    method_hint->setWordWrap(true);
    method_row->addWidget(method_hint, 1);
    add_fold(outlier_layout, tr("Advanced"), outlier_advanced);
    outlier_hint_ = new QLabel(tr("Select samples and click Analyze to inspect unusual regions."), outlier_page);
    outlier_hint_->setWordWrap(true);
    outlier_layout->addWidget(outlier_hint_);
    gallery_ = new SgRegionGallery(outlier_page);
    gallery_->inspect = [this](size_t index) { inspect_region(index); };
    outlier_layout->addWidget(gallery_, 1);
    outlier_table_ = create_table(outlier_page, {
        tr("Group"), tr("Sample"), tr("Region"), tr("Class"),
        tr("Feature value"), tr("Score"), tr("Bounds (x,y,w,h)")
    });
    outlier_table_->setMaximumHeight(180);
    add_fold(outlier_layout, tr("Numerical details"), outlier_table_);
    tabs->addTab(outlier_page, tr("Outlier detection"));

    QWidget* distribution_page = new QWidget(tabs);
    QVBoxLayout* distribution_layout = new QVBoxLayout(distribution_page);
    QHBoxLayout* distribution_options = new QHBoxLayout();
    distribution_options->addWidget(new QLabel(tr("Compare class"), distribution_page));
    distribution_class_ = new QComboBox(distribution_page);
    distribution_options->addWidget(distribution_class_, 1);
    distribution_layout->addLayout(distribution_options);
    add_feature(distribution_layout, tr("Compare by"), distribution_feature_, 0);
    QWidget* distribution_advanced = new QWidget(distribution_page);
    QHBoxLayout* bins_row = new QHBoxLayout(distribution_advanced);
    bins_row->addWidget(new QLabel(tr("Shared histogram bins"), distribution_advanced));
    distribution_bins_ = new QSpinBox(distribution_advanced);
    distribution_bins_->setRange(4, 64);
    distribution_bins_->setValue(16);
    bins_row->addWidget(distribution_bins_);
    bins_row->addWidget(new QLabel(tr("Same boundaries; each group totals 100%."), distribution_advanced), 1);
    add_fold(distribution_layout, tr("Advanced"), distribution_advanced);
    distribution_summary_ = new QLabel(tr("Choose a comparison scope to compare the same class across datasets."), distribution_page);
    distribution_summary_->setWordWrap(true);
    distribution_layout->addWidget(distribution_summary_);
    distribution_plot_ = new SgFeatureHistogramPlot(distribution_page);
    distribution_layout->addWidget(distribution_plot_, 1);
    QWidget* distribution_details = new QWidget(distribution_page);
    QVBoxLayout* details_layout = new QVBoxLayout(distribution_details);
    details_layout->setContentsMargins(0, 0, 0, 0);
    distribution_hint_ = new QLabel(distribution_details);
    distribution_hint_->setWordWrap(true);
    details_layout->addWidget(distribution_hint_);
    distribution_table_ = create_table(distribution_details, {
        tr("Group"), tr("Valid regions"), tr("Mean"), tr("Std"),
        tr("Median"), tr("Q1"), tr("Q3"), tr("IQR")
    });
    distribution_table_->setMaximumHeight(130);
    details_layout->addWidget(distribution_table_);
    add_fold(distribution_layout, tr("Numerical details"), distribution_details);
    tabs->addTab(distribution_page, tr("Distribution comparison"));

    QWidget* class_page = new QWidget(tabs);
    QVBoxLayout* class_layout = new QVBoxLayout(class_page);
    QHBoxLayout* class_options = new QHBoxLayout();
    class_options->addWidget(new QLabel(tr("Two-feature view · click a point to inspect its image"), class_page), 1);
    class_layout->addLayout(class_options);
    add_feature(class_layout, tr("X axis"), scatter_x_, 0);
    add_feature(class_layout, tr("Y axis"), scatter_y_, 5);
    scatter_hint_ = new QLabel(class_page);
    scatter_hint_->setWordWrap(true);
    class_layout->addWidget(scatter_hint_);
    scatter_plot_ = new SgFeatureScatterPlot(class_page);
    scatter_plot_->inspect = [this](size_t index) { inspect_region(index); };
    class_layout->addWidget(scatter_plot_, 1);
    QTabWidget* class_details = new QTabWidget(class_page);
    class_details->setMaximumHeight(300);
    QWidget* statistics_page = new QWidget(class_details);
    QVBoxLayout* statistics_layout = new QVBoxLayout(statistics_page);
    add_feature(statistics_layout, tr("Summary feature"), stats_feature_, 0);
    summary_hint_ = new QLabel(statistics_page);
    summary_hint_->setWordWrap(true);
    statistics_layout->addWidget(summary_hint_);
    summary_table_ = create_table(statistics_page, {
        tr("Group"), tr("Class"), tr("Samples"), tr("Regions"), tr("Area (px)"),
        tr("Orientation valid"), tr("LBP valid"), tr("GLCM valid"),
        tr("Feature valid"), tr("Mean"), tr("Std"), tr("Median"), tr("IQR")
    });
    statistics_layout->addWidget(summary_table_, 1);
    class_details->addTab(statistics_page, tr("Class statistics"));
    QWidget* separation_page = new QWidget(class_details);
    QVBoxLayout* separation_layout = new QVBoxLayout(separation_page);
    add_feature(separation_layout, tr("Separation feature"), separation_feature_, 5);
    separation_hint_ = new QLabel(separation_page);
    separation_hint_->setWordWrap(true);
    separation_layout->addWidget(separation_hint_);
    separation_table_ = create_table(separation_page, {
        tr("Group"), tr("Class A"), tr("Class B"), tr("Valid A"), tr("Valid B"),
        tr("Mean distance"), tr("Fisher ratio")
    });
    separation_layout->addWidget(separation_table_, 1);
    class_details->addTab(separation_page, tr("Within-group separation"));
    add_fold(class_layout, tr("Statistical details"), class_details);
    tabs->addTab(class_page, tr("Class distribution"));
    root->addWidget(tabs, 1);
    connect(scatter_x_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { update_scatter(); });
    connect(scatter_y_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { update_scatter(); });
    connect(outlier_group_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { update_outliers(); });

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
    gallery_->set_cards({});
    scatter_plot_->set_points({}, {}, {});
    scatter_hint_->setText(tr("Analyze the selected classes to inspect their feature space."));
    distribution_summary_->setText(tr("Choose a comparison scope and click Analyze."));
    { const QSignalBlocker blocker(outlier_group_); outlier_group_->clear(); }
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
    {
        const QSignalBlocker blocker(outlier_group_);
        outlier_group_->clear();
        for (SgAnalysisGroup group : active_groups_) { outlier_group_->addItem(group_title(group), int(group)); }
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
    update_scatter();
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
    distribution_plot_->set_feature_label(distribution_feature_->currentText());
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
    QStringList coverage;
    bool small = false;
    for (const SgDistributionRow& entry : result.groups) {
        size_t total = 0;
        for (const SgAnalysisRegionRecord& record : outcome_.regions) {
            if (record.group == entry.group && record.features.class_id == class_id) { ++total; }
        }
        coverage.push_back(tr("%1: %2/%3 valid regions · median %4")
            .arg(group_title(entry.group)).arg(qulonglong(entry.count)).arg(qulonglong(total))
            .arg(entry.summary ? metric_number(entry.summary->median) : tr("unavailable")));
        if (entry.count < 10) { small = true; }
    }
    QString guidance = active_groups_.size() == 2
        ? (result.wasserstein ? tr("Compare location, spread and tails on the shared axes.")
                              : tr("Cannot compare: a group has no valid measurements for this class and feature."))
        : tr("Single group. Choose Train vs. Val or Train + Val vs. Test to compare datasets.");
    if (small) { guidance += tr(" Small sample: at least one group has fewer than 10 valid regions; interpret cautiously."); }
    distribution_summary_->setText(coverage.join("\n") + "\n" + guidance);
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
    if(active_groups_.empty() || outlier_class_->currentIndex()<0 || outlier_group_->currentIndex()<0) { return; }
    const int class_id=outlier_class_->currentData().toInt();
    const SgOutlierMethod method=static_cast<SgOutlierMethod>(outlier_method_->currentIndex());
    const std::vector<SgOutlierRecord> ranked=sg_rank_outliers(
        outcome_,{static_cast<SgAnalysisGroup>(outlier_group_->currentData().toInt())},class_id,chosen_feature(outlier_feature_),method);
    std::vector<SgOutlierRecord> visible;
    visible.reserve(ranked.size());
    for(const SgOutlierRecord& record:ranked) {
        if(method==SgOutlierMethod::Iqr && record.score<=0) { continue; }
        visible.push_back(record);
        if(visible.size()==200) { break; }
    }
    outlier_table_->setRowCount(static_cast<int>(visible.size()));
    std::vector<SgRegionCard> cards;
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
        if (record.sample_index < binding_.samples.size() && !binding_.samples[record.sample_index].image_paths.empty()) {
            SgRegionCard card;
            card.region_index = item.region_index;
            card.path = QString::fromStdString(binding_.samples[record.sample_index].image_paths[0]);
            card.bounds = QRect(rect.x, rect.y, rect.width, rect.height);
            card.caption = tr("%1 · %2\n%3: %4\nRank %5 · score %6")
                .arg(class_label(record.features.class_id), group_title(record.group), outlier_feature_->currentText(), metric_number(item.value))
                .arg(row+1).arg(metric_number(item.score));
            card.detail = tr("%1\nRegion %2 · %3\nClick to inspect source image")
                .arg(QString::fromStdString(record.sample_id)).arg(record.features.region_id).arg(card.caption);
            cards.push_back(std::move(card));
        }
        ++row;
    }
    gallery_->set_cards(cards);
    size_t total = 0, valid = 0;
    const SgAnalysisGroup group = static_cast<SgAnalysisGroup>(outlier_group_->currentData().toInt());
    for (const SgAnalysisRegionRecord& record : outcome_.regions) {
        if (record.group == group && record.features.class_id == class_id) {
            ++total;
            if (sg_feature_value(record.features, chosen_feature(outlier_feature_))) { ++valid; }
        }
    }
    QString explanation;
    if (valid < 2) {
        explanation = tr("Ranking needs at least two valid regions. Choose another class, group or feature.");
    } else if (visible.empty() && method == SgOutlierMethod::Iqr) {
        explanation = tr("No IQR fence violations. Change feature, or use MAD/KNN in Advanced to browse ranked regions.");
    } else if (visible.empty()) {
        explanation = tr("Ranking unavailable: zero MAD. Choose another feature or ranking method.");
    } else {
        explanation = method == SgOutlierMethod::Iqr ? tr("IQR fence violations only.")
            : tr("Ranked by the selected score; no error threshold.");
    }
    outlier_hint_->setText(tr("%1 · %2/%3 valid regions · %4 cards (up to 200). %5\nStatistical atypicality is not a label error. Click a card to inspect the source image.")
        .arg(group_title(group)).arg(qulonglong(valid)).arg(qulonglong(total)).arg(qulonglong(visible.size())).arg(explanation));

}

void SgLabelAnalysisDialog::inspect_region(size_t index) {
    if (index >= outcome_.regions.size()) { return; }
    const SgAnalysisRegionRecord& record = outcome_.regions[index];
    if (record.sample_index >= binding_.samples.size()) { return; }
    const TaskSampleBinding& sample = binding_.samples[record.sample_index];
    if (sample.image_paths.empty()) { return; }
    const cv::Rect& bounds = record.features.bounds;
    SgRegionCard card;
    card.region_index = index;
    card.path = QString::fromStdString(sample.image_paths[0]);
    card.bounds = QRect(bounds.x, bounds.y, bounds.width, bounds.height);
    card.detail = tr("%1 · %2 · region %3\nSample: %4\n%5\nBounds: x=%6, y=%7, width=%8, height=%9 (source pixels)")
        .arg(class_label(record.features.class_id), group_title(record.group)).arg(record.features.region_id)
        .arg(QString::fromStdString(record.sample_id), card.path)
        .arg(bounds.x).arg(bounds.y).arg(bounds.width).arg(bounds.height);
    show_sg_region_preview(this, card);
}

void SgLabelAnalysisDialog::update_scatter() {
    if (active_groups_.empty()) { return; }
    const SgScalarFeature x_feature = chosen_feature(scatter_x_), y_feature = chosen_feature(scatter_y_);
    size_t valid = 0;
    for (const SgAnalysisRegionRecord& record : outcome_.regions) {
        if (sg_feature_value(record.features, x_feature) && sg_feature_value(record.features, y_feature)) { ++valid; }
    }
    const size_t stride = std::max<size_t>(1, (valid+19999)/20000);
    std::vector<SgScatterPoint> points;
    size_t ordinal = 0;
    for (size_t i=0; i<outcome_.regions.size(); ++i) {
        const SgAnalysisRegionRecord& record = outcome_.regions[i];
        const std::optional<double> x = sg_feature_value(record.features, x_feature), y = sg_feature_value(record.features, y_feature);
        if (!x || !y) { continue; }
        if (ordinal++ % stride != 0) { continue; }
        QColor color(QString::fromStdString(binding_.classes[size_t(record.features.class_id)].color));
        if (!color.isValid()) { color = QColor::fromHsv((record.features.class_id*67)%360, 180, 210); }
        points.push_back({*x, *y, i, color, active_groups_.size()>1 && record.group == active_groups_[1],
            tr("%1 · %2\n%3: %4\n%5: %6\nClick to inspect source image")
                .arg(class_label(record.features.class_id), group_title(record.group), scatter_x_->currentText(), metric_number(*x),
                     scatter_y_->currentText(), metric_number(*y))});
    }
    QStringList legend;
    for (int class_id : active_classes_) {
        QColor color(QString::fromStdString(binding_.classes[size_t(class_id)].color));
        if (!color.isValid()) { color = QColor::fromHsv((class_id*67)%360, 180, 210); }
        legend.push_back(QString("<span style='color:%1'>●</span> %2").arg(color.name(), class_label(class_id).toHtmlEscaped()));
    }
    QString group_legend = tr("Circle: %1").arg(group_title(active_groups_.front()));
    if (active_groups_.size()>1) { group_legend += tr(" · Square: %1").arg(group_title(active_groups_[1])); }
    scatter_hint_->setText(legend.join(" &nbsp; ") + "<br>" + group_legend.toHtmlEscaped() + "<br>" +
        tr("%1 shown / %2 valid / %3 total regions. Two measured features, not automatic clustering.")
            .arg(qulonglong(points.size())).arg(qulonglong(valid)).arg(qulonglong(outcome_.regions.size())) +
        (stride > 1 ? tr(" Display subsampled evenly in extraction order.") : QString()));
    scatter_plot_->set_points(std::move(points), scatter_x_->currentText(), scatter_y_->currentText());
}

bool SgLabelAnalysisDialog::event(QEvent* event) {
    if (event->type() == QEvent::EnterWhatsThisMode) {
        QWhatsThis::leaveWhatsThisMode();
        QTabWidget* tabs = findChild<QTabWidget*>("analysisViews");
        show_sg_analysis_help(this, tabs ? tabs->currentIndex() : 0);
        return true;
    }
    return QDialog::event(event);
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
