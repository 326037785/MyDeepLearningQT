#pragma once

#include "modules/task/application/model_weight_selection.h"
#include "modules/task/application/task_launch_requests.h"

#include <common/model/model_list.h>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <vector>

class QLabel;

namespace studio {

struct TrainingProgress;

class TrainingMonitor;
class TrainingSettingsPanel;
class ProjectModelBrowser;
class TaskWorkspaceService;

class TrainingWorkspace final : public QWidget {
public:
    explicit TrainingWorkspace(QWidget* parent = nullptr);
    void set_service(TaskWorkspaceService* service);
    void set_models(const std::vector<jocelin::model::ModelEntry>& models);
    void refresh();
    void request_start();
    void set_busy(bool busy);
    void set_queue_enabled(bool enabled);
    void begin(int epochs);
    void update_progress(const TrainingProgress& progress);
    void show_execution_state(const QString& state);
    void finish(bool stopped, bool failed);
    std::function<void(const TrainingLaunchRequest&)> start_requested;
    std::function<void()> stop_requested;
    std::function<void()> pause_requested;
    std::function<void(const QString&, const QString&)> run_details_requested;
    std::function<void(const QString&, const QString&, jocelin::config::WeightType)> convert_weight_requested;
    std::function<void()> import_model_requested;
    std::function<void(const ModelWeightSelection&)> export_model_requested;
    std::function<void(const QString&)> rename_model_requested;
    std::function<void(const QStringList&)> delete_models_requested;
    std::function<void(const ModelWeightSelection&)> delete_model_weights_requested;
    std::function<void(const QString&, const QString&)> delete_model_weight_requested;
    std::function<void()> clear_models_requested;
    std::function<void()> changed;

private:
    void populate_models();
    const jocelin::model::ModelEntry* controlled_model() const;
    void update_model_compatibility();
    TaskWorkspaceService* service_ = nullptr;
    bool training_busy_ = false;
    TrainingSettingsPanel* settings_ = nullptr;
    TrainingMonitor* monitor_ = nullptr;
    ProjectModelBrowser* model_browser_ = nullptr;
    QLabel* source_status_ = nullptr;
    std::vector<jocelin::model::ModelEntry> models_;
    QString model_compatibility_severity_;
    bool rebuilding_ = false;
};

} // namespace studio
