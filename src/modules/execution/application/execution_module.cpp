#include "modules/execution/application/execution_module.h"
#include "common/ui/busy_progress_dialog.h"
#include "modules/project/ui/project_operation.h"
#include "modules/project/storage/project_storage.h"
#include "modules/task/application/annular_samples.h"
#include "modules/task/application/annotation/classification_annotation_state.h"
#include "modules/task/application/catalog/model_spec_catalog.h"
#include "modules/task/integration/storage/model_weight_assets.h"
#include "modules/task/presentation/sample_presentation.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/application/task_launch_requests.h"
#include "modules/model_management/application/weight_conversion.h"
#include <checkpoint/checkpoint_catalog.h>
#include <common/model/model_weight_matcher.h>
#include <infer_network/conversion/onnx/native_export.h>
#include <infer_network/ov/cls/cls_native_export.h>
#include <infer_network/ov/od/od_native_export.h>
#include <infer_network/ov/sg/sg_native_export.h>
#ifdef STUDIO_HAS_TENSORRT
#include <infer_network/trt/common/native_export.h>
#endif
#include <runtime/device_service.h>
#include <runtime/inference_route.h>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QSettings>
#include <QScopedValueRollback>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace studio {
namespace {
QString conversion_format_name(jocelin::config::WeightType type) {
    using jocelin::config::WeightType;
    switch (type) {
    case WeightType::Onnx: return QStringLiteral("ONNX");
    case WeightType::OpenVino: return QStringLiteral("OpenVINO");
    case WeightType::TensorRt: return QStringLiteral("TensorRT");
    default: throw std::invalid_argument("unsupported conversion format");
    }
}

bool select_compute_device(
    QWidget* parent,
    jocelin::runtime::ComputeDevice* selected)
{
    const auto devices =
        jocelin::runtime::available_compute_devices();
    if (devices.empty()) {
        QMessageBox::critical(
            parent,
            QObject::tr("No compute device"),
            QObject::tr("No supported CPU or GPU device is available."));
        return false;
    }
    std::vector<jocelin::runtime::ComputeDevice> gpu_devices;
    for (const auto& device : devices)
        if (device.device.type == jocelin::config::DeviceType::Gpu)
            gpu_devices.push_back(device);
    if (gpu_devices.empty()) {
        *selected = devices.front();
        return true;
    }
    bool accepted = false;
    const QString type_choice = QInputDialog::getItem(
        parent,
        QObject::tr("Compute device"),
        QObject::tr("Device type"),
        {QObject::tr("CPU"), QObject::tr("GPU")},
        1,
        false,
        &accepted);
    if (!accepted) return false;
    if (type_choice == QObject::tr("CPU")) {
        *selected = devices.front();
        return true;
    }
    QStringList labels;
    for (const auto& device : gpu_devices)
        labels.push_back(QString::fromStdString(device.display_name));
    const QString gpu_choice = QInputDialog::getItem(
        parent,
        QObject::tr("Compute device"),
        QObject::tr("GPU"),
        labels,
        0,
        false,
        &accepted);
    if (!accepted) return false;
    const int index = labels.indexOf(gpu_choice);
    if (index < 0) return false;
    *selected = gpu_devices[static_cast<size_t>(index)];
    return true;
}

} // namespace

ExecutionModule::ExecutionModule(ProjectManager& project, NodeWorkspace& workspace, QWidget* parent)
    : QObject(parent), project_(project), workspace_(workspace), dialog_parent_(parent) {
    workspace_.training_launch_requested = [this](int id, const TrainingLaunchRequest& request) { start_training(id, request); };
    workspace_.infer_requested = [this](int id, const InferenceLaunchRequest& request) { start_inference(id, request); };
    workspace_.convert_weight_requested = [this](int id, const QString& model, const QString& weight,
                                                 jocelin::config::WeightType target) {
        start_weight_conversion(id, model, weight, target);
    };
    workspace_.queue_action = [this](quint64 id, QueueAction action) { control(id, action); };
    workspace_.stop_requested = [this] { stop(); };
    workspace_.pause_requested = [this] { pause(); };
}

quint64 ExecutionModule::begin(int node_id, ExecutionOperation operation) {
    active_.emplace(ExecutionContext{++next_id_, project_.metadata().project_id,
        project_.active_workflow().id, node_id, {}, std::move(operation)});
    return active_->id;
}

bool ExecutionModule::owns_execution() const {
    return active_ && active_->project_id == project_.metadata().project_id &&
        active_->workflow_id == project_.active_workflow().id;
}

bool ExecutionModule::accepts(quint64 id) const {
    return active_ && active_->id == id && active_->phase == ExecutionPhase::Running && owns_execution();
}

void ExecutionModule::activate() {
    active_->phase = ExecutionPhase::Running;
    editing_changed(false);
    if (std::holds_alternative<ConversionExecution>(active_->operation)) {
        return;
    }
    workspace_.setEnabled(true);
    const bool training = std::holds_alternative<TrainingExecution>(active_->operation);
    const auto* model = TaskWorkspaceService(graph(), active_->node_id).find_model(active_->model_id);
    current_ = {active_->id, model ? QString::fromStdString(model->name) : active_->model_id,
                training, QueueState::Running};
    publish_queue();
    if (std::holds_alternative<TrainingExecution>(active_->operation)) {
        workspace_.training_started(active_->node_id, std::get<TrainingExecution>(active_->operation).epochs);
        workspace_.set_activity({TaskActivity::Kind::Training, active_->node_id});
    } else {
        const auto& inference = std::get<InferenceExecution>(active_->operation);
        workspace_.inference_started(active_->node_id, active_->model_id, inference.weight_id);
        workspace_.set_activity({TaskActivity::Kind::Inference, active_->node_id});
    }
}

void ExecutionModule::finalize(quint64 id, const std::function<bool()>& commit) {
    if (!active_ || active_->id != id || active_->phase == ExecutionPhase::Finalizing) {
        return;
    }
    const bool running = active_->phase == ExecutionPhase::Running;
    const bool conversion = std::holds_alternative<ConversionExecution>(active_->operation);
    active_->phase = ExecutionPhase::Finalizing;
    bool success = false;
    try {
        if (owns_execution()) {
            success = commit();
        } else {
            log(tr("Execution owner changed. Ignoring the result."));
        }
    } catch (...) {
        log(describe_current_error(ErrorDomain::Studio, tr("Cannot finalize execution")).log_text());
        show_log();
    }
    std::visit([](const auto& operation) { operation.job->deleteLater(); }, active_->operation);
    const int node_id = active_->node_id;
    if (!owns_execution()) { pending_.clear(); }
    active_.reset();
    current_ = {};
    publish_queue();
    if (running && !conversion) { workspace_.set_activity({}); }
    if (dispatching_) { return; }
    if (!pending_.empty()) {
        dispatch(node_id);
        if (active_) { return; }
        success = false;
    }
    if (running) {
        editing_changed(true);
        if (!success) { runtime_status(tr("Error"), "error"); }
        changed();
    }
}

