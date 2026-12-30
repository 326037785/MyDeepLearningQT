#include "modules/task/presentation/prediction_presentation.h"

namespace studio {

PreviewLayers present_prediction(const AdPreview& live, const PresentationContext&) {
    PreviewLayers layers;
    layers.status_color = live.ng ? QColor("#D64C39") : QColor("#2EAC68");
    layers.score = QString::number(live.score, 'g', 7);
    if (!live.mask_path.isEmpty()) {
        const QImage mask = QImage(live.mask_path).convertToFormat(QImage::Format_Grayscale8);
        if (!mask.isNull()) {
            layers.mask = QImage(mask.size(), QImage::Format_ARGB32_Premultiplied);
            layers.mask.fill(QColor("#D64C39"));
            layers.mask.setAlphaChannel(QImage(mask.constBits(), mask.width(), mask.height(),
                                               mask.bytesPerLine(), QImage::Format_Alpha8));
        }
    }
    if (!live.heatmap_path.isEmpty()) {
        layers.heatmap = QImage(live.heatmap_path);
    }
    layers.prediction = live.ng ? QStringLiteral("NG") : QStringLiteral("OK");
    return layers;
}

PreviewLayers present_prediction(const jocelin::result::ad::AdResult& saved, const PresentationContext& context) {
    return present_prediction(std::get<AdPreview>(make_preview(saved).payload), context);
}

} // namespace studio
