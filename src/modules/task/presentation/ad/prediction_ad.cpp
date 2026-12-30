#include "modules/task/presentation/prediction_presentation.h"

namespace studio {

PreviewLayers present_prediction(const AdPreview& live, const PresentationContext&) {
    PreviewLayers layers;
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
