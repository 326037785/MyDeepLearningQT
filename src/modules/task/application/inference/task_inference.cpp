#include "modules/task/application/inference/task_inference.h"

#include <segmentation/sg_preprocessor.h>
#include <metric/ad/ad_metric.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace studio {

void configure_inference_output(jocelin::inference::InferenceRequest& request,
    const std::string& output, const ModelPatchSettings& patch, PatchRepairMode repair) {
    using jocelin::config::ToolType;
    jocelin::config::AiConfig& backend = request.config;
    if (backend.tool_type != ToolType::Sg) {
        backend.morph_kernel_size = 5;
        if (backend.tool_type == ToolType::Ad) {
            request.anomaly_output_directory = output;
        } else if (backend.tool_type == ToolType::Cls) {
            request.classification_result.save_dir = output;
        }
        return;
    }
    request.segmentation_result.save_dir = output;
    request.segmentation_result.save_option = jocelin::result::sg::SaveOption::ResultWithHeatmap;
    request.segmentation_result.save_color_mask = true;
    if (backend.morph_radius < 1 ||
        backend.morph_radius > (std::numeric_limits<int>::max() - 1) / 2) {
        throw std::runtime_error("morphology radius is out of range");
    }
    backend.morph_kernel_size = 2 * backend.morph_radius + 1;
    if (!patch.by_patch) { return; }
    backend.by_patch = true;
    backend.patch_size = patch.patch_size;
    jocelin::seg_net::SgPreprocessor::canonicalize_patch_size(backend);
    backend.step_size = backend.patch_size;
    backend.patch_repair_min_run = 32;
    switch (repair) {
    case PatchRepairMode::Light:
        backend.patch_repair_width = {16, 16};
        break;
    case PatchRepairMode::Medium:
        backend.patch_repair_width = {32, 32};
        break;
    case PatchRepairMode::Strong:
        for (int axis = 0; axis < 2; ++axis) {
            const int extent = backend.patch_size[axis];
            // Keep Strong at least as wide as Medium on small windows.
            backend.patch_repair_width[axis] = std::max(32, static_cast<int>(std::lround(0.20 * extent)));
        }
        break;
    }
}

jocelin::inference::InferenceMetric scope_metrics(const std::string& task,
    const jocelin::model::ModelEntry* model, const std::vector<const ResultReference*>& selected) {
    if (task == "ad") {
        std::vector<std::pair<double, int>> observations;
        for (const auto* entry : selected) {
            const auto& result = std::get<jocelin::result::ad::AdResult>(entry->result);
            if (result.target_class) {
                observations.emplace_back(result.anomaly_score, *result.target_class);
            }
        }
        return jocelin::result::ad::AdMetrics{jocelin::metric::ad::auroc(std::move(observations))};
    }
    if (task == "cls") {
        if (!model || model->classes.empty() || selected.empty()) {
            return jocelin::metric::cls::ClsScopeMetrics{};
        }
        jocelin::metric::cls::ClsAccumulator accumulator(static_cast<int>(model->classes.size()));
        for (const auto* entry : selected) {
            const auto& value = std::get<jocelin::result::cls::ClsResult>(entry->result);
            if (value.target_class) {
                accumulator.update(value.predicted_class, *value.target_class);
            }
        }
        return std::move(accumulator).result();
    }
    if (task == "sg") {
        jocelin::metric::sg::SgAccumulator accumulator;
        for (const auto* entry : selected) {
            accumulator.update(std::get<jocelin::result::sg::SgResult>(entry->result).metrics);
        }
        return std::move(accumulator).result();
    }
    if (task == "od") {
        jocelin::metric::od::OdScopeMetrics scope;
        for (const auto* entry : selected) {
            const auto& value = std::get<jocelin::result::od::OdResult>(entry->result);
            if (value.evaluation) {
                scope.update(*value.evaluation);
            }
        }
        return scope;
    }
    throw std::invalid_argument("unsupported Task for inference metrics");
}

} // namespace studio
