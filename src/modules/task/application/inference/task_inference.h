#pragma once

#include "modules/workflow/model/workflow.h"
#include <inference/inference_service.h>
#include <array>

namespace studio {
// Patch mode, size and stride recorded for one model when its run was submitted
// to Core. Sizes follow Core and are ordered (height, width).
struct ModelPatchSettings {
    bool by_patch = false;
    std::array<int, 2> patch_size{512, 512};
    std::array<int, 2> step_size{512, 512};
};

void configure_inference_output(jocelin::inference::InferenceRequest& request,
    const std::string& output, const ModelPatchSettings& patch, PatchRepairMode repair);

jocelin::inference::InferenceMetric scope_metrics(const std::string& task,
    const jocelin::model::ModelEntry* model, const std::vector<const ResultReference*>& selected);

} // namespace studio
