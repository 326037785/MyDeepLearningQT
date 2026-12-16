#include "modules/task/ui/results/result_metrics_view.h"

#include <QAbstractItemView>
#include <QHeaderView>
#include <QTableWidget>
#include <QTableWidgetItem>

namespace studio {

QString metric_text(const std::optional<double>& value, int precision) {
    return value.has_value() ? QString::number(*value, 'f', precision) : QStringLiteral("—");
}

QString metric_text(bool available, double value, int precision) {
    return available ? QString::number(value, 'f', precision) : QStringLiteral("—");
}

void populate_confusion_matrix_table(
    QTableWidget* table,
    const std::vector<std::vector<std::uint64_t>>& matrix,
    const QStringList& actual_labels,
    const QStringList& predicted_labels)
{
    if (!table) {
        return;
    }
    table->clear();
    table->setRowCount(actual_labels.size());
    table->setColumnCount(predicted_labels.size());
    if (!actual_labels.isEmpty()) {
        table->setVerticalHeaderLabels(actual_labels);
    }
    if (!predicted_labels.isEmpty()) {
        table->setHorizontalHeaderLabels(predicted_labels);
    }
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setCornerButtonEnabled(false);
    table->setWordWrap(false);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    for (int row = 0; row < actual_labels.size(); ++row) {
        for (int column = 0; column < predicted_labels.size(); ++column) {
            const std::uint64_t count =
                row < static_cast<int>(matrix.size()) &&
                column < static_cast<int>(matrix[static_cast<size_t>(row)].size())
                    ? matrix[static_cast<size_t>(row)][static_cast<size_t>(column)]
                    : 0;
            auto* cell = new QTableWidgetItem(QString::number(static_cast<qulonglong>(count)));
            cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
            cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            table->setItem(row, column, cell);
        }
    }
}

} // namespace studio
