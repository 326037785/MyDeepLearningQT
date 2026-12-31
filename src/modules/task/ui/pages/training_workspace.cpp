#include "modules/task/ui/pages/training_workspace.h"
#include "common/ui/ui_metrics.h"
#include "modules/task/application/training/training_fields.h"
#include "modules/task/application/training/training_source.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/integration/storage/model_weight_assets.h"
#include "modules/task/ui/models/project_model_browser.h"
#include "modules/task/ui/monitoring/resource_monitor.h"
#include "modules/task/ui/pages/task_page_ui.h"
#include "modules/task/ui/training/training_monitor.h"
#include "modules/task/ui/training/training_settings_panel.h"

#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>

namespace studio {

using task_page::helper_label;

TrainingWorkspace::TrainingWorkspace(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(ThemeTokens::Space2, ThemeTokens::Space1,
                             ThemeTokens::Space2, ThemeTokens::Space2);
    root->setSpacing(ThemeTokens::Space1);
    auto* split = new CollapsibleSplitter(Qt::Horizontal, this);
    split->setObjectName("trainingWorkspaceSplitter");
    settings_ = new TrainingSettingsPanel(split);
    settings_->changed = [this] {
        update_model_compatibility();
        if (changed) {
            changed();
        }
    };
    monitor_ = new TrainingMonitor(split);
    auto* models_panel = new QFrame(split);
    models_panel->setObjectName("trainingModelsPanel");
    models_panel->setProperty("sectionPanel", true);
    models_panel->setMinimumWidth(260);
    auto* sidebar = new QVBoxLayout(models_panel);
    sidebar->setContentsMargins(8, 8, 8, 8);
    sidebar->setSpacing(8);
    auto* card = new QFrame(models_panel);
    card->setObjectName("executionModelCard");
    auto* models_layout = new QVBoxLayout(card);
    models_layout->setContentsMargins(8, 6, 8, 6);
    models_layout->setSpacing(ThemeTokens::Space1);
    sidebar->addWidget(card, 1);
    model_browser_ = new ProjectModelBrowser(models_panel);
    model_browser_->setObjectName("trainingProjectModelBrowser");
    model_browser_->set_management_multi_selection(true);
    model_browser_->set_training_mode();
    model_browser_->convert_weight_requested = [this](const QString& model_id, const QString& weight_id,
                                                       jocelin::config::WeightType target) {
        if (service_ && convert_weight_requested) {
            convert_weight_requested(model_id, weight_id, target);
        }
    };
    model_browser_->import_requested = [this] {
        if (import_model_requested) { import_model_requested(); }
    };
    model_browser_->export_requested = [this](const ModelWeightSelection& weights) {
        if (export_model_requested) {
            export_model_requested(weights);
        }
    };
    model_browser_->rename_requested = [this](const QString& id) {
        if (rename_model_requested) { rename_model_requested(id); }
    };
    model_browser_->delete_models_requested = [this](const QStringList& ids) {
        if (delete_models_requested) { delete_models_requested(ids); }
    };
    model_browser_->delete_model_weights_requested = [this](const ModelWeightSelection& weights) {
        if (delete_model_weights_requested) {
            delete_model_weights_requested(weights);
        }
    };
    model_browser_->delete_model_weight_requested = [this](const QString& model_id, const QString& weight_id) {
        if (delete_model_weight_requested) {
            delete_model_weight_requested(model_id, weight_id);
        }
    };
    model_browser_->clear_models_requested = [this] {
        if (clear_models_requested) { clear_models_requested(); }
    };
    model_browser_->selection_changed = [this](const QString& id) {
        if (!rebuilding_ && service_) {
            service_->select_inference_model(id);
            const jocelin::model::ModelEntry* active = controlled_model();
            if (!active || active->training_status != jocelin::model::ModelTrainingStatus::Running) {
                monitor_->reset(model_browser_->current_model());
            }
        }
    };
    model_browser_->selection_updated = [this] { update_model_compatibility(); };
    models_layout->addWidget(model_browser_, 3);
    source_status_ = helper_label({}, models_panel);
    source_status_->setObjectName("trainingModelCompatibility");
    models_layout->addWidget(source_status_);
    ResourceMonitorWidget* resources = new ResourceMonitorWidget(models_panel);
    resources->setObjectName("trainingResourceMonitor");
    sidebar->addWidget(resources);

    split->addWidget(settings_);
    split->addWidget(monitor_);
    split->addWidget(models_panel);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setStretchFactor(2, 0);
    split->setCollapsible(0, true);
    split->setCollapsible(2, true);
    split->setHandleWidth(11);
    split->setSizes({290, 900, 380});
    split->handle(1)->setObjectName("trainingConfigurationHandle");
    split->handle(1)->setProperty("collapsePanelIndex", 0);
    split->handle(1)->setProperty("restoreWidth", 290);
    split->handle(1)->setToolTip(tr("Drag to resize configuration; click to collapse or expand."));
    split->handle(2)->setObjectName("trainingModelsHandle");
    split->handle(2)->setProperty("collapsePanelIndex", 2);
    split->handle(2)->setProperty("restoreWidth", 380);
    split->handle(2)->setToolTip(tr("Drag to resize Project Models; click to collapse or expand."));
    root->addWidget(split, 1);

    connect(settings_->start(), &QPushButton::clicked, this, [this] { request_start(); });
    connect(monitor_->stop, &QPushButton::clicked, this, [this] {
        if (stop_requested) {
            stop_requested();
        }
    });
    connect(monitor_->pause, &QPushButton::clicked, this, [this] {
        if (pause_requested) {
            pause_requested();
        }
    });
    connect(monitor_->resume, &QPushButton::clicked, this, [this] {
        if (!service_ || !start_requested || !monitor_->resume->isEnabled()) {
            return;
        }
        const auto* model = controlled_model();
        if (!model || (!training_busy_ && ModelWeightAssets::training_resume_path(*model).isEmpty())) {
            return;
        }
        TrainingLaunchRequest request;
        request.mode = "resume";
        request.model_id = QString::fromStdString(model->id);
        start_requested(request);
    });
    connect(monitor_->run_details, &QPushButton::clicked, this, [this] {
        QString run_id;
        QString assets;
        const QString model_id = model_browser_ ? model_browser_->current_model_id() : QString{};
        if (!model_id.isEmpty()) {
            const auto found = std::find_if(
                models_.begin(), models_.end(),
                [&model_id](const jocelin::model::ModelEntry& value) {
                    return QString::fromStdString(value.id) == model_id;
                });
            if (found != models_.end()) {
                run_id = QString::fromStdString(found->training_run_id);
                assets = QString::fromStdString(found->asset_directory);
            }
        }
        if (run_details_requested) { run_details_requested(run_id, assets); }
    });
    UiMetrics::apply_semantic_metrics(this);
}

void TrainingWorkspace::set_service(TaskWorkspaceService* service) {
    service_ = service;
    model_browser_->set_detail_service(service);
    if (service_) {
        refresh();
    } else {
        settings_->refresh(nullptr);
        monitor_->reset();
    }
}

void TrainingWorkspace::set_models(
    const std::vector<jocelin::model::ModelEntry>& models)
{
    models_ = models;
    populate_models();
    if (!training_busy_) {
        set_busy(false);
    }
}

void TrainingWorkspace::populate_models() {
    if (!model_browser_) { return; }
    std::vector<jocelin::model::ModelEntry> task_models;
    if (service_) {
        const auto& task = service_->task();
        const auto task_type = jocelin::config::tool_type_from_string(task.task);
        for (const auto& model : models_)
            if (model.task == task_type) {
                task_models.push_back(model);
            }
    }
    model_browser_->set_models(task_models);
    const jocelin::model::ModelEntry* active = controlled_model();
    if (!active || active->training_status != jocelin::model::ModelTrainingStatus::Running) {
        monitor_->reset(model_browser_->current_model());
    }
}

const jocelin::model::ModelEntry* TrainingWorkspace::controlled_model() const {
    return service_ ? service_->find_model(QString::fromStdString(service_->task().runtime.training_model_id)) : nullptr;
}

void TrainingWorkspace::update_model_compatibility() {
    if (!model_browser_ || !source_status_) {
        return;
    }
    const jocelin::model::ModelEntry* active = controlled_model();
    const bool paused = !training_busy_ && active && active->training_status == jocelin::model::ModelTrainingStatus::Paused;
    const bool can_start = !paused;

    const auto* selected = model_browser_->current_model();
    const ModelWeightSelection weights = model_browser_->selected_weights();
    if (!paused && selected && service_) {
        const auto* source = service_->training_source_weight(*selected);
        if (weights.empty() || !source || QString::fromStdString(source->id) != weights.front().second) {
            const QString hint = weights.empty() ? tr("当前模型无 LibTorch 权重")
                : tr("训练仅支持可用的 LibTorch 权重");
            source_status_->setText(hint);
            source_status_->setToolTip(hint);
            source_status_->show();
            source_status_->setProperty("inlineWarning", true);
            model_compatibility_severity_ = "incompatible";
            settings_->start()->setEnabled(can_start);
            return;
        }
    }

    if (model_browser_->multiple_selected()) {
        source_status_->show();
        model_compatibility_severity_.clear();
        const QString hint = tr("请选择想要继承/迁移的权重");
        source_status_->setText(hint);
        source_status_->setToolTip(hint);
        source_status_->setProperty("inlineWarning", true);
        settings_->start()->setEnabled(can_start);
        return;
    }
    const jocelin::model::ModelEntry* source = model_browser_->current_model();
    if (paused || !source) {
        model_compatibility_severity_.clear();
        source_status_->setText(paused ? tr("Training paused · Resume to continue") : QString{});
        source_status_->setToolTip(paused ? tr("Resume the current training run.") : QString{});
        source_status_->setVisible(paused);
        source_status_->setProperty("inlineWarning", false);
        settings_->start()->setEnabled(can_start);
        return;
    }
    if (!service_) {
        return;
    }
    const auto& model = *source;
    const QString mode = service_->training_launch_request(&model).mode;
    const QStringList incompatible = training_source_issues(*service_, model, mode);
    QString severity = "compatible";
    QString message;
    QString detail;
    if (!incompatible.isEmpty()) {
        severity = "incompatible";
        message = tr("Source unavailable · %1").arg(incompatible.front());
        detail = tr("Cannot use %1: %2")
                     .arg(QString::fromStdString(model.name), incompatible.join("; "));
    } else if (mode == "inherit") {
        message = tr("Source: %1 · Inherit")
                      .arg(QString::fromStdString(model.name));
        detail = tr("The class schema matches; training will initialize from compatible weights in this model.");
    } else {
        message = tr("Source: %1 · Transfer")
                      .arg(QString::fromStdString(model.name));
        detail = tr("Training will load only parameters with compatible names and shapes from this model.");
    }
    model_compatibility_severity_ = severity;
    source_status_->setText(message);
    source_status_->show();
    source_status_->setToolTip(detail);
    source_status_->setProperty("inlineWarning", severity != "compatible");
    source_status_->style()->unpolish(source_status_);
    source_status_->style()->polish(source_status_);
    settings_->start()->setEnabled(can_start && severity != "incompatible");
}

void TrainingWorkspace::refresh() {
    if (!service_) {
        return;
    }
    rebuilding_ = true;
    service_->refresh_quality();
    settings_->refresh(service_);
    populate_models();
    if (!training_busy_) {
        const auto* model = controlled_model();
        const bool fit = model ? training_uses_fit(model->task, model->model_scale, model->model_index)
                               : training_uses_fit(service_->task());
        const int epochs = fit ? 1 : service_->task().training.epochs;
        monitor_->restore(model, model_browser_->current_model(), epochs);
        set_busy(false);
    }
    rebuilding_ = false;
}

void TrainingWorkspace::request_start() {
    if (!service_ || !start_requested || !settings_->start()->isEnabled()) {
        return;
    }
    if (model_browser_->multiple_selected()) {
        QMessageBox::warning(this, tr("Start training"), tr("请选择想要继承/迁移的权重"));
        return;
    }
    const auto& task = service_->task();
    const bool patch = training_fields(task).count(TrainingField::PatchSize) && task.training.by_patch;
    const int target_width = patch ? task.training.patch_size[1] : task.training.image_width;
    const int target_height = patch ? task.training.patch_size[0] : task.training.image_height;
    if (target_width < 32 || target_height < 32) {
        QMessageBox::warning(this, tr("Target size"), tr("请输入足够大的目标尺寸"));
        return;
    }
    const jocelin::model::ModelEntry* source = model_browser_->current_model();
    if (source && model_compatibility_severity_ == "incompatible") {
        QMessageBox::warning(this, tr("Model is incompatible"), source_status_->text());
        return;
    }
    const TrainingLaunchRequest request = service_->training_launch_request(source);
    start_requested(request);
}

void TrainingWorkspace::set_queue_enabled(bool enabled) {
    model_browser_->set_management_actions_enabled(!enabled);
    settings_->start()->setText(enabled ? tr("Queue training") : tr("Start training"));
}

void TrainingWorkspace::set_busy(bool busy) {
    training_busy_ = busy;
    const jocelin::model::ModelEntry* model = controlled_model();
    const bool paused = model && model->training_status == jocelin::model::ModelTrainingStatus::Paused;
    // The active job owns its configuration. Editors now prepare the next request.
    const bool settings_locked = !busy && paused;
    monitor_->stop->setVisible(busy);
    const QString status = monitor_->state();
    monitor_->stop->setEnabled(busy && status != "stopping");
    const bool fit = model && training_uses_fit(model->task, model->model_scale, model->model_index);
    const bool can_pause = !fit && busy && status == "running";
    const bool can_resume = !fit && (busy ? status == "paused" : model && !ModelWeightAssets::training_resume_path(*model).isEmpty());
    monitor_->pause->setEnabled(can_pause);
    monitor_->pause->setVisible(!fit && busy && status != "paused");
    monitor_->resume->setVisible(can_resume);
    monitor_->resume->setEnabled(can_resume);
    settings_->set_locked(settings_locked);
    update_model_compatibility();
}

void TrainingWorkspace::begin(int epochs) {
    const jocelin::model::ModelEntry* model = controlled_model();
    if (model) {
        set_models(service_->models());
        model_browser_->clear_selection();
        update_model_compatibility();
    }
    monitor_->begin(model, epochs);
}

void TrainingWorkspace::update_progress(const TrainingProgress& value) {
    monitor_->update_progress(value);
    model_browser_->refresh_training_metric();
}

void TrainingWorkspace::show_execution_state(const QString& state) {
    if (!training_busy_ || monitor_->state() == state) { return; }
    monitor_->set_state(state);
    set_busy(true);
}

void TrainingWorkspace::finish(bool stopped, bool failed) {
    monitor_->set_state(failed ? QStringLiteral("error") :
        stopped ? QStringLiteral("stopped") : QStringLiteral("completed"));
    refresh();
}

} // namespace studio
