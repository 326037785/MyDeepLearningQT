#include "modules/label_analysis/ui/sg_label_analysis_dialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QSet>

namespace studio {
SgLabelAnalysisDialog::SgLabelAnalysisDialog(const TaskDatasetBinding& binding, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tr("Label Analysis - Semantic Segmentation"));
    resize(1000, 650);
    QHBoxLayout* root = new QHBoxLayout(this);
    QGroupBox* filter = new QGroupBox(tr("Dataset Filter"), this);
    filter->setProperty("sectionCard", true);
    filter->setMinimumWidth(260);
    QVBoxLayout* left = new QVBoxLayout(filter);
    left->addWidget(new QLabel(tr("Annotated samples only"), filter));
    QComboBox* scope = new QComboBox(filter);
    scope->addItems({tr("Train + Val"), tr("Train"), tr("Val"), tr("Test"),
                     tr("Train vs. Val"), tr("Train + Val vs. Test")});
    left->addWidget(new QLabel(tr("Dataset scope"), filter));
    left->addWidget(scope);
    left->addWidget(new QLabel(tr("Foreground classes"), filter));
    QCheckBox* all = new QCheckBox(tr("Select all"), filter);
    all->setChecked(true);
    left->addWidget(all);
    QListWidget* classes = new QListWidget(filter);
    for (int i = 1; i < static_cast<int>(binding.classes.size()); ++i) {
        QListWidgetItem* item = new QListWidgetItem(QString::fromStdString(binding.classes[i].name), classes);
        item->setData(Qt::UserRole, i);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
    }
    left->addWidget(classes, 1);
    QComboBox* feature = new QComboBox(filter);
    feature->addItem(tr("Handcrafted features"));
    left->addWidget(new QLabel(tr("Feature source"), filter));
    left->addWidget(feature);
    QLabel* count = new QLabel(filter);
    count->setWordWrap(true);
    left->addWidget(count);
    QPushButton* analyze = new QPushButton(tr("Analyze"), filter);
    analyze->setProperty("primary", true);
    analyze->setEnabled(false);
    analyze->setToolTip(tr("Statistical backend is not connected yet."));
    left->addWidget(analyze);
    root->addWidget(filter);
    QTabWidget* tabs = new QTabWidget(this);
    const QStringList titles = {tr("Class statistics"), tr("Class separability"),
                                tr("Feature distribution"), tr("Outlier samples")};
    const QList<QStringList> headers = {
        {tr("Group"), tr("Class"), tr("Regions"), tr("Mean"), tr("Variance")},
        {tr("Group"), tr("Class A"), tr("Class B"), tr("Distance")},
        {}, {tr("Sample"), tr("Region"), tr("Class"), tr("Score")}};
    for (int i = 0; i < titles.size(); ++i) {
        QWidget* page = new QWidget(tabs);
        QVBoxLayout* layout = new QVBoxLayout(page);
        QLabel* empty = new QLabel(tr("No analysis results. Statistical backend pending."), page);
        empty->setWordWrap(true);
        layout->addWidget(empty);
        if (!headers[i].isEmpty()) {
            QTableWidget* table = new QTableWidget(0, headers[i].size(), page);
            table->setHorizontalHeaderLabels(headers[i]);
            table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            table->setEditTriggers(QAbstractItemView::NoEditTriggers);
            layout->addWidget(table, 1);
        } else {
            layout->addStretch();
        }
        tabs->addTab(page, titles[i]);
    }
    root->addWidget(tabs, 1);
    // Keep only annotation metadata for the filter; no image loading or feature extraction.
    struct SampleMeta { int split; QSet<int> labels; };
    std::vector<SampleMeta> samples;
    for (const TaskSampleBinding& sample : binding.samples) {
        if (sample.annotation_state != "annotated") { continue; }
        SampleMeta meta;
        meta.split = sample.split == "train" ? 0 : sample.split == "validation" ? 1 : 2;
        for (const auto& region : sample.regions) {
            for (const auto& run : region.vRun) {
                if (run.label > 0) { meta.labels.insert(run.label); }
            }
        }
        samples.push_back(std::move(meta));
    }
    const auto refresh = [samples = std::move(samples), scope, classes, count, all] {
        QSet<int> selected;
        for (int i = 0; i < classes->count(); ++i) {
            if (classes->item(i)->checkState() == Qt::Checked) {
                selected.insert(classes->item(i)->data(Qt::UserRole).toInt());
            }
        }
        all->blockSignals(true);
        all->setChecked(classes->count() > 0 && selected.size() == classes->count());
        all->blockSignals(false);
        int totals[3] = {};
        for (const SampleMeta& sample : samples) {
            QSet<int> matching = sample.labels;
            matching.intersect(selected);
            if (!matching.isEmpty()) { ++totals[sample.split]; }
        }
        switch (scope->currentIndex()) {
        case 0: count->setText(tr("%1 candidate samples").arg(totals[0] + totals[1])); break;
        case 1: count->setText(tr("%1 candidate samples").arg(totals[0])); break;
        case 2: count->setText(tr("%1 candidate samples").arg(totals[1])); break;
        case 3: count->setText(tr("%1 candidate samples").arg(totals[2])); break;
        case 4: count->setText(tr("Train: %1 | Val: %2").arg(totals[0]).arg(totals[1])); break;
        default: count->setText(tr("Train + Val: %1 | Test: %2").arg(totals[0]+totals[1]).arg(totals[2])); break;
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
    refresh();
}
}
