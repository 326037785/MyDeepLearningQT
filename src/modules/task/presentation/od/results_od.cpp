#include "modules/task/presentation/results_presentation.h"
#include <metric/od/od_metric.h>

namespace studio {

TaskResultsSpec detection_results_spec() {
    TaskResultsSpec spec;
    spec.task = "od";
    spec.columns = {
        {"detections", QObject::tr("Detections"), true},
        {"true_positives", QObject::tr("TP"), true},
        {"false_positives", QObject::tr("FP"), true},
        {"false_negatives", QObject::tr("FN"), true},
        {"precision", QObject::tr("Precision"), true},
        {"recall", QObject::tr("Recall"), true},
        {"f1", QObject::tr("F1"), true},
        {"mean_matched_iou", QObject::tr("Mean matched IoU"), true}
    };
    spec.metrics = {
        {"precision", QObject::tr("Precision")},
        {"recall", QObject::tr("Recall")},
        {"f1", QObject::tr("F1")},
        {"mean_matched_iou", QObject::tr("Mean matched IoU")},
        {"true_positives", QObject::tr("True positives")},
        {"false_positives", QObject::tr("False positives")},
        {"false_negatives", QObject::tr("False negatives")},
        {"false_positives_per_negative_image", QObject::tr("FP / negative image")}
    };
    spec.exports = {QObject::tr("Detection boxes (CSV)"), {}, {}};
    spec.exports.prediction_columns = QStringList{"image_id", "sample_id", "image_name", "detection_index", "class_id", "class_name", "confidence",
            "center_x_px", "center_y_px", "width_px", "height_px", "angle_radians", "image_width_px", "image_height_px"};
    spec.exports.coordinates = "Original image pixels, origin at top-left, x right, y down; center/width/height with angle in radians. Zero detections produce no prediction rows; images lists every exported image.";
    return spec;
}

ResultFields present_result_row(const jocelin::result::od::OdResult& record, const ResultsPresentationContext&) {
    ResultFields fields = {{"detections", ResultCell::count(record.detections.size())},
                           {"true_positives", {}}, {"false_positives", {}}, {"false_negatives", {}},
                           {"precision", {}}, {"recall", {}}, {"f1", {}}, {"mean_matched_iou", {}}};
    if (record.evaluation && !record.evaluation->per_class.empty()) {
        const auto overall = record.evaluation->overall();
        fields["true_positives"] = ResultCell::count(overall.tp);
        fields["false_positives"] = ResultCell::count(overall.fp);
        fields["false_negatives"] = ResultCell::count(overall.fn);
        fields["precision"] = ResultCell::number(overall.precision());
        fields["recall"] = ResultCell::number(overall.recall());
        fields["f1"] = ResultCell::number(overall.f1());
        fields["mean_matched_iou"] = ResultCell::number(overall.mean_matched_iou());
    }
    return fields;
}

ResultPerformance present_performance(const jocelin::metric::od::OdScopeMetrics& metrics,
                                      const ResultsPresentationContext&) {
    if (!metrics.available()) {
        return {};
    }
    const auto overall = metrics.overall();
    const jocelin::metric::PRF prf = jocelin::metric::compute_prf({overall.tp, overall.fp, overall.fn});
    return {{"precision", metric_value(prf.precision)}, {"recall", metric_value(prf.recall)},
            {"f1", metric_value(prf.f1)}, {"true_positives", metric_count(overall.tp)},
            {"false_positives", metric_count(overall.fp)}, {"false_negatives", metric_count(overall.fn)},
            {"mean_matched_iou", metric_value(overall.mean_matched_iou())},
            {"false_positives_per_negative_image", metric_value(metrics.false_positives_per_negative_image())}};
}

bool is_evaluated(const jocelin::result::od::OdResult& record) {
    return record.evaluation.has_value();
}

ResultExportAssets resolve_export_assets(const jocelin::result::od::OdResult&) {
    return {};
}

} // namespace studio
