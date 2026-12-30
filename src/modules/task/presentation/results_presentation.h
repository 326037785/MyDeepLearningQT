#pragma once

#include "modules/task/presentation/results_spec.h"
#include "modules/workflow/model/workflow.h"

namespace studio {

struct ResultsPresentationContext {
    const std::vector<jocelin::model::ModelClass>& classes;
};

using ResultFields = QHash<QString, ResultCell>;

struct ResultMetricValue {
    QVariant value;
    QString tooltip;
};

using ResultPerformance = QHash<QString, ResultMetricValue>;

struct ResultExportAssets {
    QString prediction;
    QString visualization;
};

TaskResultsSpec classification_results_spec();
TaskResultsSpec segmentation_results_spec();
TaskResultsSpec detection_results_spec();
TaskResultsSpec anomaly_results_spec();

ResultMetricValue metric_value(std::optional<double> value);
ResultMetricValue metric_count(std::size_t value);

ResultFields present_result_row(const jocelin::result::cls::ClsResult& record, const ResultsPresentationContext& context);
ResultPerformance present_performance(const jocelin::metric::cls::ClsScopeMetrics& metrics, const ResultsPresentationContext& context);
bool is_evaluated(const jocelin::result::cls::ClsResult& record);
ResultExportAssets resolve_export_assets(const jocelin::result::cls::ClsResult& record);

ResultFields present_result_row(const jocelin::result::sg::SgResult& record, const ResultsPresentationContext& context);
ResultPerformance present_performance(const jocelin::metric::sg::SgMetrics& metrics, const ResultsPresentationContext& context);
bool is_evaluated(const jocelin::result::sg::SgResult& record);
ResultExportAssets resolve_export_assets(const jocelin::result::sg::SgResult& record);

ResultFields present_result_row(const jocelin::result::od::OdResult& record, const ResultsPresentationContext& context);
ResultPerformance present_performance(const jocelin::metric::od::OdScopeMetrics& metrics, const ResultsPresentationContext& context);
bool is_evaluated(const jocelin::result::od::OdResult& record);
ResultExportAssets resolve_export_assets(const jocelin::result::od::OdResult& record);

ResultFields present_result_row(const jocelin::result::ad::AdResult& record, const ResultsPresentationContext& context);
ResultPerformance present_performance(const jocelin::result::ad::AdMetrics& metrics, const ResultsPresentationContext& context);
bool is_evaluated(const jocelin::result::ad::AdResult& record);
ResultExportAssets resolve_export_assets(const jocelin::result::ad::AdResult& record);

bool is_evaluated(const ResultReference& reference);
ResultExportAssets resolve_export_assets(const ResultReference& reference);
ResultPerformance present_performance(const jocelin::inference::InferenceMetric& metrics,
                                      const ResultsPresentationContext& context);
} // namespace studio
