#pragma once

#include "modules/workflow/model/workflow.h"

#include <array>
#include <set>

namespace studio {

// Only settings that vary between registered models need a whitelist.
// Batch size, save interval, output directory and device are shared.
enum class TrainingField {
    ImageSize, SquareSize, PatchSize, StepSize, Epochs, LearningRate,
    Workers, WeightDecay, Optimizer, Scheduler, Augment
};

inline constexpr std::array<int, 3> detection_input_sizes{320, 640, 960};

inline bool training_uses_fit(jocelin::config::ToolType task, jocelin::config::ModelScale scale, int index) {
    return task == jocelin::config::ToolType::Ad && scale == jocelin::config::ModelScale::S &&
           (index == 0 || index == 1);
}

inline bool training_uses_fit(const TaskNodeConfig& task) {
    return training_uses_fit(jocelin::config::tool_type_from_string(task.task),
                             jocelin::config::model_scale_from_string(task.model_scale), task.model_index);
}

inline int training_epochs(const TaskNodeConfig& task) {
    return training_uses_fit(task) ? 1 : task.training.epochs;
}

inline const std::set<TrainingField>& training_fields(const TaskNodeConfig& task) {
    using F = TrainingField;
    static const std::set<F> classification{
        F::ImageSize, F::Epochs, F::LearningRate, F::Workers, F::WeightDecay, F::Optimizer, F::Scheduler, F::Augment};
    static const std::set<F> segmentation{
        F::ImageSize, F::PatchSize, F::StepSize, F::Epochs, F::LearningRate, F::Workers,
        F::WeightDecay, F::Optimizer, F::Scheduler, F::Augment};
    static const std::set<F> detection{
        F::SquareSize, F::Epochs, F::LearningRate, F::Workers, F::WeightDecay, F::Optimizer, F::Scheduler, F::Augment};
    static const std::set<F> efficient_ad{F::ImageSize, F::Epochs};
    static const std::set<F> patch_core{F::ImageSize};
    static const std::set<F> none;
    if (task.task == "cls") {
        return classification;
    }
    if (task.task == "sg") {
        return segmentation;
    }
    if (task.task == "od") {
        return detection;
    }
    if (task.task == "ad") {
        if (training_uses_fit(task)) {
            return patch_core;
        }
        if (task.model_scale == "n" && task.model_index == 0) {
            return efficient_ad;
        }
    }
    return none;
}

} // namespace studio
