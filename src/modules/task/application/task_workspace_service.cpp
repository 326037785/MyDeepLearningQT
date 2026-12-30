#include "modules/task/application/sample_mapping.h"
#include "modules/task/application/annular_samples.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/application/inference/result_task.h"
#include "modules/task/integration/storage/model_weight_assets.h"
#include <QDateTime>

#include "modules/task/application/catalog/model_spec_catalog.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/application/annotation/classification_annotation_state.h"
#include "modules/task/application/annotation/segmentation_annotation_state.h"
#include "modules/project/storage/project_storage.h"
#include "modules/workflow/storage/workflow_document.h"

#include <common/config/ai_config.h>


#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QUuid>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <limits>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace studio {

namespace {

void remap_node_annotations(TaskDatasetBinding& binding, const std::vector<int>& labels, bool removing_class) {
    for (auto& sample : binding.samples) {
        const bool had_target = sample.class_label >= 0 || !sample.bbox_comps.empty() || !sample.regions.empty();
        remap_labels(sample.class_label, sample.regions, sample.bbox_comps, labels);
        if (removing_class) {
            sample.bbox_comps.erase(std::remove_if(sample.bbox_comps.begin(), sample.bbox_comps.end(),
                [](const auto& box) { return box.class_label < 0; }), sample.bbox_comps.end());
            for (auto& region : sample.regions) {
                region.vRun.erase(std::remove_if(region.vRun.begin(), region.vRun.end(),
                    [](const auto& run) { return run.label < 0; }), region.vRun.end());
            }
            sample.regions.erase(std::remove_if(sample.regions.begin(), sample.regions.end(),
                [](const auto& region) { return region.empty(); }), sample.regions.end());
            if (had_target && sample.class_label < 0 && sample.bbox_comps.empty() && sample.regions.empty()) {
                sample.annotation_state = "unannotated";
            }
        }
    }
}

bool equal_folded(const std::string& left, const std::string& right) {
    if (left.size() != right.size()) return false;
    for (size_t index = 0; index < left.size(); ++index) {
        if (std::tolower(static_cast<unsigned char>(left[index])) !=
            std::tolower(static_cast<unsigned char>(right[index])))
            return false;
    }
    return true;
}

bool contains_issue(const std::vector<std::string>& issues, const std::string& issue) {
    return std::find(issues.begin(), issues.end(), issue) != issues.end();
}

void add_issue(std::vector<std::string>& issues, const std::string& issue) {
    if (!contains_issue(issues, issue)) issues.push_back(issue);
}

std::vector<std::string> structural_issues(const TaskSampleBinding& sample) {
    std::vector<std::string> result;
    for (const auto& issue : sample.quality_issues) {
        if (issue == "sample does not contain the configured bucket image count" ||
            issue == "source sample is missing from the Dataset")
            result.push_back(issue);
    }
    return result;
}

jocelin::inference::InferenceTarget inference_target(
    const TaskSampleBinding& sample, const std::vector<int>& labels) {
    jocelin::inference::InferenceTarget target;
    target.available = !labels.empty() && sample.annotation_state == "annotated";
    if (target.available) {
        target.class_label = sample.class_label;
        target.regions = sample.regions;
        target.bbox_comps = sample.bbox_comps;
        remap_labels(target.class_label, target.regions, target.bbox_comps, labels);
    }
    return target;
}

void set_input_geometry(jocelin::inference::InferenceTarget& target,
                        const TaskSampleBinding& sample, size_t index, const AnnularCache& maps) {
    if (maps) {
        const jocelin::geo::Annulus ring = sample.image_annulus(index);
        if (ring.valid()) { set_annular_mapping(target, ring, maps); }
    }
    const QRect roi = sample.image_roi(index);
    if (roi.isValid()) {
        target.roi = cv::Rect(roi.x(), roi.y(), roi.width(), roi.height());
    }
    if (!sample.training_mask_path.empty()) {
        target.mask.push_back(training_mask_region(sample.training_mask_path));
    }
}

std::array<size_t, 3> desired_split_counts(
    size_t sample_count,
    int train_percent,
    int validation_percent,
    int test_percent)
{
    const std::array<int, 3> percentages{
        train_percent, validation_percent, test_percent};
    std::array<size_t, 3> counts{};
    std::array<double, 3> remainders{};
    size_t assigned = 0;
    for (size_t index = 0; index < counts.size(); ++index) {
        const double exact =
            static_cast<double>(sample_count) * percentages[index] / 100.0;
        counts[index] = static_cast<size_t>(std::floor(exact));
        remainders[index] = exact - counts[index];
        assigned += counts[index];
    }
    while (assigned < sample_count) {
        const auto best = static_cast<size_t>(std::distance(
            remainders.begin(),
            std::max_element(remainders.begin(), remainders.end())));
        ++counts[best];
        remainders[best] = -1.0;
        ++assigned;
    }
    if (sample_count >= 2 && train_percent > 0 && validation_percent > 0 &&
        (counts[0] == 0 || counts[1] == 0)) {
        const size_t missing = counts[0] == 0 ? 0 : 1;
        const size_t donor = counts[0] > counts[1] ? 0 : 1;
        if (counts[donor] > 1) {
            --counts[donor];
            ++counts[missing];
        }
    }
    return counts;
}

struct SplitSlot {
    std::array<bool, 3> allowed{};
    size_t binding_index = 0;
    std::vector<int> classes;
    int split = -1;
    bool manual = false;
};

struct SplitObjective {
    int covered_pairs = 0;
    std::array<int, 3> covered_by_split{};
    double distribution_error = 0.0;
    double count_error = 0.0;
};

bool sample_has_class(const SplitSlot& slot, int label) {
    return std::binary_search(slot.classes.begin(), slot.classes.end(), label);
}

SplitObjective evaluate_split_objective(
    const std::array<std::vector<int>, 3>& class_counts,
    const std::array<int, 3>& totals,
    const std::vector<int>& observed_labels,
    const std::vector<int>& class_totals,
    const std::array<bool, 3>& enabled,
    const std::array<int, 3>& percentages,
    const std::array<size_t, 3>& desired)
{
    SplitObjective objective;
    for (int split = 0; split < 3; ++split) {
        if (!enabled[split]) {
            continue;
        }
        int covered = 0;
        for (const int label : observed_labels) {
            const int actual = class_counts[split][label];
            if (actual > 0) {
                ++covered;
            }
            const double total = static_cast<double>(class_totals[label]);
            const double target = total * percentages[split] / 100.0;
            const double difference = static_cast<double>(actual) - target;
            objective.distribution_error += difference * difference / std::max(1.0, total);
        }
        objective.covered_by_split[split] = covered;
        objective.covered_pairs += covered;
        const double total_difference =
            static_cast<double>(totals[split]) - static_cast<double>(desired[split]);
        objective.count_error += total_difference * total_difference /
            static_cast<double>(std::max<size_t>(1, desired[split]));
    }
    return objective;
}

bool better_split_objective(const SplitObjective& candidate, const SplitObjective& current) {
    constexpr double epsilon = 1e-9;
    if (candidate.covered_pairs != current.covered_pairs) {
        return candidate.covered_pairs > current.covered_pairs;
    }
    for (int split = 0; split < 3; ++split) {
        if (candidate.covered_by_split[split] != current.covered_by_split[split]) {
            return candidate.covered_by_split[split] > current.covered_by_split[split];
        }
    }
    if (candidate.distribution_error + epsilon < current.distribution_error) {
        return true;
    }
    if (candidate.distribution_error > current.distribution_error + epsilon) {
        return false;
    }
    if (candidate.count_error + epsilon < current.count_error) {
        return true;
    }
    if (candidate.count_error > current.count_error + epsilon) {
        return false;
    }
    return false;
}

void add_slot_counts(
    size_t slot_index,
    int split,
    int delta,
    const std::vector<SplitSlot>& slots,
    std::array<std::vector<int>, 3>& class_counts,
    std::array<int, 3>& totals)
{
    totals[split] += delta;
    for (const int label : slots[slot_index].classes) {
        class_counts[split][label] += delta;
    }
}

void assign_smart_split(
    const TaskNodeConfig& task,
    TaskDatasetBinding& binding,
    int train_percent,
    int validation_percent,
    int test_percent,
    std::uint32_t seed,
    bool replace_manual_overrides,
    const std::vector<std::string>& sample_ids)
{
    static const std::array<const char*, 3> kSplitNames{
        "train", "validation", "test"};
    const std::array<int, 3> percentages{
        train_percent, validation_percent, test_percent};
    const std::array<bool, 3> enabled{
        percentages[0] > 0, percentages[1] > 0, percentages[2] > 0};
    const size_t class_count = binding.classes.size();
    std::set<std::string> scope_ids;
    if (!sample_ids.empty()) {
        scope_ids.insert(sample_ids.begin(), sample_ids.end());
    }

    const TaskSamplePolicy policy(task.task);
    std::vector<SplitSlot> slots;
    for (size_t index = 0; index < binding.samples.size(); ++index) {
        const TaskSampleBinding& sample = binding.samples[index];
        if (!sample.selected) {
            continue;
        }
        if (!scope_ids.empty() && scope_ids.count(sample.sample_id) == 0) {
            continue;
        }
        const SplitEligibility eligibility = policy.split_eligibility(sample);
        SplitSlot slot;
        slot.binding_index = index;
        slot.allowed = eligibility.allowed;
        slot.classes = policy.sample_classes(sample, class_count);
        if (!replace_manual_overrides && sample.split_manual && sample.split != "unassigned") {
            eligibility.require(sample.split);
            if (sample.split == "train") {
                slot.split = 0;
            } else if (sample.split == "validation") {
                slot.split = 1;
            } else if (sample.split == "test") {
                slot.split = 2;
            } else {
                throw std::invalid_argument(
                    "split must be train, validation, test, or unassigned");
            }
            slot.manual = true;
        } else if (!(enabled[0] && slot.allowed[0]) && !(enabled[1] && slot.allowed[1]) &&
                   !(enabled[2] && slot.allowed[2])) {
            throw std::invalid_argument(QObject::tr("No enabled split accepts sample %1. Enable Test or change the sample scope.")
                .arg(QString::fromStdString(sample.sample_id)).toStdString());
        }
        slots.push_back(std::move(slot));
    }
    if (slots.empty()) {
        return;
    }

    std::vector<int> class_totals(class_count, 0);
    std::set<int> observed_set;
    for (const SplitSlot& slot : slots) {
        for (const int label : slot.classes) {
            ++class_totals[label];
            observed_set.insert(label);
        }
    }
    const std::vector<int> observed_labels(observed_set.begin(), observed_set.end());
    std::vector<int> rare_labels = observed_labels;
    std::stable_sort(rare_labels.begin(), rare_labels.end(),
        [&class_totals](int left, int right) {
            if (class_totals[left] != class_totals[right]) {
                return class_totals[left] < class_totals[right];
            }
            return left < right;
        });
    std::array<std::vector<int>, 3> class_counts{
        std::vector<int>(class_count, 0),
        std::vector<int>(class_count, 0),
        std::vector<int>(class_count, 0)};
    std::array<int, 3> totals{0, 0, 0};
    std::vector<size_t> automatic_order;
    for (size_t index = 0; index < slots.size(); ++index) {
        if (slots[index].manual) {
            totals[slots[index].split] += 1;
            for (const int label : slots[index].classes) {
                class_counts[slots[index].split][label] += 1;
            }
        } else {
            automatic_order.push_back(index);
        }
    }
    const std::array<size_t, 3> desired = desired_split_counts(
        slots.size(), train_percent, validation_percent, test_percent);

    std::mt19937 generator(seed);
    std::shuffle(automatic_order.begin(), automatic_order.end(), generator);
    std::stable_sort(automatic_order.begin(), automatic_order.end(),
        [&slots, &class_totals](size_t left, size_t right) {
            int left_rarity = std::numeric_limits<int>::max();
            for (const int label : slots[left].classes) {
                left_rarity = std::min(left_rarity, class_totals[label]);
            }
            int right_rarity = std::numeric_limits<int>::max();
            for (const int label : slots[right].classes) {
                right_rarity = std::min(right_rarity, class_totals[label]);
            }
            if (left_rarity != right_rarity) {
                return left_rarity < right_rarity;
            }
            if (slots[left].classes.size() != slots[right].classes.size()) {
                return slots[left].classes.size() > slots[right].classes.size();
            }
            return false;
        });

    for (const size_t slot_index : automatic_order) {
        int best_split = -1;
        SplitObjective best_objective;
        for (int split = 0; split < 3; ++split) {
            if (!enabled[split] || !slots[slot_index].allowed[split]) {
                continue;
            }
            add_slot_counts(slot_index, split, 1, slots, class_counts, totals);
            const SplitObjective candidate = evaluate_split_objective(
                class_counts, totals, observed_labels, class_totals,
                enabled, percentages, desired);
            add_slot_counts(slot_index, split, -1, slots, class_counts, totals);
            if (best_split < 0 || better_split_objective(candidate, best_objective)) {
                best_split = split;
                best_objective = candidate;
            }
        }
        if (best_split < 0) {
            continue;
        }
        add_slot_counts(slot_index, best_split, 1, slots, class_counts, totals);
        slots[slot_index].split = best_split;
    }

    const auto refine_moves = [&](int max_passes) {
        for (int pass = 0; pass < max_passes; ++pass) {
            bool changed = false;
            SplitObjective current = evaluate_split_objective(
                class_counts, totals, observed_labels, class_totals,
                enabled, percentages, desired);
            for (const size_t slot_index : automatic_order) {
                const int from = slots[slot_index].split;
                if (from < 0) {
                    continue;
                }
                int best_split = from;
                SplitObjective best_objective = current;
                for (int split = 0; split < 3; ++split) {
                    if (split == from || !enabled[split] || !slots[slot_index].allowed[split]) {
                        continue;
                    }
                    add_slot_counts(slot_index, from, -1, slots, class_counts, totals);
                    add_slot_counts(slot_index, split, 1, slots, class_counts, totals);
                    const SplitObjective candidate = evaluate_split_objective(
                        class_counts, totals, observed_labels, class_totals,
                        enabled, percentages, desired);
                    add_slot_counts(slot_index, split, -1, slots, class_counts, totals);
                    add_slot_counts(slot_index, from, 1, slots, class_counts, totals);
                    if (better_split_objective(candidate, best_objective)) {
                        best_split = split;
                        best_objective = candidate;
                    }
                }
                if (best_split != from) {
                    add_slot_counts(slot_index, from, -1, slots, class_counts, totals);
                    add_slot_counts(slot_index, best_split, 1, slots, class_counts, totals);
                    slots[slot_index].split = best_split;
                    current = best_objective;
                    changed = true;
                }
            }
            if (!changed) {
                break;
            }
        }
    };
    refine_moves(2);

    bool coverage_improved = true;
    size_t repair_iterations = 0;
    while (coverage_improved && repair_iterations < 4096) {
        coverage_improved = false;
        ++repair_iterations;
        const SplitObjective current = evaluate_split_objective(
            class_counts, totals, observed_labels, class_totals,
            enabled, percentages, desired);
        for (int split = 0; split < 3 && !coverage_improved; ++split) {
            if (!enabled[split]) {
                continue;
            }
            for (const int label : rare_labels) {
                if (class_counts[split][label] > 0) {
                    continue;
                }
                for (const size_t donor_index : automatic_order) {
                    if (slots[donor_index].split == split || !slots[donor_index].allowed[split] ||
                        !sample_has_class(slots[donor_index], label)) {
                        continue;
                    }
                    const int donor_split = slots[donor_index].split;
                    if (donor_split < 0 || !enabled[donor_split]) {
                        continue;
                    }
                    add_slot_counts(donor_index, donor_split, -1, slots, class_counts, totals);
                    add_slot_counts(donor_index, split, 1, slots, class_counts, totals);
                    const SplitObjective moved = evaluate_split_objective(
                        class_counts, totals, observed_labels, class_totals,
                        enabled, percentages, desired);
                    const bool move_better = better_split_objective(moved, current);
                    add_slot_counts(donor_index, split, -1, slots, class_counts, totals);
                    add_slot_counts(donor_index, donor_split, 1, slots, class_counts, totals);
                    if (move_better) {
                        add_slot_counts(donor_index, donor_split, -1, slots, class_counts, totals);
                        add_slot_counts(donor_index, split, 1, slots, class_counts, totals);
                        slots[donor_index].split = split;
                        coverage_improved = true;
                        break;
                    }
                    for (const size_t target_index : automatic_order) {
                        if (target_index == donor_index || slots[target_index].split != split ||
                            !slots[target_index].allowed[donor_split]) {
                            continue;
                        }
                        add_slot_counts(donor_index, donor_split, -1, slots, class_counts, totals);
                        add_slot_counts(target_index, split, -1, slots, class_counts, totals);
                        add_slot_counts(donor_index, split, 1, slots, class_counts, totals);
                        add_slot_counts(target_index, donor_split, 1, slots, class_counts, totals);
                        const SplitObjective swapped = evaluate_split_objective(
                            class_counts, totals, observed_labels, class_totals,
                            enabled, percentages, desired);
                        const bool swap_better = better_split_objective(swapped, current);
                        add_slot_counts(target_index, donor_split, -1, slots, class_counts, totals);
                        add_slot_counts(donor_index, split, -1, slots, class_counts, totals);
                        add_slot_counts(target_index, split, 1, slots, class_counts, totals);
                        add_slot_counts(donor_index, donor_split, 1, slots, class_counts, totals);
                        if (swap_better) {
                            add_slot_counts(donor_index, donor_split, -1, slots, class_counts, totals);
                            add_slot_counts(target_index, split, -1, slots, class_counts, totals);
                            add_slot_counts(donor_index, split, 1, slots, class_counts, totals);
                            add_slot_counts(target_index, donor_split, 1, slots, class_counts, totals);
                            slots[donor_index].split = split;
                            slots[target_index].split = donor_split;
                            coverage_improved = true;
                            break;
                        }
                    }
                    if (coverage_improved) {
                        break;
                    }
                }
                if (coverage_improved) {
                    break;
                }
            }
        }
    }
    refine_moves(1);

    for (const SplitSlot& slot : slots) {
        if (slot.manual || slot.split < 0) {
            continue;
        }
        TaskSampleBinding& sample = binding.samples[slot.binding_index];
        sample.split = kSplitNames[slot.split];
        sample.split_manual = false;
    }
}

} // namespace

