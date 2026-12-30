#pragma once

#include <QHash>
#include <QJsonObject>
#include <QStringList>
#include <QString>
#include <QVariant>
#include <QVector>
#include <optional>

namespace studio {

struct ResultColumnSpec {
    QString key;
    QString title;
    bool numeric = false;
    int minimum_width = 0;
    bool show_ratio = false;
};

struct ResultMetricSpec {
    QString key;
    QString title;
    bool primary = false;
    int precision = 4;
    QString unit;
};

struct ResultExportSpec {
    QString prediction_title;
    QString visualization_title;
    QString availability;
    QString prediction_field;
    QString prediction_directory;
    QStringList result_columns;
    QStringList prediction_columns;
    QJsonObject class_metadata;
    QString coordinates;
};

struct TaskResultsSpec {
    QString task;
    QVector<ResultColumnSpec> columns;
    QVector<ResultMetricSpec> metrics;
    int quality_count = 0;
    ResultExportSpec exports;
};

TaskResultsSpec find_results_spec(const QString& task);

struct ResultCell {
    QVariant value;
    QString display = QStringLiteral("—");

    static ResultCell text(const QString& value);
    static ResultCell number(std::optional<double> value, int precision = 4, char format = 'f');
    static ResultCell count(std::optional<std::size_t> value);
};

struct ResultRow {
    std::size_t result_index = 0;
    QString split;
    bool included = false;
    QString sample_id;
    QString image_path;
    bool openable = false;
    QHash<QString, ResultCell> cells;
    QString tooltip;
    int order = 0;
};

} // namespace studio
