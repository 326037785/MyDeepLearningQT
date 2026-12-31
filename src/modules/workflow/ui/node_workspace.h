#pragma once

#include "modules/execution/application/task_activity.h"
#include "modules/task/ui/samples/sample_filter.h"

#include "modules/task/application/model_weight_selection.h"
#include "modules/workflow/model/workflow.h"

#include <inference/inference_service.h>
#include <training/training_service.h>

#include <QStringList>
#include <QWidget>

#include <functional>

class QLabel;
class QVBoxLayout;

namespace studio {

struct TrainingProgress;
struct InferencePreview;

class TaskWorkspace;
struct TrainingLaunchRequest;
struct InferenceLaunchRequest;

// Hosts either the raw Dataset workspace or the complete six-step Task
// workspace. Task-specific state and commands remain inside TaskWorkspace.
class NodeWorkspace final : public QWidget {
public:
    explicit NodeWorkspace(QWidget* parent = nullptr);

    void edit_node(
        WorkflowGraph* graph,
        int node_id,
        const QString& dataset_directory);
    void refresh_models();
    const TaskNodeConfig* current_task_config() const;
    void clear_node();
    QString workflow_id;
    void clear_filters() { filters_.clear(); }
    bool confirm_annotation_transition();
    void show_inference();
    void set_activity(TaskActivity activity);
    void update_queue(const std::vector<QueueRow>& rows);
    std::function<void(quint64, QueueAction)> queue_action;
    void training_started(int node_id, int epochs);
    void update_training_progress(
        int node_id,
        const TrainingProgress& progress);
    void finish_training(
        int node_id,
        bool stopped,
        bool failed);
    void inference_started(int node_id, const QString& model_id, const QString& weight_id);
    void inference_preview(int node_id, InferencePreview preview);
    void update_inference_progress(
        int node_id,
        size_t done,
        size_t total,
        const QString& image,
        double ms_per_image);
    void finish_inference(int node_id, bool failed);

    std::function<void()> back_requested;
    std::function<void()> changed;
    std::function<bool(int, DatasetConfig, int, const TaskDatasetBinding*)> dataset_replace_requested;
    std::function<void(int node_id, const TrainingLaunchRequest&)> training_launch_requested;
    std::function<void(int node_id, const InferenceLaunchRequest&)> infer_requested;
    std::function<void(int node_id, const QString&, const QString&, jocelin::config::WeightType)> convert_weight_requested;
    std::function<void()> stop_requested;
    std::function<void()> pause_requested;
    std::function<void(const QString&, const QString&)> run_details_requested;
    std::function<void(int node_id)> import_model_requested;
    std::function<void(int node_id, const ModelWeightSelection&)> export_model_requested;
    std::function<void(int node_id, const QString&)> rename_model_requested;
    std::function<void(int node_id, const QStringList&)> delete_models_requested;
    std::function<void(int node_id, const ModelWeightSelection&)> delete_model_weights_requested;
    std::function<void(int node_id, const QString&, const QString&)> delete_model_weight_requested;
    std::function<void(int node_id)> clear_models_requested;
    std::function<void(int node_id)> node_requested;
    std::function<void(const QString&)> status;

private:
    std::map<std::pair<QString, int>, TaskSampleFilters> filters_;
    std::pair<QString, int> filter_key_;
    void rebuild();
    QWidget* dataset_page();
    QWidget* task_page();
    bool has_current_node(NodeKind kind) const;

    WorkflowGraph* graph_ = nullptr;
    int node_id_ = 0;
    QString dataset_directory_;
    QLabel* title_ = nullptr;
    QWidget* header_ = nullptr;
    QVBoxLayout* content_ = nullptr;
    QWidget* page_ = nullptr;
    TaskWorkspace* task_workspace_ = nullptr;
    TaskActivity activity_;
};

} // namespace studio
