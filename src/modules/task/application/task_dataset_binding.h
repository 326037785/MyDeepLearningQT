#pragma once

#include "modules/workflow/model/workflow.h"

#include <string>
#include <vector>

namespace studio {

struct BindingSyncResult {
    bool changed = false;
    std::vector<std::string> notes;
};

QSize roi_image_size(const std::string& path);
std::string normalized_split(std::string split);
std::string stable_sample_id(const std::vector<std::string>& image_paths);
std::string default_class_color(int color_index);

const AnnotationClass* find_annotation_class(
    const TaskDatasetBinding& binding,
    const std::string& class_id);
int annotation_class_label(const TaskDatasetBinding& binding, const std::string& class_id);
const AnnotationClass* find_annotation_class_by_label(const TaskDatasetBinding& binding, int label);

// Identity comparison only. Input quality and availability remain task checks.
void validate_task_dataset_rebind(const TaskDatasetBinding& binding,
                                  const DatasetConfig& dataset);
// Leaves Task configuration, class schema and ModelList intact.
void clear_task_dataset_state(TaskNodeConfig& task);

// Synchronizes the Task-side binding with the one connected raw Dataset.
// Existing Task annotations, selection, splits, and stable class identities
// remain authoritative while raw sample membership follows the Dataset.
BindingSyncResult synchronize_task_dataset_binding(
    WorkflowGraph& graph,
    int node_id);

// Refreshes every Task connected to a Dataset after its raw inventory changes.
// The UI uses this command instead of walking graph edges itself.
bool synchronize_task_bindings_for_dataset(
    WorkflowGraph& graph,
    int node_id);

} // namespace studio
