#include "modules/task/integration/exchange/results_export.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QUuid>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace studio {
namespace {

QString number(double value) {
    return std::isfinite(value) ? QString::number(value, 'g', std::numeric_limits<double>::max_digits10) : QString{};
}

QString number(const std::optional<double>& value) {
    return value ? number(*value) : QString{};
}

QString csv_cell(const QVariant& value) {
    QString text;
    if (value.type() == QVariant::Double) {
        text = number(value.toDouble());
    } else {
        text = value.toString();
        // Quoting alone does not stop spreadsheet formula interpretation of names.
        if (value.type() == QVariant::String && !text.isEmpty() &&
            (QStringLiteral("=+-@\t\r\n").contains(text.front()) ||
             (!text.trimmed().isEmpty() && QStringLiteral("=+-@").contains(text.trimmed().front())))) {
            text.prepend('\'');
        }
    }
    text.replace('"', "\"\"");
    return '"' + text + '"';
}

void csv_row(QIODevice& file, const QVector<QVariant>& values) {
    QStringList cells;
    for (const QVariant& value : values) {
        cells.append(csv_cell(value));
    }
    const QByteArray bytes = (cells.join(',') + "\r\n").toUtf8();
    if (file.write(bytes) != bytes.size()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
}

void open_csv(QSaveFile& file, const QStringList& headers) {
    if (!file.open(QIODevice::WriteOnly) || file.write("\xEF\xBB\xBF", 3) != 3) {
        throw std::runtime_error(file.errorString().toStdString());
    }
    QVector<QVariant> values;
    for (const QString& header : headers) {
        values.append(header);
    }
    csv_row(file, values);
}

void commit(QSaveFile& file) {
    if (!file.commit()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
}

void write_json(const QString& path, const QJsonObject& object) {
    QSaveFile file(path);
    const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
        throw std::runtime_error((path + ": " + file.errorString()).toStdString());
    }
    commit(file);
}

QString copy_artifact(const QDir& root, const QString& source, const QString& folder, const QString& id) {
    const QFileInfo info(source);
    if (source.isEmpty() || !info.isFile()) {
        throw std::runtime_error(QString("Missing requested artifact for %1: %2").arg(id, source).toStdString());
    }
    const QString relative = folder + '/' + id + (info.suffix().isEmpty() ? QString{} : '.' + info.suffix());
    if (!root.mkpath(folder) || !QFile::copy(source, root.filePath(relative))) {
        throw std::runtime_error(QString("Cannot copy %1 to %2").arg(source, relative).toStdString());
    }
    return relative;
}

QString class_name(const ResultsExportRequest& request, int index) {
    if (index < 0) {
        return QStringLiteral("Unknown");
    }
    if (static_cast<size_t>(index) < request.classes.size()) {
        return QString::fromStdString(request.classes[static_cast<size_t>(index)].name);
    }
    return QString{};
}

void write_performance(const ResultsExportRequest& request, const QDir& root) {
    QSaveFile file(root.filePath("performance.csv"));
    open_csv(file, {"metric", "value", "unit"});
    const auto add = [&file](const QString& key, const QString& value, const QString& unit = QString{}) {
        csv_row(file, {key, value, unit});
    };
    add("task", request.task);
    add("model_id", request.model_id);
    add("weight_id", request.weight_id);
    add("scope", request.scope);
    add("filters", QString::fromUtf8(QJsonDocument(request.filters).toJson(QJsonDocument::Compact)));
    add("inferred_images", QString::number(static_cast<qulonglong>(request.rows.size())), "images");
    size_t evaluated = 0;
    size_t timed = 0;
    double total_ms = 0;
    for (const ResultsExportRow& row : request.rows) {
        evaluated += std::visit([](const auto& value) {
            using Result = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<Result, jocelin::result::ad::AdResult>) {
                return false;
            } else if constexpr (std::is_same_v<Result, jocelin::result::cls::ClsResult>) {
                return value.target_class.has_value();
            } else if constexpr (std::is_same_v<Result, jocelin::result::sg::SgResult>) {
                return value.metrics.available;
            } else {
                return value.evaluation.has_value();
            }
        }, row.reference.result);
        if (row.reference.inference_time_ms) {
            ++timed;
            total_ms += *row.reference.inference_time_ms;
        }
    }
    add("evaluated_images", QString::number(static_cast<qulonglong>(evaluated)), "images");
    add("timed_images", QString::number(static_cast<qulonglong>(timed)), "images");
    add("mean_time_ms", timed ? number(total_ms / timed) : QString{}, "ms");
    add("time_definition", "Per-image batch average recorded at inference; not an individually measured image latency.");
    std::visit([&](const auto& metric) {
        using Metric = std::decay_t<decltype(metric)>;
        if constexpr (std::is_same_v<Metric, jocelin::result::ad::AdMetrics>) {
            if (metric.image_auroc) { add("image_auroc", number(metric.image_auroc)); }
        } else if constexpr (std::is_same_v<Metric, jocelin::metric::cls::ClsScopeMetrics>) {
            add("accuracy", metric.available ? number(metric.accuracy) : QString{});
            add("precision", metric.available ? number(metric.precision) : QString{});
            add("recall", metric.available ? number(metric.recall) : QString{});
            add("f1", metric.available ? number(metric.f1) : QString{});
        } else if constexpr (std::is_same_v<Metric, jocelin::metric::sg::SgMetrics>) {
            add("mean_iou", metric.available ? number(metric.mean_iou) : QString{});
            add("precision", metric.available ? number(metric.precision) : QString{});
            add("recall", metric.available ? number(metric.recall) : QString{});
            add("f1", metric.available ? number(metric.f1) : QString{});
            add("foreground_ratio", number(metric.prediction.foreground_ratio()));
            add("mean_confidence", number(metric.prediction.mean_confidence()));
            for (size_t index = 0; index < metric.per_class_iou.size(); ++index) {
                add(QString("class_%1_iou").arg(static_cast<qulonglong>(index)), number(metric.per_class_iou[index]));
                add(QString("class_%1_name").arg(static_cast<qulonglong>(index)), class_name(request, static_cast<int>(index)));
            }
        } else {
            const auto overall = metric.overall();
            const jocelin::metric::PRF prf = jocelin::metric::compute_prf({overall.tp, overall.fp, overall.fn});
            add("precision", metric.available() ? number(prf.precision) : QString{});
            add("recall", metric.available() ? number(prf.recall) : QString{});
            add("f1", metric.available() ? number(prf.f1) : QString{});
            add("true_positives", metric.available() ? QString::number(static_cast<qulonglong>(overall.tp)) : QString{});
            add("false_positives", metric.available() ? QString::number(static_cast<qulonglong>(overall.fp)) : QString{});
            add("false_negatives", metric.available() ? QString::number(static_cast<qulonglong>(overall.fn)) : QString{});
            add("mean_matched_iou", metric.available() ? number(overall.mean_matched_iou()) : QString{});
            add("false_positives_per_negative_image", metric.available() ? number(metric.false_positives_per_negative_image()) : QString{});
        }
    }, request.metrics);
    commit(file);
}

} // namespace