TaskWorkspaceService::TaskWorkspaceService(WorkflowGraph& graph, int node_id, const QString& node_directory)
    : graph_(&graph), node_id_(node_id), node_directory_(node_directory)
{
    if (graph.nodes().count(node_id) == 0 ||
        graph.node(node_id).kind != NodeKind::TaskConfig)
        throw std::runtime_error("TaskWorkspaceService requires a Task node");
    if (!node_directory_.isEmpty() && (!QFileInfo(node_directory_).isAbsolute() ||
        QFileInfo(node_directory_).fileName() != QString::number(node_id)))
        throw std::runtime_error("model persistence requires the owning Node directory");
}

int TaskWorkspaceService::source_node_id() const {
    return binding().source_node_id;
}

TaskNodeConfig& TaskWorkspaceService::task() {
    return std::get<TaskNodeConfig>(graph_->node(node_id_).config);
}

const TaskNodeConfig& TaskWorkspaceService::task() const {
    return std::get<TaskNodeConfig>(graph_->node(node_id_).config);
}

const std::vector<jocelin::model::ModelEntry>& TaskWorkspaceService::models() const {
    return task().model_list.entries();
}

jocelin::model::ModelEntry* TaskWorkspaceService::find_model(const QString& id) {
    return task().model_list.find(id.toStdString());
}

