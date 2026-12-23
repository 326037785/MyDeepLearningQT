#pragma once

#include "modules/execution/application/task_activity.h"
#include "modules/task/ui/samples/sample_filter.h"

#include "modules/task/application/model_weight_selection.h"
#include "modules/task/application/task_workspace_service.h"

#include <QStringList>
#include <QWidget>

#include <array>
#include <functional>
#include <memory>

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTabWidget;
class QToolButton;

namespace studio {

struct TrainingProgress;
struct InferencePreview;

class JobQueuePanel;
class RuntimeReview;
class SampleBrowser;
class ClassificationAnnotationWidget;
class DetectionAnnotationWidget;
class DatasetSelectionView;
class DatasetSplitView;
class InferenceWorkspace;
class ResultsWorkspace;
class SegmentationAnnotationWidget;
class SegmentationClasses;
class TrainingWorkspace;
class ProjectModelBrowser;
struct TrainingLaunchRequest;
struct InferenceLaunchRequest;

class TaskWorkspace final : public QWidget {
public:
    TaskSampleFilters filters;
    enum class Step { Data = 0, Annotation, Split, Training, Inference, Results };

    explicit TaskWorkspace(QWidget* parent = nullptr);
    void bind(WorkflowGraph* graph, int node_id);
    void refresh_models();
    void clear();
    void refresh();
    void activate_step(Step step);
    Step active_step() const { return active_step_; }
    void set_activity(TaskActivity activity);
    void update_queue(const std::vector<QueueRow>& rows);
    std::function<void(quint64, QueueAction)> queue_action;
    bool confirm_annotation_transition();

    void training_started(int epochs);
    void update_training_progress(const TrainingProgress& progress);
    void finish_training(bool stopped,
                         bool failed);
    void inference_started(const QString& model_id, const QString& weight_id);
    void inference_preview(InferencePreview preview);
    void update_inference_progress(size_t done, size_t total, const QString& image, double ms_per_image);
    void finish_inference(bool failed);

    std::function<void()> back_requested;
    std::function<void()> changed;
    std::function<bool(int, DatasetConfig, int, const TaskDatasetBinding*)> dataset_replace_requested;
    std::function<void(int node_id)> dataset_requested;
    std::function<void(int node_id, const TrainingLaunchRequest&)> train_requested;
    std::function<void()> stop_training_requested;
    std::function<void()> pause_training_requested;
    std::function<void(const QString&, const QString&)> run_details_requested;
    std::function<void(int node_id)> import_model_requested;
    std::function<void(int node_id, const QString&)> export_model_requested;
    std::function<void(int node_id, const QStringList&)> delete_models_requested;
    std::function<void(int node_id, const ModelWeightSelection&)> delete_model_weights_requested;
    std::function<void(int node_id, const QString&, const QString&)> delete_model_weight_requested;
    std::function<void(int node_id)> clear_models_requested;
    std::function<void(int node_id, const InferenceLaunchRequest&)> infer_requested;
    std::function<void(int node_id, const QString&, const QString&, jocelin::config::WeightType)> convert_weight_requested;
    std::function<void(const QString&)> status;

private:
    SampleBrowser* annotation_browser_ = nullptr;
    QWidget* build_annotation_page();
    void build_segmentation_classes();
    void refresh_segmentation_classes(const std::string& class_id);
    const AnnotationClass* selected_segmentation_class() const;
    std::string add_annotation_class(const QString& name);
    std::string choose_annotation_class();
    void refresh_annotation();
    void refresh_inference_result();
    void refresh_step_availability();
    void highlight_step(int index);
    void discard_review();
    void open_annotation_sample(const QString& sample_id, const QStringList& sample_ids);
    void domain_changed();

    WorkflowGraph* graph_ = nullptr;
    int node_id_ = 0;
    std::unique_ptr<TaskWorkspaceService> service_;
    QLabel* identity_ = nullptr;
    QLabel* context_ = nullptr;
    JobQueuePanel* queue_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    RuntimeReview* review_ = nullptr;
    QToolButton* back_ = nullptr;
    DatasetSelectionView* data_ = nullptr;
    SegmentationAnnotationWidget* segmentation_ = nullptr;
    ClassificationAnnotationWidget* classification_ = nullptr;
    DetectionAnnotationWidget* detection_annotation_ = nullptr;
    DatasetSplitView* split_ = nullptr;
    TrainingWorkspace* training_ = nullptr;
    InferenceWorkspace* inference_ = nullptr;
    ResultsWorkspace* results_ = nullptr;
    ProjectModelBrowser* annotation_models_ = nullptr;
    QWidget* annotation_models_tab_ = nullptr;
    QComboBox* annotation_weight_branch_ = nullptr;
    QTabWidget* segmentation_inspector_ = nullptr;
    QListWidget* segmentation_classes_ = nullptr;
    SegmentationClasses* segmentation_class_editor_ = nullptr;
    QTabWidget* classification_inspector_ = nullptr;
    QTabWidget* detection_inspector_ = nullptr;
    std::array<QPushButton*, 6> step_buttons_{};
    Step active_step_ = Step::Data;
    bool runtime_busy_ = false;
    bool split_dirty_ = false;
    bool inference_dirty_ = false;
    bool annotation_binding_dirty_ = true;
    bool annotation_result_dirty_ = true;
};

} // namespace studio
