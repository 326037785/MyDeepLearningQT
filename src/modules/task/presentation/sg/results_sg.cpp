#include "modules/task/presentation/results_presentation.h"

namespace studio {

TaskResultsSpec segmentation_results_spec() {
    TaskResultsSpec spec;
    spec.task = "sg";
    spec.columns = {
        {"mean_iou", QObject::tr("Mean IoU"), true, 150, true},
        {"precision", QObject::tr("Precision"), true},
        {"recall", QObject::tr("Recall"), true},
        {"f1", QObject::tr("F1"), true},
        {"area", QObject::tr("Area (px)"), true},
        {"confidence", QObject::tr("Confidence"), true}
    };
    spec.metrics = {
        {"mean_iou", QObject::tr("Mean IoU"), true},
        {"precision", QObject::tr("Precision")},
        {"recall", QObject::tr("Recall")},
        {"f1", QObject::tr("F1")},
        {"foreground_ratio", QObject::tr("Foreground ratio")},
        {"mean_confidence", QObject::tr("Mean confidence")}
    };
    spec.exports = {QObject::tr("Prediction masks"), QObject::tr("Existing visualizations"),
                    QObject::tr("Available masks: %1/%2; visualizations: %3/%2."), "mask_path", "masks"};
    spec.exports.class_metadata.insert("background_index", 0);
    spec.exports.class_metadata.insert("mask_encoding", "8-bit single-channel PNG; pixel value is the class index after component filtering, in original-image coordinates.");
    return spec;
}

ResultFields present_result_row(const jocelin::result::sg::SgResult& record, const ResultsPresentationContext&) {
    const auto& metrics = record.metrics;
    const auto supervised = [&](double value) {
        return metrics.available ? ResultCell::number(value) : ResultCell{};
    };
    return {{"mean_iou", supervised(metrics.mean_iou)}, {"precision", supervised(metrics.precision)},
            {"recall", supervised(metrics.recall)}, {"f1", supervised(metrics.f1)},
            {"area", ResultCell::count(static_cast<std::size_t>(record.predicted_area))},
            {"confidence", ResultCell::number(metrics.prediction.mean_confidence())}};
}

ResultPerformance present_performance(const jocelin::metric::sg::SgMetrics& metrics,
                                      const ResultsPresentationContext& context) {
    ResultPerformance fields;
    fields.insert("foreground_ratio", metric_value(metrics.prediction.foreground_ratio()));
    fields.insert("mean_confidence", metric_value(metrics.prediction.mean_confidence()));
    if (metrics.available) {
        fields.insert("mean_iou", metric_value(metrics.mean_iou));
        fields.insert("precision", metric_value(metrics.precision));
        fields.insert("recall", metric_value(metrics.recall));
        fields.insert("f1", metric_value(metrics.f1));
    }
    if (context.classes.size() == metrics.per_class_iou.size()) {
        QStringList ious;
        for (size_t i = 0; i < context.classes.size(); ++i) {
            ious.append(QString::fromStdString(context.classes[i].name) + "  " +
                        ResultCell::number(metrics.per_class_iou[i]).display);
        }
        fields["mean_iou"].tooltip = ious.join(QChar('\n'));
    }
    return fields;
}

bool is_evaluated(const jocelin::result::sg::SgResult& record) {
    return record.metrics.available;
}

ResultExportAssets resolve_export_assets(const jocelin::result::sg::SgResult& record) {
    return {QString::fromStdString(record.mask_path), QString::fromStdString(record.visualization_path)};
}

} // namespace studio