const jocelin::model::ModelEntry* TaskWorkspaceService::find_model(const QString& id) const {
    return task().model_list.find(id.toStdString());
}

jocelin::model::ModelEntry TaskWorkspaceService::add_model(jocelin::model::ModelEntry model) {
    if (model.task != jocelin::config::tool_type_from_string(task().task))
        throw std::runtime_error("model task does not match the owning TaskNode");
    if (model.created_at.empty())
        model.created_at = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
    return task().model_list.add(std::move(model));
}

bool TaskWorkspaceService::remove_model(const QString& id) {
    const auto* model = find_model(id);
    if (!model) {
        return false;
    }
    if (!node_directory_.isEmpty()) {
        if (id.contains('/') || id.contains('\\') || id.contains(':') ||
            ProjectStorage::validated_relative_path(id, "model") != id) {
            throw std::runtime_error("model id must be one directory component");
        }
        const QString assets = QString::fromStdString(model->asset_directory);
        const QString relative = QDir(QDir(node_directory_).filePath("models")).relativeFilePath(assets);
        if (relative == "." || relative == ".." || relative.startsWith("../") || QFileInfo(relative).isAbsolute()) {
            throw std::runtime_error(("model assets must belong to this TaskNode: " + assets).toStdString());
        }
        if (QDir(assets).exists() && !QDir(assets).removeRecursively()) {
            throw std::runtime_error(("cannot remove model assets: " + assets).toStdString());
        }
        const auto directory = QDir(node_directory_).filePath("inference/" + id);
        if (QDir(directory).exists() && !QDir(directory).removeRecursively()) {
            throw std::runtime_error(("cannot remove model inference directory: " + directory).toStdString());
        }
    }
    if (!task().model_list.remove(id.toStdString())) {
        return false;
    }
    if (task().runtime.training_model_id == id.toStdString()) {
        task().runtime.training_model_id.clear();
    }
    auto& results = task().runtime.results;
    results.erase(std::remove_if(results.begin(), results.end(),
        [&id](const auto& result) { return result.model_id == id.toStdString(); }), results.end());
    if (selected_model_id_ == id) {
        select_inference_result({}, {});
    }
    return true;
}

