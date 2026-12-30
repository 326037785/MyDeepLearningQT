#include "modules/task/presentation/results_presentation.h"

namespace studio {

TaskResultsSpec anomaly_results_spec() {
    TaskResultsSpec spec;
    spec.task = "ad";
    spec.columns = {
        {"prediction", QObject::tr("Prediction"), false},
        {"target", QObject::tr("Target"), false},
        {"score", QObject::tr("Score"), true},
        {"threshold", QObject::tr("Threshold"), true},
        {"recommended", QObject::tr("Recommended"), true}
    };
    spec.metrics = {{"image_auroc", QObject::tr("Image AUROC")}};
    spec.exports = {QObject::tr("Anomaly maps and masks"), QObject::tr("Existing visualizations"),
                    QObject::tr("Available maps: %1/%2; visualizations: %3/%2."), "map_path", "maps"};
    return spec;
}

ResultFields present_result_row(const jocelin::result::ad::AdResult& record, const ResultsPresentationContext&) {
    return {{"prediction", ResultCell::text(record.ng ? "NG" : "OK")},
            {"target", record.target_class ? ResultCell::text(*record.target_class == 1 ? "NG" : "OK") : ResultCell{}},
            {"score", ResultCell::number(record.anomaly_score, 6, 'g')},
            {"threshold", ResultCell::number(record.threshold, 6, 'g')},
            {"recommended", ResultCell::number(record.recommended_threshold)}};
}

ResultPerformance present_performance(const jocelin::result::ad::AdMetrics& metrics, const ResultsPresentationContext&) {
    return {{"image_auroc", metric_value(metrics.image_auroc)}};
}

bool is_evaluated(const jocelin::result::ad::AdResult& record) {
    return record.target_class.has_value();
}

ResultExportAssets resolve_export_assets(const jocelin::result::ad::AdResult& record) {
    return {QString::fromStdString(record.map_path), QString::fromStdString(record.heatmap_path)};
}

} // namespace studio
