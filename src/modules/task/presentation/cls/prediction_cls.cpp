#include "modules/task/presentation/prediction_presentation.h"

namespace studio {

PreviewLayers present_prediction(const ClsPreview& live, const PresentationContext& context) {
    PreviewLayers layers;
    if (!live.heatmap_path.isEmpty()) {
        layers.heatmap = QImage(live.heatmap_path);
    }
    const int label = live.predicted_class;
    layers.prediction = label >= 0 && static_cast<size_t>(label) < context.model_classes.size()
        ? QString::fromStdString(context.model_classes[label].name) : QObject::tr("Unknown");
    return layers;
}

PreviewLayers present_prediction(const jocelin::result::cls::ClsResult& saved, const PresentationContext& context) {
    return present_prediction(std::get<ClsPreview>(make_preview(saved).payload), context);
}

} // namespace studio