bool TaskWorkspaceService::remove_model_weight(const QString& model_id, const QString& weight_id) {
    const auto* model = find_model(model_id);
    const auto* weight = model ? jocelin::model::find_weight(*model, weight_id.toStdString()) : nullptr;
    if (!weight) {
        return false;
    }
    if (model->weights.size() == 1) {
        return remove_model(model_id);
    }
    if (!node_directory_.isEmpty()) {
        const QString branch = QDir(node_directory_).filePath("../" +
            inference_result_directory(node_id_, model_id.toStdString(), weight_id.toStdString()));
        const QString path = QString::fromStdString(weight->path);
        const QString relative = QDir(QDir(node_directory_).filePath("models")).relativeFilePath(path);
        if (relative == "." || relative == ".." || relative.startsWith("../") || QFileInfo(relative).isAbsolute()) {
            throw std::runtime_error(("weight assets must belong to this TaskNode: " + path).toStdString());
        }
        QStringList assets = ModelWeightAssets::files(*weight);
        if (weight->role == jocelin::model::WeightRole::Training) {
            assets.push_back(QDir(QFileInfo(path).absolutePath()).filePath("best.pt"));
            assets.push_back(QDir(QFileInfo(path).absolutePath()).filePath("last.pt"));
        }
        assets.removeDuplicates();
        for (const QString& asset : assets) {
            bool referenced = false;
            for (const auto& entry : models()) {
                for (const auto& other : entry.weights) {
                    if (entry.id != model_id.toStdString() || other.id != weight_id.toStdString()) {
                        for (const QString& other_asset : ModelWeightAssets::files(other)) {
                            if (QDir::cleanPath(other_asset) == QDir::cleanPath(asset)) {
                                referenced = true;
                            }
                        }
                    }
                }
            }
            if (!referenced && QFileInfo::exists(asset) && !QFile::remove(asset)) {
                throw std::runtime_error(("cannot remove weight asset: " + asset).toStdString());
            }
        }
        if (QDir(branch).exists() && !QDir(branch).removeRecursively()) {
            throw std::runtime_error(("cannot remove weight inference directory: " + branch).toStdString());
        }
    }
    task().model_list.remove_weight(model_id.toStdString(), weight_id.toStdString());
    auto& results = task().runtime.results;
    results.erase(std::remove_if(results.begin(), results.end(), [&](const auto& result) {
        return result.model_id == model_id.toStdString() && result.weight_id == weight_id.toStdString();
    }), results.end());
    if (selected_model_id_ == model_id && selected_weight_id_ == weight_id) {
        select_inference_model(model_id);
    }
    return true;
}

void TaskWorkspaceService::clear_models() {
    QStringList ids;
    for (const auto& model : models()) {
        ids.push_back(QString::fromStdString(model.id));
    }
    for (const QString& id : ids) {
        remove_model(id);
    }
    if (!node_directory_.isEmpty()) {
        const auto directory = QDir(node_directory_).filePath("inference");
        if (QDir(directory).exists() && !QDir(directory).removeRecursively())
            throw std::runtime_error("cannot clear the TaskNode inference directory");
    }
    task().model_list.clear();
    task().runtime.training_model_id.clear();
    task().runtime.results.clear();
    select_inference_result({}, {});
}

const InferenceResultSet* TaskWorkspaceService::inference_result(const QString& model_id, const QString& weight_id) const {
    const auto* model = find_model(model_id);
    if (!model || !jocelin::model::find_weight(*model, weight_id.toStdString())) return nullptr;
    for (const auto& result : task().runtime.results)
        if (result.model_id == model_id.toStdString() && result.weight_id == weight_id.toStdString())
            return &result;
    return nullptr;
}

void TaskWorkspaceService::select_inference_result(const QString& model_id, const QString& weight_id) {
    if (selected_model_id_ == model_id && selected_weight_id_ == weight_id) return;
    selected_model_id_ = model_id;
    selected_weight_id_ = weight_id;
    if (inference_selection_changed) inference_selection_changed();
}

void TaskWorkspaceService::select_inference_model(const QString& model_id) {
    const auto* model = find_model(model_id);
    if (!model) { select_inference_result({}, {}); return; }
    const auto* weight = jocelin::model::find_weight(*model, selected_weight_id_.toStdString());
    if (!weight && !model->weights.empty()) weight = &model->weights.front();
    select_inference_result(model_id, weight ? QString::fromStdString(weight->id) : QString{});
}

const InferenceResultSet* TaskWorkspaceService::selected_inference_result() const {
    return inference_result(selected_model_id_, selected_weight_id_);
}

TaskDatasetBinding& TaskWorkspaceService::binding() {
    return task().dataset_binding;
}

const TaskDatasetBinding& TaskWorkspaceService::binding() const {
    return task().dataset_binding;
}

const DatasetConfig& TaskWorkspaceService::source_dataset() const {
    const int source_node_id = this->source_node_id();
    if (source_node_id == 0 || graph_->nodes().count(source_node_id) == 0 ||
        graph_->node(source_node_id).kind != NodeKind::DatasetInput)
        throw std::runtime_error("connect a Dataset node to this Task");
    return std::get<DatasetConfig>(graph_->node(source_node_id).config);
}

