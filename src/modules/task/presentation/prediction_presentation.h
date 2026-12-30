#pragma once

#include "modules/task/application/inference_preview.h"
#include "modules/task/presentation/preview_layers.h"
#include "modules/workflow/model/workflow.h"

namespace studio {

struct PresentationContext {
    const std::vector<jocelin::model::ModelClass>& model_classes;
    const std::vector<AnnotationClass>& task_classes;
};

PreviewLayers present_prediction(const ClsPreview& live, const PresentationContext& context);
PreviewLayers present_prediction(const jocelin::result::cls::ClsResult& saved, const PresentationContext& context);

PreviewLayers present_prediction(const SgPreview& live, const PresentationContext& context);
PreviewLayers present_prediction(const jocelin::result::sg::SgResult& saved, const PresentationContext& context);

PreviewLayers present_prediction(const OdPreview& live, const PresentationContext& context);
PreviewLayers present_prediction(const jocelin::result::od::OdResult& saved, const PresentationContext& context);

PreviewLayers present_prediction(const AdPreview& live, const PresentationContext& context);
PreviewLayers present_prediction(const jocelin::result::ad::AdResult& saved, const PresentationContext& context);

} // namespace studio
