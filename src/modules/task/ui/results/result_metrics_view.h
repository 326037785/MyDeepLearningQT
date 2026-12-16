#pragma once

#include <QString>
#include <QStringList>

#include <cstdint>
#include <optional>
#include <vector>

class QTableWidget;

namespace studio {

QString metric_text(const std::optional<double>& value, int precision = 4);
QString metric_text(bool available, double value, int precision = 4);

void populate_confusion_matrix_table(
    QTableWidget* table,
    const std::vector<std::vector<std::uint64_t>>& matrix,
    const QStringList& actual_labels,
    const QStringList& predicted_labels);

} // namespace studio
