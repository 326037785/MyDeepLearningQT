#pragma once

#include "modules/workflow/model/workflow.h"
#include <QImage>
#include <map>
#include <optional>
#include <stdexcept>

namespace studio {

inline std::optional<std::vector<int>> class_permutation(
    const std::vector<jocelin::model::ModelClass>& source,
    const std::vector<jocelin::model::ModelClass>& destination,
    bool use_ids = false)
{
    if (source.empty() || source.size() != destination.size()) {
        return std::nullopt;
    }
    std::map<std::string, int> destination_labels;
    for (size_t label = 0; label < destination.size(); ++label) {
        const std::string& key = use_ids ? destination[label].id : destination[label].name;
        if (key.empty() || !destination_labels.emplace(key, static_cast<int>(label)).second) {
            return std::nullopt;
        }
    }
    std::vector<int> labels;
    labels.reserve(source.size());
    for (const auto& value : source) {
        const auto found = destination_labels.find(use_ids ? value.id : value.name);
        if (found == destination_labels.end()) {
            return std::nullopt;
        }
        labels.push_back(found->second);
        destination_labels.erase(found);
    }
    return labels;
}

inline bool accepts_image_count(const std::string& task, const TaskSampleBinding& sample) {
    return task != "od" || sample.image_paths.size() == 1;
}

// Map node labels into the model's class order for both prediction and re-evaluation.
inline std::optional<std::vector<int>> inference_labels(
    const std::vector<jocelin::model::ModelClass>& classes,
    const jocelin::model::ModelEntry& model)
{
    auto labels = class_permutation(classes, model.classes);
    if (labels && model.task == jocelin::config::ToolType::Sg && labels->front() != 0) {
        return std::nullopt;
    }
    return labels;
}

inline void remap_labels(int& class_label, std::vector<jocelin::geo::Region>& regions,
                  std::vector<jocelin::meta::BboxComp>& boxes, const std::vector<int>& labels) {
    if (class_label >= 0) {
        class_label = labels.at(static_cast<size_t>(class_label));
    }
    for (auto& region : regions) {
        for (auto& run : region.vRun) {
            run.label = labels.at(static_cast<size_t>(run.label));
        }
    }
    for (auto& box : boxes) {
        box.class_label = labels.at(static_cast<size_t>(box.class_label));
    }
}

inline jocelin::geo::Region training_mask_region(const std::string& path) {
    if (path.empty()) { return {}; }
    const QImage source(QString::fromStdString(path));
    if (source.isNull()) {
        throw std::runtime_error("cannot read training exclusion mask: " + path);
    }
    const QImage mask = source.convertToFormat(QImage::Format_Grayscale8);
    return jocelin::geo::binary_image_to_region_simd_omp({mask.constBits(),
        mask.height(), mask.width(), static_cast<size_t>(mask.bytesPerLine())});
}

} // namespace studio
