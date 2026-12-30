#include "modules/task/presentation/results_presentation.h"

#include <QDebug>
#include <QSet>

namespace studio {

TaskResultsSpec find_results_spec(const QString& task) {
    TaskResultsSpec spec;
    if (task == "cls") {
        spec = classification_results_spec();
    } else if (task == "sg") {
        spec = segmentation_results_spec();
    } else if (task == "od") {
        spec = detection_results_spec();
    } else if (task == "ad") {
        spec = anomaly_results_spec();
    } else {
        return {};
    }
    spec.columns.prepend(ResultColumnSpec{"split", QObject::tr("Split"), false, 128});
    spec.columns.prepend(ResultColumnSpec{"sample", QObject::tr("Sample"), false, 260});
    spec.columns.append(ResultColumnSpec{"inference_time_ms", QObject::tr("Time (ms)"), true});
    spec.quality_count = spec.metrics.size();
    if (!spec.metrics.isEmpty()) {
        spec.metrics.append(ResultMetricSpec{"result_count", QObject::tr("Inferred images")});
        spec.metrics.append(ResultMetricSpec{"supervised_count", QObject::tr("Evaluated images")});
        spec.metrics.append(ResultMetricSpec{"mean_time_ms", QObject::tr("Mean time (ms)"), false, 2, "ms"});
    }
    const auto valid_keys = [](const auto& fields) {
        QSet<QString> keys;
        for (const auto& field : fields) {
            if (field.key.isEmpty() || keys.contains(field.key)) {
                return false;
            }
            keys.insert(field.key);
        }
        return true;
    };
    if (spec.task != task || !valid_keys(spec.columns) || !valid_keys(spec.metrics)) {
        qWarning() << "Invalid Results specification for" << task;
        return {};
    }
    return spec;
}

ResultCell ResultCell::text(const QString& value) {
    return {value, value};
}

ResultCell ResultCell::number(std::optional<double> value, int precision, char format) {
    if (!value) {
        return {};
    }
    return {*value, QString::number(*value, format, precision)};
}

ResultCell ResultCell::count(std::optional<std::size_t> value) {
    if (!value) {
        return {};
    }
    const qulonglong count = static_cast<qulonglong>(*value);
    return {QVariant::fromValue(count), QString::number(count)};
}

ResultMetricValue metric_value(std::optional<double> value) {
    return {value ? QVariant(*value) : QVariant{}, {}};
}

ResultMetricValue metric_count(std::size_t value) {
    return {QVariant::fromValue(static_cast<qulonglong>(value)), {}};
}

bool is_evaluated(const ResultReference& reference) {
    return std::visit([](const auto& record) { return is_evaluated(record); }, reference.result);
}

ResultExportAssets resolve_export_assets(const ResultReference& reference) {
    return std::visit([](const auto& record) { return resolve_export_assets(record); }, reference.result);
}

ResultPerformance present_performance(const jocelin::inference::InferenceMetric& metrics,
                                      const ResultsPresentationContext& context) {
    return std::visit([&](const auto& value) { return present_performance(value, context); }, metrics);
}

} // namespace studio
