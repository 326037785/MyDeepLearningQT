#include "modules/task/presentation/results_presentation.h"

namespace studio {

TaskResultsSpec classification_results_spec() {
    TaskResultsSpec spec;
    spec.task = "cls";
    spec.columns = {
        {"prediction", QObject::tr("Prediction"), false},
        {"target", QObject::tr("Target"), false},
        {"confidence", QObject::tr("Confidence"), true},
        {"accuracy", QObject::tr("Accuracy"), true}
    };
    spec.metrics = {
        {"accuracy", QObject::tr("Accuracy")},
        {"precision", QObject::tr("Precision")},
        {"recall", QObject::tr("Recall")},
        {"f1", QObject::tr("F1")}
    };
    spec.exports = {{}, QObject::tr("Existing heatmaps"), QObject::tr("Available heatmaps: %1/%2.")};
    spec.exports.result_columns = QStringList{"predicted_class_id", "target_class_id"};
    spec.exports.class_metadata.insert("rejected_prediction_index", -1);
    return spec;
}

ResultFields present_result_row(const jocelin::result::cls::ClsResult& record,
                                const ResultsPresentationContext& context) {
    const auto class_name = [&](int label) {
        if (label < 0) {
            return QObject::tr("Unknown");
        }
        if (static_cast<size_t>(label) < context.classes.size()) {
            return QString::fromStdString(context.classes[label].name);
        }
        return QObject::tr("Class %1").arg(label);
    };
    ResultCell target;
    std::optional<double> accuracy;
    if (record.target_class) {
        const int label = *record.target_class;
        target = ResultCell::text(class_name(label));
        const int count = static_cast<int>(context.classes.size());
        if (label >= 0 && label < count && record.predicted_class >= -1 && record.predicted_class < count) {
            accuracy = record.predicted_class == label ? 1.0 : 0.0;
        }
    }
    return {{"prediction", ResultCell::text(class_name(record.predicted_class))},
            {"target", target}, {"confidence", ResultCell::number(record.confidence)},
            {"accuracy", ResultCell::number(accuracy)}};
}

ResultPerformance present_performance(const jocelin::metric::cls::ClsScopeMetrics& metrics,
                                      const ResultsPresentationContext&) {
    if (!metrics.available) {
        return {};
    }
    return {{"accuracy", metric_value(metrics.accuracy)}, {"precision", metric_value(metrics.precision)},
            {"recall", metric_value(metrics.recall)}, {"f1", metric_value(metrics.f1)}};
}

bool is_evaluated(const jocelin::result::cls::ClsResult& record) {
    return record.target_class.has_value();
}

ResultExportAssets resolve_export_assets(const jocelin::result::cls::ClsResult& record) {
    return {{}, QString::fromStdString(record.heatmap_path)};
}

} // namespace studio
