#pragma once

#include "modules/workflow/model/workflow.h"
#include <QJsonObject>
#include <QStringList>
#include <QVariant>

namespace studio {

struct ResultsExportRow {
    QString image_id;
    QVector<QVariant> values;
    ResultReference reference;
};

struct ResultsExportRequest {
    QString task;
    QString model_name;
    QString model_id;
    QString weight_id;
    QString weight_format;
    QString scope;
    QStringList columns;
    std::vector<ResultsExportRow> rows;
    std::vector<jocelin::model::ModelClass> classes;
    jocelin::inference::InferenceMetric metrics;
    QJsonObject filters;
    bool results = true;
    bool performance = true;
    bool predictions = false;
    bool visualizations = false;
};

// Writes to a private staging directory and publishes only a complete export.
// No UI or Project state is read or modified by this operation.
QString export_results_package(const ResultsExportRequest& request, const QString& parent_directory);

} // namespace studio
