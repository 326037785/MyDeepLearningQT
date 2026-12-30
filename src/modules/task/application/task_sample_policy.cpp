#include "modules/task/application/task_sample_policy.h"
#include "modules/workflow/model/workflow.h"

#include "modules/task/application/annotation/classification_annotation_state.h"
#include "modules/task/application/annotation/segmentation_annotation_state.h"
#include "modules/task/application/task_dataset_binding.h"

#include <QObject>
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace studio {

bool SplitEligibility::allows(const std::string& split) const {
    if (split == "train") {
        return allowed[0];
    }
    if (split == "validation") {
        return allowed[1];
    }
    if (split == "test") {
        return allowed[2];
    }
    return split == "unassigned" && allowed[2];
}

void SplitEligibility::require(const std::string& split) const {
    if (!allows(split)) {
        throw std::invalid_argument(reason.toStdString());
    }
}

TaskSamplePolicy::TaskSamplePolicy(const std::string& task) {
    if (task == "cls") {
        target_ = Target::Image;
    } else if (task == "ad") {
        target_ = Target::Image;
        anomaly_ = true;
    } else if (task == "sg") {
        target_ = Target::Regions;
    } else if (task == "od") {
        target_ = Target::Boxes;
    }
}

TaskSplitStats TaskSamplePolicy::split_stats(const TaskDatasetBinding& binding) const {
    TaskSplitStats stats;
    for (const auto& sample : binding.samples) {
        if (!sample.selected) { continue; }
        const std::string split = normalized_split(sample.split);
        if (split == "train") {
            ++stats.train;
        } else if (split == "validation") {
            ++stats.validation;
        } else {
            ++stats.test;
        }
    }
    if (stats.validation == 0 && stats.train > 0) {
        stats.derived_validation = stats.train == 1
            ? 1 : std::max(1, static_cast<int>(
                std::lround(stats.train * 0.20)));
        if (anomaly_) {
            if (stats.train == 1) { stats.derived_validation = 0; }
            stats.train -= stats.derived_validation;
        } else {
            stats.shared_validation = stats.derived_validation;
        }
    }
    return stats;
}

void TaskSamplePolicy::refresh_target(const TaskDatasetBinding& binding, TaskSampleBinding& sample) const {
    if (anomaly_) {
        if (sample.class_label < 0 && sample.regions.empty()) {
            sample.class_label = 0;
            sample.annotation_state = "annotated";
        }
    } else if (target_ == Target::Image) {
        refresh_classification_annotation(binding.classes, sample);
    } else if (target_ == Target::Regions) {
        refresh_segmentation_annotation(binding.classes, sample);
    }
}

std::vector<int> TaskSamplePolicy::filterable_classes(std::size_t class_count) const {
    std::vector<int> labels;
    if (target_ != Target::Unsupported) {
        for (std::size_t i = target_ == Target::Regions ? 1 : 0; i < class_count; ++i) {
            labels.push_back(static_cast<int>(i));
        }
    }
    return labels;
}

int TaskSamplePolicy::image_label(const TaskSampleBinding& sample) const {
    // AD persists region_file. A defect region identifies NG even without an image label.
    if (anomaly_ && !sample.regions.empty()) {
        return 1;
    }
    return sample.class_label;
}

// Filtering can stop on the first hit. Smart Split collects all distinct labels.
template<class Visitor>
bool TaskSamplePolicy::visit_labels(const TaskSampleBinding& sample, Visitor visit) const {
    if (sample.annotation_state != "annotated") {
        return false;
    }
    switch (target_) {
    case Target::Image: {
        const int label = image_label(sample);
        return label >= 0 && visit(label);
    }
    case Target::Boxes:
        for (const auto& box : sample.bbox_comps) {
            if (box.class_label >= 0 && visit(box.class_label)) {
                return true;
            }
        }
        break;
    case Target::Regions:
        for (const auto& region : sample.regions) {
            for (const auto& run : region.vRun) {
                if (run.label > 0 && visit(run.label)) {
                    return true;
                }
            }
        }
        break;
    case Target::Unsupported:
        break;
    }
    return false;
}

bool TaskSamplePolicy::matches_class(const TaskSampleBinding& sample, const QSet<int>& labels) const {
    return labels.isEmpty() || visit_labels(sample, [&](int label) { return labels.contains(label); });
}

std::vector<int> TaskSamplePolicy::sample_classes(const TaskSampleBinding& sample, std::size_t class_count) const {
    std::set<int> present;
    visit_labels(sample, [&](int label) {
        if (static_cast<std::size_t>(label) < class_count) {
            present.insert(label);
        }
        return false;
    });
    return {present.begin(), present.end()};
}

std::string TaskSamplePolicy::split_stratum(const TaskSampleBinding& sample) const {
    if (target_ == Target::Unsupported) {
        throw std::invalid_argument("Unsupported sample task");
    }
    if (target_ == Target::Image) {
        const int label = image_label(sample);
        return label < 0 ? "unannotated" : "class:" + std::to_string(label);
    }
    if (sample.annotation_state != "annotated") {
        return "unannotated";
    }
    if (target_ == Target::Boxes) {
        return sample.bbox_comps.empty() ? "empty-target" : "detection-target";
    }
    // Preserve the full SG stratum, including any background runs in old targets.
    std::set<int> present;
    for (const auto& region : sample.regions) {
        for (const auto& run : region.vRun) {
            present.insert(run.label);
        }
    }
    if (present.empty()) {
        return "empty-target";
    }
    std::string result = "mask:";
    for (const int label : present) {
        result += std::to_string(label) + ",";
    }
    return result;
}

SplitEligibility TaskSamplePolicy::split_eligibility(const TaskSampleBinding& sample) const {
    if (target_ == Target::Unsupported) {
        return {{false, false, false}, QObject::tr("Unsupported sample task.")};
    }
    if (anomaly_ && (sample.annotation_state != "annotated" || image_label(sample) != 0)) {
        return {{false, false, true}, QObject::tr("AD train and val require OK samples. Check %1 (%2).")
            .arg(QString::fromStdString(sample.sample_id),
                 sample.image_paths.empty() ? QString{} : QString::fromStdString(sample.image_paths.front()))};
    }
    return {{true, true, true}, {}};
}

} // namespace studio