TrainingJob* ExecutionModule::running_training() const {
    if (!active_ || !accepts(active_->id)) {
        return nullptr;
    }
    const auto* training = std::get_if<TrainingExecution>(&active_->operation);
    return training ? training->job : nullptr;
}

void ExecutionModule::bind_training(TrainingJob& job, quint64 id) {
    job.progress = [this, id](const TrainingProgress& progress) {
        if (accepts(id)) { training_progress(progress); }
    };
    job.log = [this, id](const QString& text) {
        if (accepts(id)) { training_log(text); }
    };
    job.warning = [this, id](const QString& text) {
        if (accepts(id)) { training_warning(text); }
    };
    job.paused = [this, id] {
        if (!accepts(id)) { return; }
        if (current_.state == QueueState::Stopping) { return; }
        current_.state = QueueState::Paused;
        publish_queue();
        const QString text = tr("Training paused");
        training_log(text);
        message(text);
    };
    job.completed = [this, id](const TrainingOutcome& result) {
        finalize(id, [&] { return training_completed(result); });
    };
}

void ExecutionModule::bind_inference(InferenceJob& job, quint64 id) {
    job.paused = [this, id] {
        if (accepts(id) && current_.state == QueueState::Pausing) {
            current_.state = QueueState::Paused;
            publish_queue();
        }
    };
    job.warning = [this, id](const QString& message) {
        if (!accepts(id)) { return; }
        log(message);
        show_log();
        auto* warning = new QMessageBox(QMessageBox::Warning, tr("Inference device fallback"),
                                       message, QMessageBox::Ok, dialog_parent_);
        warning->setAttribute(Qt::WA_DeleteOnClose);
        warning->open();
    };
    job.progress = [this, id](size_t done, size_t total, const QString& image, double ms_per_image) {
        if (accepts(id)) { inference_progress(done, total, image, ms_per_image); }
    };
    job.preview_ready = [this, id](InferencePreview preview) {
        if (accepts(id)) {
            workspace_.inference_preview(active_->node_id, std::move(preview));
        }
    };
    job.completed = [this, id](InferenceOutcome outcome) {
        finalize(id, [&] { return inference_completed(std::move(outcome)); });
    };
}

WorkflowGraph& ExecutionModule::graph() { return project_.active_workflow().document.graph; }
bool ExecutionModule::is_running() const { return active_.has_value() || !pending_.empty() || dispatching_; }

void ExecutionModule::publish_queue() {
    std::vector<QueueRow> rows;
    if (current_.id) { rows.push_back(current_); }
    for (const Pending& item : pending_) { rows.push_back(item.row); }
    workspace_.update_queue(rows);
}

void ExecutionModule::dispatch(int node_id) {
    QScopedValueRollback<bool> guard(dispatching_, true);
    // A rejected launch finalizes synchronously. Skip it without recursive dispatch.
    while (!active_ && !pending_.empty()) {
        Pending next = std::move(pending_.front());
        pending_.pop_front();
        publish_queue();
        if (auto* plan = std::get_if<TrainPlan>(&next.plan)) {
            launch_training(node_id, plan->launch, plan);
        } else {
            auto& inference = std::get<InferPlan>(next.plan);
            launch_inference(node_id, inference.launch, &inference);
        }
    }
}

void ExecutionModule::control(quint64 id, QueueAction action) {
    if (action == QueueAction::Cancel || action == QueueAction::MoveUp) {
        const auto it = std::find_if(pending_.begin(), pending_.end(),
            [id](const Pending& item) { return item.row.id == id; });
        if (it == pending_.end()) { return; }
        if (action == QueueAction::Cancel) { pending_.erase(it); }
        else if (it != pending_.begin()) { std::iter_swap(it, it - 1); }
        publish_queue();
        return;
    }
    if (!accepts(id) || !current_.controllable || current_.state == QueueState::Stopping) { return; }
    TrainingJob* training = running_training();
    auto* inference = std::get_if<InferenceExecution>(&active_->operation);
    if (!training && !inference) { return; }
    if (action == QueueAction::Stop) {
        current_.state = QueueState::Stopping;
        if (training) { training->request_stop(); }
        else { inference->job->request_stop(); }
    } else if (action == QueueAction::Pause && current_.state == QueueState::Running) {
        current_.state = QueueState::Pausing;
        if (training) { training->request_pause(); }
        else { inference->job->request_pause(); }
    } else if (action == QueueAction::Resume && current_.state == QueueState::Paused) {
        if (training) {
            if (!training->request_resume()) { return; }
            training_log(tr("Training resumed"));
            message(tr("Training resumed"));
        } else {
            inference->job->request_resume();
        }
        current_.state = QueueState::Running;
    }
    publish_queue();
}
void ExecutionModule::start_training(int node_id) {
    start_training(node_id, TrainingLaunchRequest{});
}
void ExecutionModule::stop() {
    control(current_.id, QueueAction::Stop);
}
void ExecutionModule::pause() {
    control(current_.id, QueueAction::Pause);
}
void ExecutionModule::message(const QString& text, int timeout) { status(text, timeout); }

void ExecutionModule::training_progress(const TrainingProgress& progress) {
    current_.percent = progress.total_epochs > 0 ? progress.epoch * 100 / progress.total_epochs : 0;
    publish_queue();
    if (auto* model = TaskWorkspaceService(graph(), active_->node_id).find_model(active_->model_id)) {
        model->completed_epochs = progress.epoch;
        model->training_loss = progress.result.loss;
        if (progress.result.validation_metric && std::isfinite(*progress.result.validation_metric)) {
            model->metric_name = progress.result.validation_metric_name;
            model->metric = *progress.result.validation_metric;
        }
        project_.mark_active_dirty();
    }
    if (graph().nodes().count(active_->node_id) != 0) {
        workspace_.update_training_progress(active_->node_id, progress);
    }
    message(tr("Training epoch %1 / %2").arg(progress.epoch).arg(progress.total_epochs));
}

