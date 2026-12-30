#include "modules/task/presentation/prediction_presentation.h"
#include "modules/task/presentation/result_presentation.h"

namespace studio {

namespace {
constexpr QRgb fallback_color = qRgb(69, 139, 240);
}

PreviewLayers present_prediction(const SgPreview& live, const PresentationContext& context) {
    PreviewLayers layers;
    if (live.mask_path.isEmpty()) {
        return layers;
    }
    // The writer stores accepted class indices in source coordinates.
    const QImage mask = QImage(live.mask_path).convertToFormat(QImage::Format_Grayscale8);
    layers.mask = QImage(mask.size(), QImage::Format_ARGB32);
    if (layers.mask.isNull()) {
        return layers;
    }
    const auto colors = prediction_colors(context.model_classes, context.task_classes);
    QVector<QRgb> palette(256, fallback_color);
    for (auto it = colors.cbegin(); it != colors.cend(); ++it) {
        if (it.key() > 0 && it.key() < palette.size()) {
            palette[it.key()] = it.value();
        }
    }
    palette[0] = 0;
    for (int y = 0; y < mask.height(); ++y) {
        const uchar* row = mask.constScanLine(y);
        QRgb* pixels = reinterpret_cast<QRgb*>(layers.mask.scanLine(y));
        for (int x = 0; x < mask.width(); ++x) {
            pixels[x] = palette[row[x]];
        }
    }
    hatch_prediction(layers.mask);
    return layers;
}

PreviewLayers present_prediction(const jocelin::result::sg::SgResult& saved, const PresentationContext& context) {
    PreviewLayers layers;
    layers.mask = prediction_overlay_from_result(saved, context.model_classes, context.task_classes, fallback_color);
    return layers;
}

} // namespace studio
