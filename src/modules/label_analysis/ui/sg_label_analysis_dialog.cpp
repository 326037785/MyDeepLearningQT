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
#include "modules/label_analysis/application/sg_analysis_filter.h"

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
    const SgAnalysisIndex index(binding);
    const auto refresh = [index, scope, classes, count, all] {
        SgAnalysisFilter filter;
        filter.scope = static_cast<SgAnalysisScope>(scope->currentIndex());
        for (int i = 0; i < classes->count(); ++i) {
            if (classes->item(i)->checkState() == Qt::Checked) {
                filter.classes.insert(classes->item(i)->data(Qt::UserRole).toInt());
            }
        }
        all->blockSignals(true);
        all->setChecked(classes->count() > 0 && filter.classes.size() == static_cast<size_t>(classes->count()));
        all->blockSignals(false);
        const SgAnalysisSelection selection = index.select(filter);
        switch (filter.scope) {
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
            count->setText(tr("%1 candidate samples").arg(static_cast<qulonglong>(selection.samples.size())));
            break;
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