void ExecutionModule::append_training_log(const QString& message) {
    const QString& path = std::get<TrainingExecution>(active_->operation).log_path;
    if (path.isEmpty()) { return; }
    QFile file(path);
    const QByteArray line = (QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) +
                             "  " + message + "\n").toUtf8();
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text) ||
        file.write(line) != line.size() || !file.flush()) {
        log(tr("Cannot append to %1: %2").arg(path, file.errorString()));
    }
}

void ExecutionModule::training_log(const QString& message) {
    log("[train] " + message);
    append_training_log(message);
}

void ExecutionModule::training_warning(const QString& message) {
    auto* warning = new QMessageBox(QMessageBox::Warning, tr("Training device fallback"),
                                   message, QMessageBox::Ok, dialog_parent_);
    warning->setAttribute(Qt::WA_DeleteOnClose);
    warning->open();
}

bool ExecutionModule::training_completed(const TrainingOutcome& result) {
    auto& training = std::get<TrainingExecution>(active_->operation);
    std::optional<ErrorInfo> error = result.error;
    const int best_epoch = result.best_record ? result.best_record->epoch : 0;
    const double best_metric = result.best_record ? result.best_record->value : 0.0;
    const std::string metric_name = result.best_record ? result.best_record->name : std::string{};
    TaskWorkspaceService service(graph(), active_->node_id);
    auto* model = service.find_model(active_->model_id);
    if (model && result.stopped && !error && training.source_mode != "resume" &&
        result.last_model_path.empty() && result.best_model_path.empty()) {
        QDir directory(training.run_directory);
        const QString history = QString::fromLatin1(jocelin::training::training_history_filename);
        if ((directory.exists(history) && !directory.remove(history)) ||
            (directory.exists("training.log") && !directory.remove("training.log")) ||
            (directory.exists("run.json") && !directory.remove("run.json")) ||
            !QDir().rmdir(directory.absolutePath())) {
            error = ErrorInfo{ErrorDomain::Studio, static_cast<std::int32_t>(ErrorCode::ProjectWriteFailed),
                tr("Cannot remove stopped training directory: %1").arg(directory.absolutePath())};
        } else {
            service.remove_model(active_->model_id);
            model = nullptr;
            training.run_directory.clear();
            training.log_path.clear();
            project_.mark_active_dirty();
        }
    }
    if (model) {
        if (result.total_epochs > 0) {
            model->completed_epochs = result.epoch;
            model->best_epoch = best_epoch;
            model->metric_name = metric_name;
            model->metric = best_metric;
        }

        const std::string weight_path = !result.best_model_path.empty()
            ? result.best_model_path : result.last_model_path;
        const bool has_weight = QFileInfo(QString::fromStdString(weight_path)).isFile();
        if (!error && !result.stopped && !has_weight) {
            error = ErrorInfo{ErrorDomain::Studio, static_cast<std::int32_t>(ErrorCode::TrainingCheckpointUnavailable),
                tr("Training ended without an available checkpoint: %1").arg(QString::fromStdString(weight_path))};
        }
        // The Task retains its requested dimensions. A saved model records the actual network input.
        if (!error && has_weight) {
            try {
                const auto checkpoint = jocelin::checkpoint::inspect_checkpoint(weight_path);
                model->image_width = checkpoint.image_width;
                model->image_height = checkpoint.image_height;
            } catch (const std::exception& failure) {
                error = describe_error(failure, ErrorDomain::Core);
            }
        }
        if (has_weight && !error) {
            const auto created_at =
                QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
            if (auto* weight = jocelin::model::find_training_weight(*model)) {
                weight->path = weight_path;
                weight->created_at = created_at;
                weight->supported_device_types =
                    jocelin::model::default_supported_devices(weight->format);
                weight->runtime_name = "libtorch";
                weight->artifact_version = "checkpoint-v1";
            } else {
                jocelin::model::ModelWeight created_weight;
                created_weight.id = "libtorch_fp32";
                created_weight.format = jocelin::config::WeightType::LibTorch;
                created_weight.precision = jocelin::model::WeightPrecision::Float32;
                created_weight.role = jocelin::model::WeightRole::Training;
                created_weight.path = weight_path;
                created_weight.created_at = created_at;
                created_weight.supported_device_types =
                    jocelin::model::default_supported_devices(created_weight.format);
                created_weight.runtime_name = "libtorch";
                created_weight.artifact_version = "checkpoint-v1";
                model->weights.push_back(std::move(created_weight));
            }
        }
        model->training_status = error
            ? jocelin::model::ModelTrainingStatus::Failed
            : result.stopped ? jocelin::model::ModelTrainingStatus::Stopped
                             : jocelin::model::ModelTrainingStatus::Completed;
        project_.mark_active_dirty();
    }
    bool persisted = true;
    if (!training.run_directory.isEmpty()) {
        QJsonObject run{
            {"format", "deep_learning_training_run"},
            {"run_id", training.run_id},
            {"run_number", training.run_number},
            {"model_id", active_->model_id},
            {"source_mode", training.source_mode},
            {"source_model_id", training.parent_model_id},
            {"source_weight_id", training.source_weight_id},
            {"completed_epochs", result.epoch},
            {"best_epoch", best_epoch},
            {"best_metric", best_metric},
            {"metric_name", QString::fromStdString(metric_name)},
            {"best_model", QString::fromStdString(result.best_model_path)},
            {"last_model", QString::fromStdString(result.last_model_path)},
            {"status", error ? "error" : (result.stopped ? "stopped" : "completed")},
            {"error", error ? error->diagnostic : QString{}},
            {"started_at", training.started_at},
            {"by_patch", training.by_patch},
            {"patch_size", QJsonArray{training.patch_size[0], training.patch_size[1]}},
            {"step_size", QJsonArray{training.step_size[0], training.step_size[1]}},
            {"completed_at", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};
        if (graph().nodes().count(active_->node_id) != 0) {
            TaskWorkspaceService run_service(
                graph(), active_->node_id);
            const auto& task = run_service.task();
            run["task"] = QString::fromStdString(task.task);
            run["capacity"] = training.capacity;
            run["model_index"] = training.model_index;
            run["requested_epochs"] = result.total_epochs > 0 ? result.total_epochs : training.epochs;
        }
        try {
            ProjectStorage::write_atomic(QDir(training.run_directory).filePath("run.json"),
                                         QJsonDocument(run).toJson());
        } catch (const std::exception& failure) {
            persisted = false;
            training_log(tr("Cannot update run.json: %1").arg(describe_error(failure, ErrorDomain::Studio).log_text()));
        }
    }
    if (!error) {
        const QString completion = result.stopped ? tr("Training stopped") : tr("Training completed");
        log(completion);
        append_training_log(completion);
    }
    else {
        const QString message = tr("Training failed: %1").arg(error->log_text());
        log(message);
        append_training_log(message);
    }
    try {
        if (project_.has_storage()) { project_.save_project(); }
    } catch (const std::exception& catalog_error) {
        persisted = false;
        const QString message =
            tr("ModelList could not be persisted: %1")
                .arg(describe_error(catalog_error, ErrorDomain::Studio).log_text());
        log(message);
        append_training_log(message);
    }
    if (graph().nodes().count(active_->node_id) != 0) {
        workspace_.finish_training(
            active_->node_id, result.stopped, error.has_value());
    }
    workspace_.refresh_models();
    if (error || !persisted) { show_log(); }
    return !error && persisted;
}

void ExecutionModule::inference_progress(
    size_t done, size_t total, const QString& image, double ms_per_image) {
    const int percent = total ? static_cast<int>(done * 100 / total) : 0;
    if (current_.percent != percent) {
        current_.percent = percent;
        publish_queue();
    }
    workspace_.update_inference_progress(
        active_->node_id, done, total, image, ms_per_image);
    QString display_name = tr("Task image");
    if (graph().nodes().count(active_->node_id) != 0) {
        TaskWorkspaceService service(graph(), active_->node_id);
        int sample_index = -1;
        int image_index = -1;
        const auto* sample = task_sample_for_path(
            service.binding(), image, &sample_index, &image_index);
        if (sample) {
            display_name = image_display_name(sample_index, *sample);
            if (sample->image_paths.size() > 1)
                display_name = tr("%1 路 %2/%3")
                    .arg(display_name)
                    .arg(image_index + 1)
                    .arg(sample->image_paths.size());
        }
    }
    message(tr("Inference %1 / %2: %3")
        .arg(done)
        .arg(total)
        .arg(display_name));
}

bool ExecutionModule::inference_completed(InferenceOutcome outcome) {
    const auto& inference = std::get<InferenceExecution>(active_->operation);
    std::optional<ErrorInfo> error = outcome.error;
    if (!error) {
        try {
            project_.commit_inference_result(active_->node_id, active_->model_id,
                inference.weight_id, std::move(outcome.report), inference.staging,
                std::move(outcome.inference_times_ms), outcome.stopped);
        } catch (const std::exception& failure) {
            error = describe_error(failure, ErrorDomain::Studio);
        }
    }
    if (error && graph().nodes().count(active_->node_id)) {
        TaskWorkspaceService(graph(), active_->node_id).task().runtime.inference_status = inference.previous_status;
    }
    try {
        project_.discard_inference_directory(active_->node_id, active_->model_id,
            inference.weight_id, inference.staging);
    } catch (const std::exception& failure) {
        log(describe_error(failure, ErrorDomain::Studio).log_text());
    }
    workspace_.finish_inference(active_->node_id, error.has_value());
    if (!error) {
        log(outcome.summary);
        message(outcome.stopped ? outcome.summary : tr("Inference completed"));
    }
    else {
        log(tr("Inference failed: %1").arg(error->log_text()));
        show_log();
    }
    return !error;
}

void ExecutionModule::start_weight_conversion(
    int node_id, const QString& model_id, const QString& weight_id, jocelin::config::WeightType target)
{
    if (is_running()) {
        return;
    }
    auto* watcher = new QFutureWatcher<ConversionOutcome>(this);
    const quint64 execution_id = begin(node_id, ConversionExecution{watcher});
    BusyProgressDialog* progress = nullptr;
    try {
        if (graph().nodes().count(node_id) == 0 || graph().node(node_id).kind != NodeKind::TaskConfig) {
            throw std::runtime_error("weight conversion requires a Task node");
        }
        if (!project_.has_storage()) {
            throw std::runtime_error("save the project before converting a weight");
        }
        const bool openvino = target == jocelin::config::WeightType::OpenVino;
        const bool tensorrt = target == jocelin::config::WeightType::TensorRt;
        const QString format_name = conversion_format_name(target);
        const QString description = tr("Converting weight to %1…").arg(format_name);
        const QString source_id = weight_id;
        active_->model_id = model_id;
        progress = new BusyProgressDialog(description, dialog_parent_);
        connect(watcher, &QObject::destroyed, progress, &QObject::deleteLater);
        connect(watcher, &QFutureWatcher<ConversionOutcome>::finished, this, [this, watcher, execution_id] {
            finalize(execution_id, [this, watcher] { return weight_conversion_completed(watcher->result()); });
        });
        // Close only after finalize has registered the weight, saved and refreshed the list.
        connect(watcher, &QFutureWatcher<ConversionOutcome>::finished, progress, &QDialog::accept);
        progress->show();
        activate();
        message(description);
        run_project_operation(project_, [](ProjectManager& candidate) { candidate.save_project(); });
        TaskWorkspaceService service(graph(), node_id);
        const ProjectModel* model = service.find_model(active_->model_id);
        const jocelin::model::ModelWeight* source = model
            ? jocelin::model::find_weight(*model, source_id.toStdString()) : nullptr;
        if (!model || !source || !can_convert_weight(*model, *source, target)) {
            throw std::runtime_error("conversion is not available for the selected source and target format");
        }

        jocelin::config::AiConfig config;
        config.tool_type = model->task;
        config.model_index = model->model_index;
        config.model_scale = model->model_scale;
        config.require_checkpoint_match = true;

        const QString directory = QFileInfo(QString::fromStdString(model->asset_directory)).absoluteFilePath();
        const QString relative = QDir(project_.node_models_directory(node_id)).relativeFilePath(directory);
        if (!QDir(directory).exists() || relative == "." || relative == ".." ||
            relative.startsWith("../") || QFileInfo(relative).isAbsolute()) {
            throw std::runtime_error("model assets must belong to the current Task node");
        }
        if (tensorrt) {
            const auto& preferred = service.task().device;
            const auto devices = jocelin::runtime::available_compute_devices();
            const auto gpu = std::find_if(devices.begin(), devices.end(), [&](const auto& item) {
                return jocelin::config::is_gpu(item.device) &&
                    (!jocelin::config::is_gpu(preferred) || item.device.index == preferred.index);
            });
            if (gpu == devices.end()) {
                throw std::runtime_error("TensorRT conversion requires an available CUDA GPU");
            }
            config.device = gpu->device;
            log(tr("TensorRT GPU: %1").arg(QString::fromStdString(gpu->display_name)));
        }
        const QString extension = tensorrt ? QStringLiteral(".engine") :
            openvino ? QStringLiteral(".xml") : QStringLiteral(".onnx");
        const QString base_id = QString::fromStdString(jocelin::config::to_string(target)) + QStringLiteral("_fp32");
        QString target_id = base_id;
        QString output_path = QDir(directory).filePath(target_id + extension);
        const auto assets_exist = [target](const QString& path) {
            const QStringList assets = ModelWeightAssets::files(target, path);
            return std::any_of(assets.begin(), assets.end(), [](const QString& asset) {
                return QFileInfo::exists(asset);
            });
        };
        int suffix = 2;
        while (jocelin::model::find_weight(*model, target_id.toStdString()) || assets_exist(output_path)) {
            target_id = base_id + QStringLiteral("_%1").arg(suffix++);
            output_path = QDir(directory).filePath(target_id + extension);
        }
        log(tr("Converting %1 to %2").arg(QString::fromStdString(model->name), format_name));
        watcher->setFuture(QtConcurrent::run([config, target, checkpoint = source->path,
            parent_id = source->id, id = target_id.toStdString(), path = output_path.toStdString()] {
            ConversionOutcome outcome;
            try {
                if (target == jocelin::config::WeightType::OpenVino) {
                    const jocelin::Ov::NativeExportRequest request{config, checkpoint, path, id, parent_id};
                    switch (config.tool_type) {
                    case jocelin::config::ToolType::Sg:
                        outcome.weight = jocelin::Ov::export_sg_model(request);
                        break;
                    case jocelin::config::ToolType::Cls:
                        outcome.weight = jocelin::Ov::export_cls_model(request);
                        break;
                    case jocelin::config::ToolType::Od:
                        outcome.weight = jocelin::Ov::export_od_model(request);
                        break;
                    default:
                        outcome.error = ErrorInfo{ErrorDomain::Studio, std::nullopt,
                            QStringLiteral("OpenVINO conversion is unavailable for this Task")};
                        break;
                    }
#ifdef STUDIO_HAS_TENSORRT
                } else if (target == jocelin::config::WeightType::TensorRt) {
                    outcome.weight = jocelin::Trt::export_model({config, checkpoint, path, id, parent_id});
#endif
                } else if (target == jocelin::config::WeightType::Onnx) {
                    outcome.weight = jocelin::infer_network::conversion::onnx::export_task_model(
                        {config, checkpoint, path, id, parent_id});
                }
            } catch (...) {
                outcome.error = describe_current_error(ErrorDomain::Core, QStringLiteral("Unknown weight conversion error"));
            }
            return outcome;
        }));
    } catch (const std::exception& error) {
        if (progress) {
            progress->accept();
        }
        finalize(execution_id, [] { return false; });
        const ErrorInfo failure = describe_error(error);
        if (log) {
            log(tr("Cannot convert weight") + ": " + failure.log_text());
        }
        QMessageBox::critical(dialog_parent_, tr("Cannot convert weight"), failure.diagnostic);
    }
}

bool ExecutionModule::weight_conversion_completed(const ConversionOutcome& outcome) {
    std::optional<ErrorInfo> error = outcome.error;
    QString detail = error ? error->diagnostic : QString{};
    bool registered = false;
    if (!error) {
        try {
            const QStringList missing = ModelWeightAssets::missing(outcome.weight);
            if (!missing.isEmpty()) {
                throw std::runtime_error(("converted weight assets are missing: " + missing.join(", ")).toStdString());
            }
            TaskWorkspaceService service(graph(), active_->node_id);
            service.task().model_list.add_weight(active_->model_id.toStdString(), outcome.weight);
            registered = true;
            project_.mark_active_dirty();
            run_project_operation(project_, [](ProjectManager& candidate) { candidate.save_project(); });
        } catch (const std::exception& failure) {
            error = describe_error(failure, ErrorDomain::Studio);
            detail = registered
                ? tr("The weight was converted but the project could not be saved: %1").arg(error->diagnostic)
                : error->diagnostic;
        }
    }
    if (!outcome.error && !registered) {
        for (const QString& asset : ModelWeightAssets::files(outcome.weight)) {
            if (QFileInfo::exists(asset) && !QFile::remove(asset)) {
                const QString cleanup = tr("Could not remove the incomplete asset: %1").arg(asset);
                log(ErrorInfo{ErrorDomain::Studio, std::nullopt, cleanup}.log_text());
                detail += '\n' + cleanup;
            }
        }
    }
    workspace_.refresh_models();
    if (!error) {
        const QString format_name = conversion_format_name(outcome.weight.format);
        const QString success = tr("Weight converted to %1").arg(format_name);
        message(success, 5000);
        log(success);
    } else {
        log(tr("Weight conversion failed: %1").arg(error->log_text()));
        show_log();
        QMessageBox* warning = new QMessageBox(QMessageBox::Warning, tr("Weight conversion"),
                                               detail, QMessageBox::Ok, dialog_parent_);
        warning->setAttribute(Qt::WA_DeleteOnClose);
        warning->open();
    }
    return !error;
}

void ExecutionModule::start_training(
    int node_id, const TrainingLaunchRequest& launch)
{
    if (!is_running()) {
        launch_training(node_id, launch, nullptr);
        return;
    }
    if (!active_ || !accepts(active_->id) || active_->node_id != node_id || !current_.id) { return; }
    if (running_training() && launch.mode == "resume" && launch.model_id == active_->model_id) {
        control(active_->id, QueueAction::Resume);
        return;
    }
    TaskWorkspaceService service(graph(), node_id);
    const auto& task = service.task();
    TrainPlan plan{launch, task.training, task.model_scale, task.model_index, {}, {}};
    const auto* source = service.find_model(launch.model_id);
    if (source && (launch.mode == "inherit" || launch.mode == "transfer")) {
        const auto* weight = jocelin::model::find_training_weight(*source);
        if (weight) { plan.source_weight_id = weight->id; }
    }
    const QString source_name = source ? QString::fromStdString(source->name) : launch.model_id;
    // The device dialog runs a nested event loop. The last job may finish while it is open.
    if (!select_compute_device(dialog_parent_, &plan.device)) { return; }
    if (!is_running()) {
        launch_training(node_id, plan.launch, &plan);
        return;
    }
    if (!active_ || !accepts(active_->id) || active_->node_id != node_id || !current_.id) { return; }
    const quint64 id = ++next_id_;
    const QString name = launch.model_id.isEmpty() ? tr("Training #%1").arg(id) : source_name;
    pending_.push_back({{id, name, true}, std::move(plan)});
    publish_queue();
}

void ExecutionModule::launch_training(int node_id, const TrainingLaunchRequest& launch, TrainPlan* plan) {
    auto* job = new TrainingJob(this);
    const quint64 execution_id = begin(node_id, TrainingExecution{job});
    auto& training = std::get<TrainingExecution>(active_->operation);
    bind_training(*job, execution_id);
    std::string previous_model_id;
    bool save_attempted = false;
    bool created_model_row = false;
    std::optional<jocelin::model::ModelTrainingStatus> previous_training_status;
    ErrorDomain legacy_domain = ErrorDomain::Unknown;
    try {
        if (graph().nodes().count(node_id) == 0 || graph().node(node_id).kind != NodeKind::TaskConfig)
            throw std::runtime_error("training must start from a Task Config node");
        TaskWorkspaceService service(graph(), node_id);
        service.synchronize();
        TaskNodeConfig snapshot;
        if (plan) {
            snapshot.task = service.task().task;
            snapshot.training = std::move(plan->settings);
            snapshot.model_scale = plan->scale;
            snapshot.model_index = plan->index;
        }
        auto& task = plan ? snapshot : service.task();
        const auto tool_type = jocelin::config::tool_type_from_string(task.task);
        const auto model_scale = jocelin::config::model_scale_from_string(task.model_scale);
        if (!supports_model_spec(task.task, task.model_scale, task.model_index)) {
            throw std::runtime_error("model spec is not registered for the selected task");
        }
        if (!launch.mode.isEmpty() && launch.mode != "inherit" &&
            launch.mode != "transfer" && launch.mode != "resume") {
            throw std::runtime_error("unsupported training model source mode");
        }
        const ProjectModel* current_training =
            service.find_model(QString::fromStdString(service.task().runtime.training_model_id));
        if (launch.mode != "resume" && current_training &&
            current_training->training_status == jocelin::model::ModelTrainingStatus::Paused) {
            throw std::runtime_error("training is paused; resume the current run before starting another training");
        }
        const ProjectModel* parent = nullptr;
        const ProjectModel* resume_model = nullptr;
        const jocelin::model::ModelWeight* parent_training_weight = nullptr;
        int inheritance_class_channels = 0;
        jocelin::config::TransferPolicy transfer_policy = jocelin::config::TransferPolicy::LoadCompatible;
        if (launch.mode == "inherit" || launch.mode == "transfer") {
            parent = service.find_model(launch.model_id);
            if (!parent)
                throw std::runtime_error(
                    "selected Task model no longer exists");
            if (parent->training_status != jocelin::model::ModelTrainingStatus::Completed &&
                parent->training_status != jocelin::model::ModelTrainingStatus::Imported &&
                parent->training_status != jocelin::model::ModelTrainingStatus::Stopped) {
                throw std::runtime_error(
                    "selected Task model is not completed, imported or stopped");
            }
            parent_training_weight = jocelin::model::find_training_weight(*parent);
            if (plan && parent_training_weight && plan->source_weight_id != parent_training_weight->id) {
                throw std::runtime_error("queued training source weight has changed");
            }
            if (!parent_training_weight ||
                !QFileInfo::exists(QString::fromStdString(parent_training_weight->path)))
                throw std::runtime_error(
                    "selected Task model has no available LibTorch training weight");
            const bool trained_here = parent->creation_mode != jocelin::model::ModelCreationMode::Import;
            const bool same_class_space = service.training_class_space_matches(*parent);
            if (launch.mode == "inherit") {
                if (!trained_here || !same_class_space || parent->task != tool_type ||
                    parent->model_index != task.model_index ||
                    parent->model_scale != model_scale)
                    throw std::runtime_error(
                        "inheritance requires a model trained in this project with the same specification and class space");
                jocelin::config::AiConfig expected;
                expected.tool_type = tool_type;
                expected.model_index = task.model_index;
                expected.model_scale = model_scale;
                legacy_domain = ErrorDomain::Core;
                const auto metadata = jocelin::checkpoint::inspect_checkpoint(
                    parent_training_weight->path);
                jocelin::checkpoint::require_matching_spec(metadata, expected);
                inheritance_class_channels = metadata.num_classes;
                legacy_domain = ErrorDomain::Unknown;
            } else if (parent->classes.empty()) {
                transfer_policy = jocelin::config::TransferPolicy::ResetClassAndBoxOutputs;
            } else if (!same_class_space) {
                transfer_policy = jocelin::config::TransferPolicy::ResetClassOutput;
            }
        }
        jocelin::checkpoint::CheckpointMetadata resume_metadata;
        std::string resume_path;
        if (launch.mode == "resume") {
            resume_model = service.find_model(launch.model_id);
            if (!resume_model) {
                throw std::runtime_error("selected ModelList row no longer exists");
            }
            resume_path = ModelWeightAssets::training_resume_path(*resume_model).toStdString();
            if (resume_path.empty()) {
                throw std::runtime_error("training resume checkpoint is unavailable");
            }
            legacy_domain = ErrorDomain::Core;
            resume_metadata = jocelin::checkpoint::inspect_checkpoint(resume_path);
            legacy_domain = ErrorDomain::Unknown;
            if (!resume_metadata.resumable()) {
                throw std::runtime_error("training checkpoint is not resumable");
            }
            if (resume_metadata.tool_type != tool_type ||
                resume_metadata.model_index != task.model_index ||
                resume_metadata.model_scale != model_scale) {
                throw std::runtime_error("resume checkpoint task or architecture does not match the current task");
            }
            if (resume_metadata.completed_epochs >= resume_metadata.num_epochs) {
                throw std::runtime_error("resume checkpoint has already reached its saved total epoch count");
            }
        }
        jocelin::runtime::ComputeDevice device;
        if (plan) {
            device = plan->device;
            if (!jocelin::runtime::device_is_available(device.device)) {
                throw std::runtime_error("queued training device is unavailable");
            }
        } else if (!select_compute_device(dialog_parent_, &device)) {
            finalize(execution_id, [] { return true; });
            return;
        }
        task.device = device.device;
        if (task.training.output_directory.empty()) {
            if (!project_.has_storage())
                throw std::runtime_error(
                    "save the project or configure a model output directory before training");
            task.training.output_directory =
                project_.node_models_directory(node_id).toStdString();
        }
        if (!QDir().mkpath(QString::fromStdString(task.training.output_directory)))
            throw std::runtime_error("cannot create the training output directory");

        const int run_number = project_.training_runs().allocate();
        const QString run_id =
            QString("train-%1").arg(run_number, 4, 10, QChar('0'));
        const QString run_directory_name =
            QString("%1-%2-m%3-%4")
                .arg(QString::fromStdString(task.task))
                .arg(QString::fromStdString(task.model_scale))
                .arg(task.model_index)
                .arg(run_id);
        const QString run_parent = QString::fromStdString(resume_model
            ? resume_model->asset_directory : task.training.output_directory);
        const QString run_directory = QDir(run_parent).filePath(run_directory_name);
        if (!QDir(run_parent).mkdir(run_directory_name)) {
            throw std::runtime_error("cannot create the training run directory");
        }

        training.run_directory = run_directory;
        previous_model_id = service.task().runtime.training_model_id;
        jocelin::config::WeightSource weight_source;
        if (launch.mode == "inherit") {
            weight_source.mode = jocelin::config::WeightMode::Inheritance;
        } else if (launch.mode == "transfer") {
            weight_source.mode = jocelin::config::WeightMode::Transfer;
            weight_source.transfer_policy = transfer_policy;
        } else if (launch.mode == "resume") {
            weight_source.mode = jocelin::config::WeightMode::Resume;
        } else {
            weight_source.mode = jocelin::config::WeightMode::DefaultPretrained;
        }
        if (launch.mode == "resume") {
            weight_source.path = resume_path;
        } else if (parent_training_weight) {
            weight_source.path = parent_training_weight->path;
        }
        const auto job_classes = service.training_classes();
        auto request = service.build_training_request(
            device.device, std::move(weight_source), resume_model, &job_classes, &task);
        // Snapshot before save_project replaces the graph backing service.
        TrainingRings rings = training_rings(service.task());
        if (launch.mode == "inherit" && inheritance_class_channels != request.config.num_classes) {
            throw std::runtime_error("inheritance weight output channels do not match the current class space");
        }
        if (launch.mode == "resume" &&
            resume_metadata.num_classes != request.config.num_classes) {
            throw std::runtime_error(
                "resume checkpoint class schema does not match the current task");
        }
        if (resume_model) {
            request.config.model_save_dir = QFileInfo(QString::fromStdString(resume_path)).absolutePath().toStdString();
            request.history_path = QDir(run_parent)
                .filePath(QString::fromLatin1(jocelin::training::training_history_filename)).toStdString();
        } else {
            request.config.model_save_dir = run_directory.toStdString();
        }
        const QString parent_model_id = parent
            ? QString::fromStdString(parent->id)
            : QString{};
        const QString parent_weight_id = parent_training_weight
            ? QString::fromStdString(parent_training_weight->id)
            : QString{};

        if (launch.mode == "resume") {
            auto* row = service.find_model(launch.model_id);
            previous_training_status = row->training_status;
            row->training_status = jocelin::model::ModelTrainingStatus::Running;
            project_.mark_active_dirty();
            active_->model_id = launch.model_id;
        } else {
            ProjectModel model;
            model.training_run_id = run_id.toStdString();
            model.created_at =
                QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
            model.task = tool_type;
            model.model_index = task.model_index;
            model.model_scale = model_scale;
            model.classes = job_classes;
            model.image_width = task.training.image_width;
            model.image_height = task.training.image_height;
            if (request.config.by_patch) {
                // Patch runs execute at patch_size (height, width), not at the
                // whole-image size the Task still keeps for whole-image mode.
                model.image_height = request.config.patch_size[0];
                model.image_width = request.config.patch_size[1];
            }
            model.asset_directory = run_directory.toStdString();
            model.creation_mode = launch.mode == "inherit"
                ? jocelin::model::ModelCreationMode::InheritTraining
                : launch.mode == "transfer"
                    ? jocelin::model::ModelCreationMode::TransferTraining
                    : jocelin::model::ModelCreationMode::NewTraining;
            model.training_status = jocelin::model::ModelTrainingStatus::Running;
            model.parent_model_id = parent ? parent->id : std::string{};
            const auto added = service.add_model(std::move(model));
            active_->model_id = QString::fromStdString(added.id);
            created_model_row = true;
        }
        service.record_training_started(active_->model_id.toStdString());
        training.capacity = QString::fromStdString(task.model_scale);
        training.model_index = task.model_index;
        training.epochs = launch.mode == "resume" ? resume_metadata.num_epochs : request.config.num_epochs;
        // Preserve the existing run.json vocabulary for historical readers.
        training.source_mode = launch.mode.isEmpty() ? QStringLiteral("new") : launch.mode;
        training.parent_model_id = parent_model_id;
        training.source_weight_id = parent_weight_id;
        training.run_id = run_id;
        training.run_number = run_number;
        training.started_at =
            QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        training.log_path =
            QDir(run_directory).filePath("training.log");
        project_.mark_active_dirty();
        if (project_.has_storage()) {
            save_attempted = true;
            project_.save_project();
        }
        QString start_message = tr("Training %1 started on %2")
            .arg(run_id, QString::fromStdString(device.display_name));
        if (!launch.mode.isEmpty()) {
            start_message += tr(" · source %1").arg(launch.mode);
        }
        log(start_message);
        append_training_log(start_message);
        const int total_epochs = training.epochs;
        // Record what Core receives before the first epoch, so a run that is
        // paused and later resumed from disk keeps its patch geometry.
        training.by_patch = request.config.by_patch;
        training.patch_size = request.config.patch_size;
        training.step_size = request.config.step_size;
        ProjectStorage::write_atomic(QDir(run_directory).filePath("run.json"), QJsonDocument(QJsonObject{
            {"format", "deep_learning_training_run"},
            {"run_id", run_id},
            {"run_number", run_number},
            {"model_id", active_->model_id},
            {"source_mode", training.source_mode},
            // Saving the project replaced the graph. The request still owns the submitted model spec.
            {"task", QString::fromStdString(jocelin::config::to_string(request.config.tool_type))},
            {"capacity", QString::fromStdString(jocelin::config::to_string(request.config.model_scale))},
            {"model_index", request.config.model_index},
            {"status", "running"},
            {"started_at", training.started_at},
            {"by_patch", training.by_patch},
            {"patch_size", QJsonArray{training.patch_size[0], training.patch_size[1]}},
            {"step_size", QJsonArray{training.step_size[0], training.step_size[1]}}}).toJson());
        activate();
        job->start(std::move(request), total_epochs, std::move(rings));
    } catch (const std::exception& error) {
        const bool started_ui = active_->phase == ExecutionPhase::Running;
        finalize(execution_id, [&] {
            if (created_model_row || previous_training_status) {
                // Reacquire after save_project replaced the graph contents.
                TaskWorkspaceService rollback(graph(), node_id);
                if (created_model_row) {
                    rollback.remove_model(active_->model_id);
                } else if (auto* row = rollback.find_model(active_->model_id)) {
                    row->training_status = *previous_training_status;
                }
                rollback.task().runtime.training_model_id = previous_model_id;
                project_.mark_active_dirty();
            }
            if (started_ui) {
                workspace_.finish_training(node_id, false, true);
            }
            if (save_attempted) {
                project_.save_project();
            }
            if (!training.run_directory.isEmpty()) {
                // Only the newly created run is ours, never its parent (especially on resume).
                QDir directory(training.run_directory);
                for (const QString& name : {QStringLiteral("training.log"), QStringLiteral("run.json")}) {
                    if (directory.exists(name) && !directory.remove(name)) {
                        log(tr("Cannot remove incomplete run file: %1").arg(directory.filePath(name)));
                    }
                }
                if (!QDir().rmdir(directory.absolutePath())) {
                    log(tr("Incomplete run directory retained: %1").arg(directory.absolutePath()));
                }
            }
            return false;
        });
        const ErrorInfo failure = describe_error(error, legacy_domain);
        if (log) {
            log(tr("Cannot start training") + ": " + failure.log_text());
        }
        if (!dispatching_) { QMessageBox::critical(dialog_parent_, tr("Cannot start training"), failure.diagnostic); }
    }
}

void ExecutionModule::start_inference(
    int node_id,
    const InferenceLaunchRequest& launch)
{
    if (is_running()) {
        if (!active_ || !accepts(active_->id) || active_->node_id != node_id || !current_.id) { return; }
        TaskWorkspaceService service(graph(), node_id);
        const auto& task = service.task();
        const auto* model = service.find_model(launch.model_id);
        const QString name = model ? QString::fromStdString(model->name) : launch.model_id;
        pending_.push_back({{++next_id_, name, false},
            InferPlan{launch, task.inference_config, task.inference_batch_size, task.patch_repair,
                      task.inference_use_all_images,
                      launch.image_paths.isEmpty() ? task.inference_images : std::vector<std::string>{}}});
        publish_queue();
        return;
    }
    launch_inference(node_id, launch, nullptr);
}

void ExecutionModule::launch_inference(int node_id, const InferenceLaunchRequest& launch, InferPlan* plan) {
    auto* job = new InferenceJob(this);
    const quint64 execution_id = begin(node_id, InferenceExecution{job});
    auto& inference = std::get<InferenceExecution>(active_->operation);
    bind_inference(*job, execution_id);
    try {
        if (graph().nodes().count(node_id) == 0 || graph().node(node_id).kind != NodeKind::TaskConfig)
            throw std::runtime_error("inference must start from a Task Config node");
        if (launch.model_id.isEmpty())
            throw std::runtime_error("select a Task model before starting inference");
        if (launch.weight_id.isEmpty())
            throw std::runtime_error("select an inference weight before starting inference");

        TaskWorkspaceService service(graph(), node_id);
        service.synchronize();
        if (!project_.has_storage()) throw std::runtime_error("save the project before inference");
        project_.save_project();
        auto& task = service.task();
        const auto tool_type = jocelin::config::tool_type_from_string(task.task);
        const QString model_id = launch.model_id;
        const auto* model = service.find_model(model_id);
        if (!model)
            throw std::runtime_error("selected Task model no longer exists");
        if (model->task != tool_type)
            throw std::runtime_error("selected Task model belongs to a different task repository");

        const auto* inference_weight = jocelin::model::find_weight(
            *model, launch.weight_id.toStdString());
        if (!inference_weight)
            throw std::runtime_error("selected inference weight no longer exists");
        if (plan && (!jocelin::runtime::device_is_available(launch.device) ||
                     !ModelWeightAssets::inference_weight_available(*inference_weight, launch.device))) {
            throw std::runtime_error("queued inference weight or device is unavailable");
        }
        inference.previous_status = task.runtime.inference_status;
        active_->model_id = model_id;
        inference.weight_id = launch.weight_id;
        inference.staging = project_.prepare_inference_directory(node_id, model_id, launch.weight_id);
        // Separate batches even when Core reuses a result filename for a new subset.
        const QString batch = QDir(inference.staging).filePath(
            QFileInfo(inference.staging).fileName().right(36));
        if (!QDir().mkpath(batch)) {
            throw std::runtime_error("cannot create inference batch directory");
        }
        TaskNodeConfig snapshot;
        if (plan) {
            snapshot.task = task.task;
            snapshot.inference_config = std::move(plan->config);
            snapshot.inference_batch_size = plan->batch;
            snapshot.patch_repair = plan->repair;
            snapshot.inference_use_all_images = plan->all_images;
            snapshot.inference_images = std::move(plan->images);
        }
        auto request = service.build_inference_request(
            launch.device, *model, *inference_weight, batch.toStdString(), launch.image_paths,
            plan ? &snapshot : nullptr);
        const QString model_name = QString::fromStdString(model->name);
        service.record_inference_started();
        activate();
        current_.controllable = request.samples.image_paths.size() > 1;
        publish_queue();
        log(
            tr("Inference started with %1 on %2")
                .arg(model_name, QString::fromStdString(launch.device.id)));
        job->start(std::move(request.request), std::move(request.samples));
    } catch (const std::exception& error) {
        const bool started_ui = active_->phase == ExecutionPhase::Running;
        finalize(execution_id, [&] {
            if (!inference.staging.isEmpty()) {
                TaskWorkspaceService(graph(), node_id).task().runtime.inference_status = inference.previous_status;
                if (started_ui) {
                    workspace_.finish_inference(node_id, true);
                }
                project_.discard_inference_directory(node_id, active_->model_id, inference.weight_id, inference.staging);
            }
            return false;
        });
        const ErrorInfo failure = describe_error(error);
        if (log) {
            log(tr("Cannot start inference") + ": " + failure.log_text());
        }
        if (!dispatching_) { QMessageBox::critical(dialog_parent_, tr("Cannot start inference"), failure.diagnostic); }
    }
}

} // namespace studio