bool TaskWorkspaceService::synchronize(std::vector<std::string>* notes) {
    auto result = synchronize_task_dataset_binding(*graph_, node_id_);
    if (source_node_id() == 0) {
        if (notes) *notes = result.notes;
        return result.changed;
    }
    refresh_quality();
    if (notes) *notes = result.notes;
    return result.changed;
}

void TaskWorkspaceService::replace_bound_dataset(
    DatasetConfig dataset,
    TaskDatasetBinding imported_binding)
{
    const int source_node_id = this->source_node_id();
    if (source_node_id == 0 || graph_->nodes().count(source_node_id) == 0 ||
        graph_->node(source_node_id).kind != NodeKind::DatasetInput)
        throw std::runtime_error("connect a Dataset node to this Task");
    // The persistence owner clears disk references/files before invoking this
    // in-memory command. All currently connected Tasks receive a fresh binding.
    for (const auto& edge : graph_->connections())
        if (edge.from_node_id == source_node_id && graph_->node(edge.to_node_id).kind == NodeKind::TaskConfig)
            clear_task_dataset_state(std::get<TaskNodeConfig>(graph_->node(edge.to_node_id).config));
    std::get<DatasetConfig>(
        graph_->node(source_node_id).config) = std::move(dataset);
    // Import explicitly supplies new annotations/classes; Task settings survive.
    binding().classes = std::move(imported_binding.classes);
    binding().samples = std::move(imported_binding.samples);
    for (const auto& edge : graph_->connections())
        if (edge.from_node_id == source_node_id && graph_->node(edge.to_node_id).kind == NodeKind::TaskConfig)
            TaskWorkspaceService(*graph_, edge.to_node_id).synchronize();
}

TaskDatasetStats TaskWorkspaceService::dataset_stats() const {
    TaskDatasetStats stats;
    stats.bucket_capacity = std::max(1, binding().bucket_capacity);
    stats.samples = static_cast<int>(binding().samples.size());
    for (const auto& sample : binding().samples) {
        stats.images += static_cast<int>(sample.image_paths.size());
        stats.selected += sample.selected ? 1 : 0;
        const bool valid = !sample.image_paths.empty() &&
            std::all_of(sample.image_paths.begin(), sample.image_paths.end(),
                        [](const std::string& path) {
                            return QFileInfo(QString::fromStdString(path)).isFile();
                        });
        stats.valid += valid ? 1 : 0;
        stats.invalid += valid ? 0 : 1;
        const bool annotated =
            sample.annotation_state == "annotated";
        stats.annotated += annotated ? 1 : 0;
        stats.unannotated += annotated ? 0 : 1;
        stats.quality_issues += sample.quality_issues.empty() ? 0 : 1;
    }
    return stats;
}

TaskSplitStats TaskWorkspaceService::split_stats() const {
    return TaskSamplePolicy(task().task).split_stats(binding());
}

void TaskWorkspaceService::refresh_quality() {
    // Detached bindings retain their last verified task targets until rebind.
    if (source_node_id() == 0) { return; }
    const TaskSamplePolicy policy(task().task);
    for (auto& sample : binding().samples) {
        sample.quality_issues = structural_issues(sample);
        if (!accepts_image_count(task().task, sample)) {
            add_issue(sample.quality_issues, "OD requires one image per sample");
        }
        for (const auto& image_path : sample.image_paths) {
            QImageReader reader(QString::fromStdString(image_path));
            reader.setDecideFormatFromContent(true);
            if (!QFileInfo(QString::fromStdString(image_path)).isFile() || !reader.canRead()) {
                add_issue(sample.quality_issues, "source image is missing or unreadable");
            }
        }
        policy.refresh_target(binding(), sample);
    }
}

void TaskWorkspaceService::refresh_supervision(std::map<std::string, const TaskSampleBinding*> samples) {
    if (task().runtime.results.empty()) {
        return;
    }
    if (samples.empty()) {
        for (const auto& sample : binding().samples) {
            samples.emplace(sample.sample_id, &sample);
        }
    }
    const auto schema = training_classes();
    const AnnularCache maps = task().task == "sg" ? make_annular_cache() : nullptr;
    for (auto& set : task().runtime.results) {
        const auto* model = task().model_list.find(set.model_id);
        if (!model) {
            continue;
        }
        const auto labels = inference_labels(schema, *model);
        const int classes = static_cast<int>(model->classes.size());
        for (auto& entry : set.samples) {
            const auto found = samples.find(entry.source_sample_id);
            if (found == samples.end()) {
                continue;
            }
            const auto& sample = *found->second;
            set.full_metrics.reset();
            if (auto* ad = std::get_if<jocelin::result::ad::AdResult>(&entry.result)) {
                ad->target_class.reset();
                if (sample.annotation_state == "annotated") { ad->target_class = sample.class_label; }
                continue;
            }
            auto target = labels ? inference_target(sample, *labels) : jocelin::inference::InferenceTarget{};
            if (auto* cls = std::get_if<jocelin::result::cls::ClsResult>(&entry.result)) {
                cls->target_class.reset();
                if (target.available && target.class_label >= 0) {
                    cls->target_class = target.class_label;
                }
                continue;
            }
            const auto& path = std::visit([](const auto& value) -> const std::string& {
                return value.image_path;
            }, entry.result);
            for (size_t i = 0; i < sample.image_paths.size(); ++i) {
                if (QFileInfo(QString::fromStdString(sample.image_paths[i])).absoluteFilePath() ==
                    QFileInfo(QString::fromStdString(path)).absoluteFilePath()) {
                    if (target.available) {
                        set_input_geometry(target, sample, i, maps);
                    }
                    break;
                }
            }
            if (auto* sg = std::get_if<jocelin::result::sg::SgResult>(&entry.result)) {
                jocelin::inference::reevaluate(*sg, target, classes);
            } else if (auto* od = std::get_if<jocelin::result::od::OdResult>(&entry.result)) {
                jocelin::inference::reevaluate(*od, target, classes);
            }
        }
    }
}

void TaskWorkspaceService::set_segmentation_samples_empty(const std::vector<std::string>& ids) {
    if (task().task != "sg") {
        throw std::runtime_error("empty targets are not supported by this Task");
    }
    if (ids.empty()) {
        return;
    }
    std::set<std::string> requested(ids.begin(), ids.end());
    std::vector<TaskSampleBinding*> selected;
    for (auto& sample : binding().samples) {
        if (requested.erase(sample.sample_id)) {
            selected.push_back(&sample);
        }
    }
    if (!requested.empty()) {
        throw std::runtime_error("Task sample does not exist");
    }
    std::map<std::string, const TaskSampleBinding*> changed;
    for (auto* sample : selected) {
        confirm_empty_segmentation_annotation(*sample);
        changed.emplace(sample->sample_id, sample);
    }
    refresh_supervision(std::move(changed));
}