QString export_results_package(const ResultsExportRequest& request, const QString& parent_directory) {
    if (request.rows.empty()) {
        throw std::runtime_error("No inference results match the export scope.");
    }
    QTemporaryDir staging(QDir(parent_directory).filePath(".results-export-XXXXXX"));
    if (!staging.isValid()) {
        throw std::runtime_error(staging.errorString().toStdString());
    }
    const QDir root(staging.path());
    QSaveFile results(root.filePath("results.csv"));
    QStringList headers = {"image_id", "sample_id", "image_name", "model_id", "weight_id"};
    headers.append(request.columns);
    if (request.task == "cls") {
        headers.append({"predicted_class_id", "target_class_id"});
    }
    if (request.predictions && request.task == "sg") {
        headers.append("mask_path");
    } else if (request.predictions && request.task == "ad") {
        headers.append("map_path");
    }
    if (request.visualizations) {
        headers.append("visualization_path");
    }
    if (request.results) {
        open_csv(results, headers);
    }
    QSaveFile predictions(root.filePath("predictions.csv"));
    if (request.predictions && request.task == "od") {
        open_csv(predictions, {"image_id", "sample_id", "image_name", "detection_index", "class_id", "class_name", "confidence",
            "center_x_px", "center_y_px", "width_px", "height_px", "angle_radians", "image_width_px", "image_height_px"});
    }
    QJsonArray images;
    for (const ResultsExportRow& row : request.rows) {
        const QString sample_id = QString::fromStdString(row.reference.source_sample_id);
        const QString filename = std::visit([](const auto& value) { return QFileInfo(QString::fromStdString(value.image_path)).fileName(); }, row.reference.result);
        QVector<QVariant> values = {row.image_id, sample_id, filename, request.model_id, request.weight_id};
        values += row.values;
        QJsonObject image{{"image_id", row.image_id}, {"sample_id", sample_id}, {"image_name", filename}};
        std::visit([&](const auto& value) {
            using Result = std::decay_t<decltype(value)>;
            QJsonObject parameters;
            if constexpr (!std::is_same_v<Result, jocelin::result::ad::AdResult>) {
                parameters.insert("confidence_threshold", value.confidence_threshold);
            }
            if constexpr (std::is_same_v<Result, jocelin::result::sg::SgResult>) {
                image.insert("image_width", value.image_width);
                image.insert("image_height", value.image_height);
                parameters.insert("morph_kernel_size", value.morph_kernel_size);
                parameters.insert("morph_iterations", value.morph_iterations);
                parameters.insert("min_component_area", value.min_component_area);
                parameters.insert("max_component_area", QString::number(value.max_component_area));
                parameters.insert("aspect_ratio_range", QJsonArray{value.aspect_ratio_range.low, value.aspect_ratio_range.high});
                parameters.insert("min_component_confidence", value.min_component_confidence);
                if (request.predictions) {
                    const QString path = copy_artifact(root, QString::fromStdString(value.mask_path), "masks", row.image_id);
                    values.append(path);
                    image.insert("mask_path", path);
                }
                if (request.visualizations) {
                    const QString path = copy_artifact(root, QString::fromStdString(value.visualization_path), "visualizations", row.image_id);
                    values.append(path);
                    image.insert("visualization_path", path);
                }
            } else if constexpr (std::is_same_v<Result, jocelin::result::cls::ClsResult>) {
                values.append(value.predicted_class);
                values.append(value.target_class ? QVariant(*value.target_class) : QVariant{});
                if (request.visualizations) {
                    const QString path = copy_artifact(root, QString::fromStdString(value.heatmap_path), "visualizations", row.image_id);
                    values.append(path);
                    image.insert("visualization_path", path);
                    if (value.heatmap_class) {
                        image.insert("heatmap_class_id", *value.heatmap_class);
                    }
                }
            } else if constexpr (std::is_same_v<Result, jocelin::result::ad::AdResult>) {
                parameters.insert("threshold", value.threshold);
                parameters.insert("strategy", int(value.strategy));
                image.insert("ng", value.ng);
                image.insert("score", value.anomaly_score);
                if (request.predictions) {
                    const QString path = copy_artifact(root, QString::fromStdString(value.map_path), "maps", row.image_id);
                    values.append(path);
                    image.insert("map_path", path);
                }
                if (request.visualizations) {
                    const QString path = copy_artifact(root, QString::fromStdString(value.heatmap_path), "visualizations", row.image_id);
                    values.append(path);
                    image.insert("visualization_path", path);
                }
            } else {
                image.insert("image_width", value.source_size.width);
                image.insert("image_height", value.source_size.height);
                parameters.insert("nms_iou_threshold", value.nms_iou_threshold ? QJsonValue(*value.nms_iou_threshold) : QJsonValue(QJsonValue::Null));
                parameters.insert("max_detections", value.max_detections);
                if (request.predictions) {
                    for (size_t index = 0; index < value.detections.size(); ++index) {
                        const auto& detection = value.detections[index];
                        csv_row(predictions, {row.image_id, sample_id, filename, QVariant::fromValue(static_cast<qulonglong>(index)),
                            detection.class_label, class_name(request, detection.class_label),
                            detection.score ? QVariant(static_cast<double>(*detection.score)) : QVariant{},
                            detection.box.cx(), detection.box.cy(), detection.box.w(), detection.box.h(), detection.box.theta,
                            value.source_size.width, value.source_size.height});
                    }
                }
            }
            image.insert("recorded_parameters", parameters);
        }, row.reference.result);
        if (request.results) {
            csv_row(results, values);
        }
        if (request.predictions || request.visualizations) {
            images.append(image);
        }
    }
    if (request.results) {
        commit(results);
    }
    if (request.predictions && request.task == "od") {
        commit(predictions);
    }
    if (request.performance) {
        write_performance(request, root);
    }
    if (request.predictions || request.visualizations) {
        if (!root.mkpath("meta")) {
            throw std::runtime_error("Cannot create export metadata directory.");
        }
        QJsonArray classes;
        for (size_t index = 0; index < request.classes.size(); ++index) {
            classes.append(QJsonObject{{"index", static_cast<int>(index)},
                {"name", QString::fromStdString(request.classes[index].name)}});
        }
        QJsonObject mapping{{"classes", classes}};
        if (request.task == "sg") {
            mapping.insert("background_index", 0);
            mapping.insert("mask_encoding", "8-bit single-channel PNG; pixel value is the class index after component filtering, in original-image coordinates.");
        } else if (request.task == "cls") {
            mapping.insert("rejected_prediction_index", -1);
        }
        write_json(root.filePath("meta/classes.json"), mapping);
        QJsonObject metadata{{"schema_version", 1}, {"task", request.task}, {"model_name", request.model_name},
            {"model_id", request.model_id}, {"weight_id", request.weight_id}, {"weight_format", request.weight_format},
            {"scope", request.scope}, {"filters", request.filters}, {"images", images},
            {"parameters_note", "Recorded per-image parameters only. Results may originate from multiple inference runs."},
            {"time_definition", "Per-image batch average recorded at inference, in milliseconds."}};
        if (request.task == "od") {
            metadata.insert("coordinates", "Original image pixels, origin at top-left, x right, y down; center/width/height with angle in radians. Zero detections produce no prediction rows; images lists every exported image.");
        }
        write_json(root.filePath("meta/inference.json"), metadata);
    }
    const QString directory_name = request.task.toUpper() + "_Results_" +
        QDateTime::currentDateTimeUtc().toString("yyyyMMdd_HHmmss") + '_' + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    const QString destination = QDir(parent_directory).filePath(directory_name);
    if (!QDir().rename(staging.path(), destination)) {
        throw std::runtime_error("Cannot publish completed export directory.");
    }
    staging.setAutoRemove(false);
    return destination;
}

} // namespace studio
