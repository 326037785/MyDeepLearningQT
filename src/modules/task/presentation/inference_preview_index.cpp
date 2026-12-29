#include "modules/task/presentation/inference_preview_index.h"

#include "modules/task/application/task_workspace_service.h"
#include "modules/task/presentation/result_presentation.h"
#include "modules/task/presentation/results/detection_result_presentation.h"
#include <QFileInfo>

namespace studio {

PreviewLayers InferencePreviewIndex::lookup(const TaskWorkspaceService& service,
                                           const QString& path, const QString& sample_id) const {
    PreviewLayers layers;
    const QString model_key = model_id.isEmpty() ? service.selected_model_id() : model_id;
    const QString weight_key = model_id.isEmpty() ? service.selected_weight_id() : weight_id;
    const auto* model = service.find_model(model_key);
    if (!model) { return layers; }
    const auto& classes = service.binding().classes;
    const auto classification = [&](int label, const QString& heatmap) {
        layers.overlay = QImage(heatmap);
        layers.prediction = label >= 0 && static_cast<size_t>(label) < model->classes.size()
            ? QString::fromStdString(model->classes[label].name) : QObject::tr("Unknown");
    };
    const QString key = QFileInfo(path).absoluteFilePath();
    const auto live = completed.constFind(key);
    if (live != completed.cend()) {
        if (!live->mask_path.isEmpty()) {
            // The saved mask contains accepted class indices in source coordinates.
            const QImage mask = QImage(live->mask_path).convertToFormat(QImage::Format_Grayscale8);
            const auto colors = prediction_colors(model->classes, classes);
            QVector<QRgb> palette(256, qRgb(69, 139, 240));
            for (auto it = colors.cbegin(); it != colors.cend(); ++it) {
                if (it.key() > 0 && it.key() < palette.size()) { palette[it.key()] = it.value(); }
            }
            palette[0] = 0;
            layers.overlay = QImage(mask.size(), QImage::Format_ARGB32);
            if (layers.overlay.isNull()) { return layers; }
            for (int y = 0; y < mask.height(); ++y) {
                const uchar* row = mask.constScanLine(y);
                auto* pixels = reinterpret_cast<QRgb*>(layers.overlay.scanLine(y));
                for (int x = 0; x < mask.width(); ++x) { pixels[x] = palette[row[x]]; }
            }
            hatch_prediction(layers.overlay);
        } else if (!live->heatmap_path.isEmpty()) {
            classification(live->predicted_class, live->heatmap_path);
        } else {
            layers.source_size = live->detection_size;
            for (const auto& box : live->detections) {
                layers.boxes.append(present_detection(box, model->classes, classes));
            }
        }
        return layers; // An empty prediction also supersedes the previous result.
    }

    const auto* history = service.inference_result(model_key, weight_key);
    if (!history) { return layers; }
    const std::string id = sample_id.toStdString();
    for (const auto& reference : history->samples) {
        if (reference.source_sample_id != id) { continue; }
        if (!std::visit([&](const auto& record) {
                return QFileInfo(QString::fromStdString(record.image_path)).absoluteFilePath() == key;
            }, reference.result)) { continue; }
        if (const auto* sg = std::get_if<jocelin::result::sg::SgResult>(&reference.result)) {
            layers.overlay = prediction_overlay_from_result(*sg, model->classes, classes);
        } else if (const auto* od = std::get_if<jocelin::result::od::OdResult>(&reference.result)) {
            layers.boxes = present_detections(*od, model->classes, classes);
            layers.source_size = QSize(od->source_size.width, od->source_size.height);
        } else if (const auto* ad = std::get_if<jocelin::result::ad::AdResult>(&reference.result)) {
            classification(ad->ng ? 1 : 0, QString::fromStdString(ad->heatmap_path));
        } else {
            const auto& cls = std::get<jocelin::result::cls::ClsResult>(reference.result);
            classification(cls.predicted_class, QString::fromStdString(cls.heatmap_path));
        }
        break;
    }
    return layers;
}
} // namespace studio