TaskSampleBinding& TaskWorkspaceService::require_sample(const std::string& sample_id) {
    auto found = std::find_if(binding().samples.begin(), binding().samples.end(),
                              [&sample_id](const TaskSampleBinding& value) {
                                  return value.sample_id == sample_id;
                              });
    if (found == binding().samples.end()) throw std::runtime_error("Task sample does not exist");
    return *found;
}

AnnotationClass& TaskWorkspaceService::require_class(const std::string& class_id) {
    auto found = std::find_if(binding().classes.begin(), binding().classes.end(),
                              [&class_id](const AnnotationClass& value) {
                                  return value.id == class_id;
                              });
    if (found == binding().classes.end()) throw std::runtime_error("Annotation class does not exist");
    return *found;
}

void TaskWorkspaceService::set_sample_selected(const std::string& sample_id, bool selected) {
    auto& sample = require_sample(sample_id);
    if (sample.selected == selected) return;
    sample.selected = selected;
}

void TaskWorkspaceService::set_sample_split(const std::string& sample_id, const std::string& split) {
    set_sample_splits({sample_id}, split);
}

void TaskWorkspaceService::set_sample_splits(
    const std::vector<std::string>& sample_ids, const std::string& split)
{
    const std::string value = normalized_split(split);
    const TaskSamplePolicy policy(task().task);
    std::set<std::string> pending(sample_ids.begin(), sample_ids.end());
    std::vector<TaskSampleBinding*> targets;
    targets.reserve(pending.size());
    for (TaskSampleBinding& sample : binding().samples) {
        if (pending.erase(sample.sample_id) != 0) {
            policy.split_eligibility(sample).require(value);
            targets.push_back(&sample);
        }
    }
    if (!pending.empty()) {
        throw std::runtime_error("Task sample does not exist");
    }
    for (TaskSampleBinding* sample : targets) {
        sample->split = value;
        sample->split_manual = true;
    }
}

void TaskWorkspaceService::restore_automatic_split(
    const std::string& sample_id,
    const std::vector<std::string>& sample_ids)
{
    TaskSampleBinding& sample = require_sample(sample_id);
    const bool was_manual = sample.split_manual;
    const auto settings = binding().split_settings;
    sample.split_manual = false;
    try {
        assign_reproducible_split(
            settings.train_percent, settings.validation_percent,
            settings.test_percent, settings.seed, false, sample_ids);
    } catch (...) {
        sample.split_manual = was_manual;
        throw;
    }
}

void TaskWorkspaceService::assign_reproducible_split(
    int train_percent,
    int validation_percent,
    int test_percent,
    std::uint32_t seed,
    bool replace_manual_overrides,
    const std::vector<std::string>& sample_ids)
{
    if (train_percent < 0 || validation_percent < 0 || test_percent < 0 ||
        train_percent + validation_percent + test_percent != 100) {
        throw std::runtime_error("split percentages must be non-negative and total 100");
    }

    assign_smart_split(
        task(), binding(), train_percent, validation_percent, test_percent,
        seed, replace_manual_overrides, sample_ids);
    auto& settings = binding().split_settings;
    settings.train_percent = train_percent;
    settings.validation_percent = validation_percent;
    settings.test_percent = test_percent;
    settings.seed = seed;
    settings.strategy = "stratified";
}

int TaskWorkspaceService::apply_annotation_updates(TaskDatasetBinding updates) {
    if (task().task != "sg" || updates.samples.empty()) { return 0; }
    auto& data = binding();
    std::map<std::string, TaskSampleBinding*> samples;
    for (auto& sample : data.samples) { samples.emplace(sample.sample_id, &sample); }
    for (const auto& update : updates.samples) {
        const auto found = samples.find(update.sample_id);
        if (found == samples.end() || found->second->image_paths != update.image_paths) {
            throw std::runtime_error("Dataset changed during annotation import");
        }
    }
    const bool added = data.classes.size() != updates.classes.size();
    data.classes = std::move(updates.classes);
    std::map<std::string, const TaskSampleBinding*> edited;
    for (auto& update : updates.samples) {
        TaskSampleBinding& sample = *samples.at(update.sample_id);
        clear_segmentation_target_issues(sample);
        sample.regions = std::move(update.regions);
        sample.annotation_state = std::move(update.annotation_state);
        edited.emplace(sample.sample_id, &sample);
    }
    if (added) { refresh_supervision(); }
    else { refresh_supervision(std::move(edited)); }
    return static_cast<int>(updates.samples.size());
}

void TaskWorkspaceService::set_segmentation_mask(
    const std::string& sample_id, const QImage& mask)
{
    if (task().task != "sg") {
        throw std::runtime_error("segmentation targets are not supported by this Task");
    }
    TaskSampleBinding& sample = require_sample(sample_id);
    TaskSampleBinding edited;
    edited.image_paths = sample.image_paths;
    if (!commit_segmentation_mask(binding().classes, edited, mask)) {
        throw std::runtime_error(edited.quality_issues.front());
    }
    // The edit was checked against this image. Keep existing source-file diagnostics.
    clear_segmentation_target_issues(sample);
    sample.regions = std::move(edited.regions);
    sample.annotation_state = std::move(edited.annotation_state);
    refresh_supervision({{sample_id, &sample}});
}

void TaskWorkspaceService::set_class_for_sample(
    const std::string& sample_id,
    const std::string& class_id)
{
    const int label = class_id.empty() ? -1 : annotation_class_label(binding(), class_id);
    if (label < 0 && !class_id.empty()) {
        throw std::runtime_error("Annotation class does not exist");
    }
    TaskSampleBinding& sample = require_sample(sample_id);
    sample.class_label = label;
    refresh_classification_annotation(binding().classes, sample);
    refresh_supervision({{sample_id, &sample}});
}

void TaskWorkspaceService::set_detection_boxes(
    const std::string& sample_id, const std::vector<jocelin::meta::BboxComp>& boxes,
    bool confirmed_empty)
{
    if (task().task != "od") {
        throw std::runtime_error("detection boxes require an OD Task");
    }
    TaskSampleBinding& sample = require_sample(sample_id);
    if (!accepts_image_count(task().task, sample)) {
        throw std::runtime_error("OD annotation requires exactly one image per sample");
    }
    for (const jocelin::meta::BboxComp& value : boxes) {
        if (!find_annotation_class_by_label(binding(), value.class_label)) {
            throw std::runtime_error("invalid detection class label");
        }
        const jocelin::geo::RotatedBBox& box = value.box;
        if (value.score || box.theta != 0.0 || !std::isfinite(box.x_center) ||
            !std::isfinite(box.y_center) || !std::isfinite(box.width) || !std::isfinite(box.height) ||
            box.width <= 0 || box.height <= 0) {
            throw std::runtime_error("an OD annotation requires a finite, horizontal box without a score");
        }
    }
    sample.bbox_comps = boxes;
    // Only an explicit review confirms that an empty target is a negative sample.
    sample.annotation_state = boxes.empty() && !confirmed_empty ? "unannotated" : "annotated";
    refresh_supervision({{sample_id, &sample}});
}

