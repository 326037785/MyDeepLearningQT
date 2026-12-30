#include "modules/task/presentation/prediction_presentation.h"
#include "modules/task/presentation/results/detection_result_presentation.h"

namespace studio {

PreviewLayers present_prediction(const OdPreview& live, const PresentationContext& context) {
    PreviewLayers layers;
    layers.source_size = live.source_size;
    for (const auto& box : live.detections) {
        layers.boxes.append(present_detection(box, context.model_classes, context.task_classes));
    }
    return layers;
}

PreviewLayers present_prediction(const jocelin::result::od::OdResult& saved, const PresentationContext& context) {
    PreviewLayers layers;
    layers.source_size = QSize(saved.source_size.width, saved.source_size.height);
    layers.boxes = present_detections(saved, context.model_classes, context.task_classes);
    return layers;
}

} // namespace studio
