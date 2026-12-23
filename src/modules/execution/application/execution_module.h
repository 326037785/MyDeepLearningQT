#pragma once
#include "modules/project/application/project_manager.h"
#include "modules/execution/application/execution_context.h"
#include "modules/workflow/ui/node_workspace.h"
#include <QCoreApplication>
#include <functional>
#include <optional>
#include <deque>
#include <runtime/device_service.h>
#include "modules/task/application/task_launch_requests.h"
namespace studio {
class ExecutionModule final : public QObject {
    Q_DECLARE_TR_FUNCTIONS(studio::ExecutionModule)
public:
    ExecutionModule(ProjectManager& project, NodeWorkspace& workspace, QWidget* parent);
    bool is_running() const;
    void start_training(int node_id);
    void start_training(int node_id, const TrainingLaunchRequest& launch);
    void start_inference(int node_id, const InferenceLaunchRequest& launch);
    void start_weight_conversion(int node_id, const QString& model_id, const QString& weight_id,
                                 jocelin::config::WeightType target = jocelin::config::WeightType::Onnx);
    void stop();
    void pause();
    std::function<void(const QString&)> log;
    std::function<void()> show_log;
    std::function<void(const QString&, int)> status;
    std::function<void(bool)> editing_changed;
    std::function<void(const QString&, const char*)> runtime_status;
    std::function<void()> changed;
private:
    struct TrainPlan {
        TrainingLaunchRequest launch;
        TrainingSettings settings;
        std::string scale;
        int index;
        jocelin::runtime::ComputeDevice device;
        std::string source_weight_id;
    };
    struct InferPlan {
        InferenceLaunchRequest launch;
        jocelin::config::AiConfig config;
        int batch;
        PatchRepairMode repair;
        bool all_images;
        std::vector<std::string> images;
    };
    struct Pending {
        QueueRow row;
        std::variant<TrainPlan, InferPlan> plan;
    };
    std::deque<Pending> pending_;
    QueueRow current_;
    bool dispatching_ = false;
    void dispatch(int node_id);
    void publish_queue();
    void control(quint64 id, QueueAction action);
    void launch_training(int node_id, const TrainingLaunchRequest& launch, TrainPlan* plan);
    void launch_inference(int node_id, const InferenceLaunchRequest& launch, InferPlan* plan);
    quint64 begin(int node_id, ExecutionOperation operation);
    bool owns_execution() const;
    bool accepts(quint64 id) const;
    void activate();
    void finalize(quint64 id, const std::function<bool()>& commit);
    TrainingJob* running_training() const;
    void bind_training(TrainingJob& job, quint64 id);
    void bind_inference(InferenceJob& job, quint64 id);

    WorkflowGraph& graph();
    void message(const QString& text, int timeout = 0);
    void training_progress(const TrainingProgress& progress);
    void append_training_log(const QString& message);
    void training_log(const QString& message);
    void training_warning(const QString& message);
    bool training_completed(const TrainingOutcome& result);
    void inference_progress(size_t done, size_t total, const QString& image, double ms_per_image);
    bool inference_completed(InferenceOutcome outcome);
    bool weight_conversion_completed(const ConversionOutcome& outcome);
    ProjectManager& project_;
    NodeWorkspace& workspace_;
    QWidget* dialog_parent_;
    quint64 next_id_ = 0;
    std::optional<ExecutionContext> active_;
};
} // namespace studio