std::string TaskWorkspaceService::add_class(
    const std::string& name,
    const std::string& color)
{
    if (name.empty()) {
        throw std::runtime_error("class name cannot be empty");
    }
    if (std::any_of(binding().classes.begin(), binding().classes.end(),
                    [&name](const AnnotationClass& value) {
                        return equal_folded(value.name, name);
                    })) {
        throw std::runtime_error("class name already exists");
    }
    if (task().task == "sg" && binding().classes.size() >= 256) {
        throw std::runtime_error("all segmentation class labels are in use");
    }
    const int color_index = static_cast<int>(binding().classes.size()) + (task().task == "sg" ? 0 : 1);
    const std::string id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    binding().classes.push_back({id, name, color.empty() ? default_class_color(color_index) : color});
    refresh_supervision();
    return id;
}

void TaskWorkspaceService::rename_class(const std::string& class_id, const std::string& name) {
    if (name.empty()) {
        throw std::runtime_error("class name cannot be empty");
    }
    if (std::any_of(binding().classes.begin(), binding().classes.end(),
                    [&class_id, &name](const AnnotationClass& value) {
                        return value.id != class_id && equal_folded(value.name, name);
                    })) {
        throw std::runtime_error("class name already exists");
    }
    AnnotationClass& value = require_class(class_id);
    value.name = name;
    refresh_supervision();
}

void TaskWorkspaceService::set_class_color(const std::string& class_id, const std::string& color) {
    require_class(class_id).color = color;
}

std::vector<int> TaskWorkspaceService::remove_class(const std::string& class_id) {
    TaskDatasetBinding& data = binding();
    const int removed = annotation_class_label(data, class_id);
    if (removed < 0 || (task().task == "sg" && removed == 0)) {
        throw std::runtime_error("The selected annotation class cannot be removed");
    }
    std::vector<int> labels(data.classes.size());
    for (size_t label = 0; label < labels.size(); ++label) {
        const int index = static_cast<int>(label);
        labels[label] = index == removed ? -1 : index - (index > removed ? 1 : 0);
    }
    remap_node_annotations(data, labels, true);
    data.classes.erase(data.classes.begin() + removed);
    if (task().task == "sg") {
        for (auto& sample : data.samples) {
            refresh_segmentation_annotation(data.classes, sample);
        }
    }
    refresh_supervision();
    return labels;
}

std::vector<int> TaskWorkspaceService::move_class(const std::string& class_id, int direction) {
    TaskDatasetBinding& data = binding();
    const int label = annotation_class_label(data, class_id);
    if (label < 0) {
        throw std::runtime_error("Annotation class does not exist");
    }
    const int target = label + (direction < 0 ? -1 : 1);
    const int first_movable = task().task == "sg" ? 1 : 0;
    if (label < first_movable || target < first_movable || static_cast<size_t>(target) >= data.classes.size()) {
        return {};
    }
    std::vector<int> labels(data.classes.size());
    std::iota(labels.begin(), labels.end(), 0);
    std::swap(labels[label], labels[target]);
    remap_node_annotations(data, labels, false);
    std::swap(data.classes[label], data.classes[target]);
    return labels;
}

void TaskWorkspaceService::set_class_visible(const std::string& class_id, bool visible) {
    auto& value = require_class(class_id);
    if (value.visible == visible) return;
    value.visible = visible;
}

void TaskWorkspaceService::set_class_locked(const std::string& class_id, bool locked) {
    auto& value = require_class(class_id);
    if (value.locked == locked) return;
    value.locked = locked;
}

bool TaskWorkspaceService::inference_class_space_matches(const jocelin::model::ModelEntry& model) const {
    return inference_labels(training_classes(), model).has_value();
}

ModelPatchSettings TaskWorkspaceService::model_patch_settings(const jocelin::model::ModelEntry& model) const {
    ModelPatchSettings settings;
    if (model.asset_directory.empty()) {
        return settings;
    }
    QFile run(QDir(QString::fromStdString(model.asset_directory)).filePath("run.json"));
    if (!run.open(QIODevice::ReadOnly)) {
        return settings;
    }
    const QJsonDocument document = QJsonDocument::fromJson(run.readAll());
    if (!document.isObject()) {
        return settings;
    }
    const QJsonObject record = document.object();
    settings.by_patch = record.value("by_patch").toBool(false);
    // A record that announces patch mode without usable sizes must fail in Core
    // instead of silently running the weights at another geometry.
    const QJsonArray patch = record.value("patch_size").toArray();
    const QJsonArray step = record.value("step_size").toArray();
    settings.patch_size = {patch.size() == 2 ? patch[0].toInt() : 0,
                           patch.size() == 2 ? patch[1].toInt() : 0};
    settings.step_size = {step.size() == 2 ? step[0].toInt() : 0,
                          step.size() == 2 ? step[1].toInt() : 0};
    return settings;
}

InferenceInputs TaskWorkspaceService::build_inference_request(
    const jocelin::config::Device& device,
    const jocelin::model::ModelEntry& model,
    const jocelin::model::ModelWeight& weight, const std::string& output_directory,
    const QSet<QString>& image_paths, const TaskNodeConfig* settings) const
{
    const auto& config = settings ? *settings : task();
    const jocelin::config::ToolType task_type = jocelin::config::tool_type_from_string(config.task);
    const auto& output = output_directory.empty() ? config.inference_output_directory : output_directory;
    if (weight.path.empty()) throw std::runtime_error("select a model weight");
    if (weight.format == jocelin::config::WeightType::OpenVino) {
        const QStringList missing = ModelWeightAssets::missing(weight);
        if (!missing.isEmpty()) {
            throw std::runtime_error(("OpenVINO weight assets are missing or invalid: " + missing.join(", ")).toStdString());
        }
        if (!weight.normalization) {
            throw std::runtime_error("OpenVINO weight normalization metadata is missing");
        }
    }
    if (model.task != task_type)
        throw std::runtime_error("selected checkpoint belongs to a different task repository");
    const std::string model_scale = jocelin::config::to_string(model.model_scale);
    if (!supports_model_spec(config.task, model_scale, model.model_index)) {
        throw std::runtime_error("checkpoint model spec is not registered for the selected task");
    }
    if (output.empty())
        throw std::runtime_error("configure an inference output directory");

    const std::set<std::string> requested(
        config.inference_images.begin(), config.inference_images.end());
    const auto labels = inference_labels(training_classes(), model);
    if (!labels) {
        throw std::runtime_error("selected model class space does not match the current Task");
    }
    const int num_classes = static_cast<int>(model.classes.size());
    std::vector<std::string> images;
    const AnnularCache maps = task_type == jocelin::config::ToolType::Sg ? make_annular_cache() : nullptr;
    std::vector<jocelin::inference::InferenceTarget> targets;
    for (const auto& sample : binding().samples) {
        if (!sample.selected || !accepts_image_count(config.task, sample)) {
            continue;
        }
        const auto target = inference_target(sample, *labels);
        for (size_t i = 0; i < sample.image_paths.size(); ++i) {
            const std::string& image = sample.image_paths[i];
            const auto name = QFileInfo(QString::fromStdString(image)).fileName().toStdString();
            const bool include = image_paths.isEmpty()
                ? config.inference_use_all_images || requested.count(image) != 0 || requested.count(name) != 0
                : image_paths.contains(QString::fromStdString(image));
            if (include) {
                images.push_back(image);
                targets.push_back(target);
                set_input_geometry(targets.back(), sample, i, maps);
            }
        }
    }
    if (images.empty()) throw std::runtime_error("select at least one valid Task image for inference");

    jocelin::inference::InferenceRequest request;
    request.config = config.inference_config;
    jocelin::config::AiConfig& backend = request.config;
    backend.tool_type = model.task;
    backend.model_index = model.model_index;
    backend.model_scale = model.model_scale;
    backend.batch_size = config.inference_batch_size;
    backend.num_classes = num_classes;
    backend.image_width = model.image_width;
    backend.image_height = model.image_height;
    backend.weight_type = weight.format;
    backend.device = device;
    backend.require_checkpoint_match = true;
    backend.use_checkpoint_config = true;
    request.weight_path = weight.path;
    request.selected_weight_id = weight.id;
    request.available_weights = model.weights;
    configure_inference_output(request, output, model_patch_settings(model), config.patch_repair);
    return {std::move(request), {std::move(images), std::move(targets)}};
}

void TaskWorkspaceService::record_training_started(const std::string& model_id) {
    if (model_id.empty())
        throw std::runtime_error("training model id cannot be empty");
    task().runtime.training_model_id = model_id;
}

void TaskWorkspaceService::record_inference_started() {
    task().runtime.inference_status = "running";
}

const jocelin::inference::InferenceMetric& TaskWorkspaceService::full_metrics(
    const InferenceResultSet& results) const {
    if (!results.full_metrics) {
        std::vector<const ResultReference*> all;
        all.reserve(results.samples.size());
        for (const auto& entry : results.samples) {
            all.push_back(&entry);
        }
        results.full_metrics = metrics(results, all);
    }
    return *results.full_metrics;
}

jocelin::inference::InferenceMetric TaskWorkspaceService::metrics(
    const InferenceResultSet& results, const std::vector<const ResultReference*>& selected) const {
    return scope_metrics(task().task, task().model_list.find(results.model_id), selected);
}

void TaskWorkspaceService::record_inference_result(
    jocelin::inference::InferenceReport report,
    const std::string& model_id,
    const std::string& weight_id,
    const std::string& output_directory,
    const std::map<std::string, double>& inference_times_ms, bool stopped)
{
    auto& runtime = task().runtime;

    const auto* model = task().model_list.find(model_id);
    const auto* weight = model ? jocelin::model::find_weight(*model, weight_id) : nullptr;
    if (!weight) {
        throw std::runtime_error("inference result must reference this TaskNode's model and weight");
    }
    InferenceResultSet set;
    set.model_id = model_id;
    set.weight_id = weight_id;
    set.weight_format = jocelin::config::to_string(weight->format);
    set.result_directory = output_directory;

    const char* report_task = std::visit([](const auto& batch) {
        return result_task<typename decltype(batch.samples)::value_type>();
    }, report);
    if (task().task != report_task) {
        throw std::runtime_error("inference result task does not match this TaskNode");
    }

    QHash<QString, const TaskSampleBinding*> samples_by_path;
    for (const TaskSampleBinding& sample : binding().samples) {
        for (const std::string& input : sample.image_paths) {
            const QString path = QFileInfo(QString::fromStdString(input)).absoluteFilePath();
            if (!samples_by_path.contains(path)) {
                samples_by_path.insert(path, &sample);
            }
        }
    }
    QHash<QString, double> image_times;
    for (const auto& [path, time_ms] : inference_times_ms) {
        if (std::isfinite(time_ms) && time_ms >= 0.0) {
            image_times.insert(QFileInfo(QString::fromStdString(path)).absoluteFilePath(), time_ms);
        }
    }

    auto existing = std::find_if(runtime.results.begin(), runtime.results.end(), [&](const auto& item) {
        return item.model_id == model_id && item.weight_id == weight_id;
    });
    QSet<QString> updated;
    std::visit([&](auto& batch) {
        if (!stopped) { set.full_metrics = std::move(batch.metrics); }
        const size_t prior = existing == runtime.results.end() ? 0 : existing->samples.size();
        set.samples.reserve(std::max(prior, batch.samples.size()));
        for (auto& record : batch.samples) {
            const QString path = QFileInfo(QString::fromStdString(record.image_path)).absoluteFilePath();
            const TaskSampleBinding* sample = samples_by_path.value(path, nullptr);
            if (!sample) {
                throw std::runtime_error("inference result has no bound source_sample_id");
            }
            updated.insert(path);
            auto& reference = set.samples.emplace_back();
            reference.source_sample_id = sample->sample_id;
            const auto timing = image_times.constFind(path);
            if (timing != image_times.cend()) {
                reference.inference_time_ms = timing.value();
            }
            reference.result = std::move(record);
        }
    }, report);

    // One sample may own multiple images. Retain only unchanged, still-bound images.
    if (existing != runtime.results.end()) {
        std::vector<ResultReference*> retained;
        for (auto& entry : existing->samples) {
            const QString path = std::visit([](const auto& value) {
                return QFileInfo(QString::fromStdString(value.image_path)).absoluteFilePath();
            }, entry.result);
            const TaskSampleBinding* sample = samples_by_path.value(path, nullptr);
            if (sample && sample->sample_id == entry.source_sample_id && !updated.contains(path)) {
                retained.push_back(&entry);
            }
        }
        if (!retained.empty()) {
            set.full_metrics.reset();
            set.samples.reserve(set.samples.size() + retained.size());
            for (auto* entry : retained) {
                set.samples.push_back(std::move(*entry));
            }
        }
        runtime.results.erase(existing);
    }
    runtime.results.push_back(std::move(set));
    runtime.inference_status = stopped ? "stopped" : "completed";
}

} // namespace studio
