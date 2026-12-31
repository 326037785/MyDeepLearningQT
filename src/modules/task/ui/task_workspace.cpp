#include "modules/task/ui/samples/thumbnail_loader.h"
#include "modules/task/ui/annotation/annotation_host.h"
#include "modules/task/ui/task_workspace.h"
#include "modules/task/ui/job_queue_panel.h"

#include "common/ui/icon_provider.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/ui/pages/dataset_selection_view.h"
#include "modules/task/ui/pages/dataset_split_view.h"
#include "modules/task/ui/pages/training_workspace.h"
#include "modules/task/ui/pages/runtime_review.h"
#include "modules/task/ui/pages/inference_workspace.h"
#include "modules/task/ui/pages/results_workspace.h"
#include "modules/task/ui/samples/sample_browser.h"
#include "modules/task/application/catalog/task_module_catalog.h"
#include "common/ui/ui_metrics.h"

#include <QFrame>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <stdexcept>

namespace studio {

TaskWorkspace::TaskWorkspace(QWidget* parent) : QWidget(parent) {
    setObjectName("taskWorkspace");
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* header = new QFrame(this);
    header->setObjectName("taskWorkspaceHeader");
    auto* header_layout = new QVBoxLayout(header);
    header_layout->setContentsMargins(ThemeTokens::Space2, 2,
                                      ThemeTokens::Space2, 0);
    header_layout->setSpacing(0);

    auto* identity_row = new QHBoxLayout;
    identity_row->setSpacing(ThemeTokens::Space1);
    back_ = new QToolButton(header);
    back_->setObjectName("taskWorkspaceBackButton");
    IconProvider::configure(back_, "previous", tr("Back to Workflow"), 16);
    identity_ = new QLabel(tr("Task"), header);
    identity_->setObjectName("taskWorkspaceIdentity");
    identity_->setProperty("workspaceTitle", true);
    context_ = new QLabel(header);
    context_->setObjectName("taskWorkspaceContext");
    context_->setProperty("workspacePath", true);
    identity_row->addWidget(back_);
    identity_row->addWidget(identity_);
    identity_row->addWidget(context_, 1);
    header_layout->addLayout(identity_row);

    auto* navigation = new QHBoxLayout;
    navigation->setContentsMargins(ThemeTokens::Space2, 0, ThemeTokens::Space2, 0);
    navigation->setSpacing(0);
    const QStringList names = {
        tr("1  Data"), tr("2  Annotation"), tr("3  Split"),
        tr("4  Training"), tr("5  Inference"), tr("6  Results")};
    for (int index = 0; index < names.size(); ++index) {
        auto* button = new QPushButton(names[index], header);
        button->setObjectName(QString("workspaceStep%1Button").arg(index + 1));
        button->setProperty("stepNav", true);
        button->setProperty("compact", true);
        navigation->addWidget(button, 1);
        step_buttons_[static_cast<size_t>(index)] = button;
        connect(button, &QPushButton::clicked, this, [this, index] {
            activate_step(static_cast<Step>(index));
        });
    }
    header_layout->addLayout(navigation);
    root->addWidget(header);

    pages_ = new QStackedWidget(this);
    pages_->setObjectName("taskStepPages");
    data_ = new DatasetSelectionView(pages_);
    pages_->addWidget(data_);
    annotation_ = new AnnotationHost(pages_);
    annotation_->changed = [this] { domain_changed(); };
    annotation_->reload = [this] { refresh_annotation(); };
    annotation_->status = [this](const QString& text) {
        if (status) {
            status(text);
        }
    };
    annotation_->prediction_changed = [this] {
        refresh_inference_result();
        inference_->synchronize_result_selection();
    };
    pages_->addWidget(annotation_);
    split_ = new DatasetSplitView(pages_);
    pages_->addWidget(split_);
    training_ = new TrainingWorkspace(pages_);
    pages_->addWidget(training_);
    inference_ = new InferenceWorkspace(pages_);
    pages_->addWidget(inference_);
    results_ = new ResultsWorkspace(pages_);
    pages_->addWidget(results_);
    inference_->set_active(false);
    results_->set_active(false);
    split_->filter_state = &filters.split;
    inference_->filter_state = &filters.inference;
    results_->filter_state = &filters.results;
    root->addWidget(pages_, 1);
    queue_ = new JobQueuePanel(this);
    queue_->action = [this](quint64 id, QueueAction action) {
        if (queue_action) { queue_action(id, action); }
    };
    root->addWidget(queue_);
    queue_->hide();
    connect(pages_, &QStackedWidget::currentChanged, this, [this](int index) {
        queue_->setVisible(index == static_cast<int>(Step::Training) || index == static_cast<int>(Step::Inference));
    });

    connect(back_, &QToolButton::clicked, this, [this] {
        if (back_requested && confirm_annotation_transition()) {
            back_requested();
        }
    });
    data_->changed = [this] {
        split_dirty_ = true;
        inference_dirty_ = true;
        annotation_binding_dirty_ = true;
        domain_changed();
    };
    data_->open_dataset_requested = [this](int node_id) {
        if (dataset_requested) dataset_requested(node_id);
    };
    data_->dataset_replace_requested = [this](int source, DatasetConfig dataset, int owner, const TaskDatasetBinding* imported) {
        if (!dataset_replace_requested) {
            throw std::runtime_error("Dataset replacement handler unavailable");
        }
        const bool replaced = dataset_replace_requested(source, std::move(dataset), owner, imported);
        if (replaced) {
            reset_thumbnails(this);
            inference_->invalidate_source_images();
            inference_dirty_ = true;
        }
        if (replaced && imported) {
            // The accepted import has replaced the Task labels and targets.
            annotation_->clear_draft();
        }
        return replaced;
    };
    split_->selection_changed = [this] {
        annotation_binding_dirty_ = true;
        data_->refresh();
    };
    split_->changed = [this] {
        inference_dirty_ = true;
        domain_changed();
    };
    split_->status = [this](const QString& text) { if (status) status(text); };
    training_->changed = [this] { domain_changed(); };
    training_->start_requested = [this](const TrainingLaunchRequest& request) {
        if (train_requested) train_requested(node_id_, request);
    };
    training_->stop_requested = [this] {
        if (stop_training_requested) stop_training_requested();
    };
    training_->pause_requested = [this] {
        if (pause_training_requested) pause_training_requested();
    };
    training_->run_details_requested = [this](const QString& run_id, const QString& assets) {
        if (run_details_requested) { run_details_requested(run_id, assets); }
    };
    training_->import_model_requested = [this] {
        if (import_model_requested) import_model_requested(node_id_);
    };
    training_->export_model_requested = [this](const ModelWeightSelection& weights) {
        if (export_model_requested) {
            export_model_requested(node_id_, weights);
        }
    };
    training_->rename_model_requested = [this](const QString& model_id) {
        if (rename_model_requested) { rename_model_requested(node_id_, model_id); }
    };
    training_->delete_models_requested = [this](const QStringList& model_ids) {
        if (delete_models_requested) delete_models_requested(node_id_, model_ids);
    };
    training_->delete_model_weights_requested = [this](const ModelWeightSelection& weights) {
        if (delete_model_weights_requested) {
            delete_model_weights_requested(node_id_, weights);
        }
    };
    training_->delete_model_weight_requested = [this](const QString& model_id, const QString& weight_id) {
        if (delete_model_weight_requested) {
            delete_model_weight_requested(node_id_, model_id, weight_id);
        }
    };
    training_->clear_models_requested = [this] {
        if (clear_models_requested) clear_models_requested(node_id_);
    };
    inference_->import_model_requested = [this] {
        if (import_model_requested) import_model_requested(node_id_);
    };
    inference_->export_model_requested = [this](const ModelWeightSelection& weights) {
        if (export_model_requested) {
            export_model_requested(node_id_, weights);
        }
    };
    inference_->rename_model_requested = [this](const QString& model_id) {
        if (rename_model_requested) { rename_model_requested(node_id_, model_id); }
    };
    inference_->delete_models_requested = [this](const QStringList& model_ids) {
        if (delete_models_requested) delete_models_requested(node_id_, model_ids);
    };
    inference_->delete_model_weights_requested = [this](const ModelWeightSelection& weights) {
        if (delete_model_weights_requested) {
            delete_model_weights_requested(node_id_, weights);
        }
    };
    inference_->delete_model_weight_requested = [this](const QString& model_id, const QString& weight_id) {
        if (delete_model_weight_requested) {
            delete_model_weight_requested(node_id_, model_id, weight_id);
        }
    };
    inference_->clear_models_requested = [this] {
        if (clear_models_requested) clear_models_requested(node_id_);
    };
    inference_->changed = [this] { domain_changed(); };
    inference_->start_requested = [this](const InferenceLaunchRequest& request) {
        if (infer_requested) {
            infer_requested(node_id_, request);
        }
    };
    const auto request_conversion = [this](const QString& model_id, const QString& weight_id,
                                                    jocelin::config::WeightType target) {
        if (convert_weight_requested) {
            convert_weight_requested(node_id_, model_id, weight_id, target);
        }
    };
    training_->convert_weight_requested = request_conversion;
    inference_->convert_weight_requested = request_conversion;
    UiMetrics::apply_semantic_metrics(this);
    activate_step(Step::Data);
}

TaskWorkspace::~TaskWorkspace() {
    annotation_->clear();
}

void TaskWorkspace::bind(
    WorkflowGraph* graph, int node_id)
{
    results_->set_active(false);
    inference_->set_active(false);
    discard_review();
    graph_ = graph;
    node_id_ = node_id;
    training_->set_service(nullptr);
    inference_->set_service(nullptr);
    results_->set_service(nullptr);
    results_->open_annotation_requested = {};
    annotation_->clear();
    service_.reset();
    if (!graph_ || graph_->nodes().count(node_id_) == 0 ||
        graph_->node(node_id_).kind != NodeKind::TaskConfig) {
        clear();
        return;
    }
    try {
        service_ = std::make_unique<TaskWorkspaceService>(*graph_, node_id_);
        annotation_->bind(*service_, filters.annotation);
        if (annotation_->available()) {
            results_->open_annotation_requested = [this](const QString& sample_id, const QStringList& sample_ids) {
                open_annotation_sample(sample_id, sample_ids);
            };
        }
        service_->inference_selection_changed = [this] {
            inference_->synchronize_result_selection();
            results_->refresh();
            refresh_inference_result();
        };
        refresh();
        activate_step(Step::Data);
    } catch (const std::exception& error) {
        context_->setText(QString::fromUtf8(error.what()));
        refresh_step_availability();
    }
}

void TaskWorkspace::refresh_models() {
    const auto models = service_ ? service_->models() : std::vector<jocelin::model::ModelEntry>{};
    annotation_->set_models(models);
    if (training_) training_->set_models(models);
    if (inference_) inference_->set_models(models);
    if (results_) results_->set_models(models);
    if (service_) {
        const auto* selected = service_->find_model(service_->selected_model_id());
        if (!selected) {
            service_->select_inference_model(models.empty() ? QString{} : QString::fromStdString(models.front().id));
        } else if (!jocelin::model::find_weight(*selected, service_->selected_weight_id().toStdString())) {
            service_->select_inference_model(service_->selected_model_id());
        }
    }
    if (inference_) inference_->synchronize_result_selection();
    if (results_) results_->refresh();
    refresh_inference_result();
}

void TaskWorkspace::clear() {
    discard_review();
    reset_thumbnails(this);
    results_->open_annotation_requested = {};
    annotation_->clear();
    service_.reset();
    graph_ = nullptr;
    node_id_ = 0;
    annotation_binding_dirty_ = true;
    annotation_result_dirty_ = true;
    identity_->setText(tr("Task"));
    context_->clear();
    data_->set_service(nullptr);
    split_->set_service(nullptr);
    training_->set_service(nullptr);
    training_->set_models({});
    inference_->set_service(nullptr);
    inference_->set_models({});
    results_->set_service(nullptr);
    results_->set_models({});
    refresh_inference_result();
    refresh_step_availability();
}

void TaskWorkspace::refresh_annotation() {
    annotation_->refresh_samples();
    annotation_binding_dirty_ = false;
    refresh_inference_result();
}

void TaskWorkspace::refresh_inference_result() {
    annotation_->synchronize_selection();
    if (service_ && active_step_ != Step::Annotation) {
        annotation_result_dirty_ = true;
        return;
    }
    annotation_result_dirty_ = false;
    annotation_->refresh_prediction();
}

void TaskWorkspace::refresh() {
    if (!service_) return;
    try {
        service_->synchronize();
        const auto* module = find_task_module(service_->task().task);
        identity_->setText(
            module ? QString::fromLatin1(module->id).toUpper() : tr("TASK"));
        context_->clear();
        context_->hide();
        data_->set_service(service_.get());
        split_dirty_ = false;
        inference_dirty_ = false;
        split_->set_service(service_.get());
        training_->set_service(service_.get());
        inference_->set_service(service_.get());
        results_->set_service(service_.get());
        refresh_models();
        refresh_annotation();
        refresh_step_availability();
    } catch (const std::exception& error) {
        context_->setText(QString::fromUtf8(error.what()));
        context_->show();
        refresh_step_availability();
    }
}

void TaskWorkspace::refresh_step_availability() {
    const bool bound = service_ && service_->source_node_id() != 0;
    const bool has_samples = bound && !service_->binding().samples.empty();
    for (int index = 0; index < static_cast<int>(step_buttons_.size()); ++index) {
        QPushButton* button = step_buttons_[static_cast<size_t>(index)];
        if (!button) {
            continue;
        }
        const Step step = static_cast<Step>(index);
        const bool annotation = step == Step::Annotation;
        if (annotation) {
            button->setVisible(!service_ || annotation_->available());
        }
        const bool enabled = annotation
            ? annotation_->available() && (has_samples || annotation_->allow_without_samples())
            : step == Step::Data || has_samples ||
              (bound && (step == Step::Training || step == Step::Inference || step == Step::Results));
        const bool available = !runtime_busy_ || annotation || step == Step::Training || step == Step::Inference;
        button->setEnabled(enabled && available);
        button->setToolTip(enabled ? QString{} :
            !bound ? tr("Connect one Dataset node to this Task first.")
                   : tr("Import at least one valid sample in the connected Dataset."));
    }
}

void TaskWorkspace::highlight_step(int index) {
    for (int item = 0; item < static_cast<int>(step_buttons_.size()); ++item) {
        auto* button = step_buttons_[static_cast<size_t>(item)];
        if (!button) { continue; }
        button->setProperty("active", item == index);
        button->setProperty("done", item < index);
        button->style()->unpolish(button);
        button->style()->polish(button);
    }
}

void TaskWorkspace::discard_review() {
    if (review_) {
        pages_->removeWidget(review_);
        review_->deleteLater();
        review_ = nullptr;
    }
}

void TaskWorkspace::activate_step(Step step) {
    const int index = static_cast<int>(step);
    if (index < 0 || index >= static_cast<int>(step_buttons_.size())) return;
    auto* selected_button = step_buttons_[static_cast<size_t>(index)];
    if (!selected_button || !selected_button->isEnabled()) return;
    if (runtime_busy_) {
        // Keep the execution page bound. Re-entering it through refresh() would
        // overwrite the progress display and the pause/resume presentation.
        if (step == Step::Annotation && service_) {
            if (!review_) {
                const QString sample = annotation_->browser() ? annotation_->browser()->current_sample_id() : QString{};
                const auto* previews = active_step_ == Step::Inference ? &inference_->previews() : nullptr;
                review_ = new RuntimeReview(*service_, sample, previews, pages_);
                pages_->addWidget(review_);
            }
            inference_->set_active(false);
            pages_->setCurrentWidget(review_);
            review_->refresh_models();
            review_->refresh_prediction();
        } else if (step == Step::Training || step == Step::Inference) {
            if (step == Step::Inference && inference_dirty_) {
                inference_dirty_ = false;
                inference_->refresh_samples();
            }
            pages_->setCurrentIndex(index);
            inference_->set_active(step == Step::Inference);
        } else {
            return;
        }
        highlight_step(index);
        return;
    }
    if (step != Step::Annotation && !confirm_annotation_transition()) {
        return;
    }
    if (step == Step::Data && active_step_ == Step::Annotation && service_) {
        data_->refresh();
    }
    if (step != Step::Results) {
        results_->set_active(false);
    }
    if (step != Step::Inference) {
        inference_->set_active(false);
    }
    active_step_ = step;
    if (step == Step::Inference && inference_ && inference_dirty_) {
        inference_dirty_ = false;
        inference_->refresh_samples();
    }
    pages_->setCurrentIndex(index);
    highlight_step(index);
    const bool rebind_annotation = step == Step::Annotation && annotation_binding_dirty_;
    if (rebind_annotation) {
        // The Data page may replace the complete Task binding through an
        // explicit annotation-package import. Rebind the editor on entry so
        // it cannot retain its pre-import snapshot, while keeping the import
        // action itself responsive.
        refresh_annotation();
    }
    if (step == Step::Annotation && annotation_result_dirty_) {
        refresh_inference_result();
    }
    if (step == Step::Annotation && annotation_->browser()) {
        annotation_->browser()->apply_filter();
    }
    if (step == Step::Split && split_ && split_dirty_) {
        split_dirty_ = false;
        split_->refresh();
    }
    if (step == Step::Training && training_) training_->refresh();
    if (step == Step::Inference) {
        inference_->set_active(true);
    }
    if (step == Step::Results) {
        results_->set_active(true);
    }
}

void TaskWorkspace::open_annotation_sample(const QString& sample_id,
                                           const QStringList& sample_ids)
{
    if (!step_buttons_[static_cast<size_t>(Step::Annotation)]->isEnabled() ||
        !confirm_annotation_transition()) {
        return;
    }
    annotation_->open_sample(sample_id, sample_ids, [this] {
        if (active_step_ == Step::Annotation) {
            annotation_->browser()->apply_filter();
        } else {
            activate_step(Step::Annotation);
        }
    });
}

bool TaskWorkspace::confirm_annotation_transition() {
    return active_step_ != Step::Annotation || annotation_->confirm_transition();
}

void TaskWorkspace::domain_changed() {
    if (active_step_ == Step::Annotation) {
        split_dirty_ = true;
        inference_dirty_ = true;
        // Finish the editor's save/undo transaction before moving to another sample.
        if (auto* browser = annotation_->browser()) {
            QTimer::singleShot(0, browser, [this, browser] {
                if (active_step_ == Step::Annotation) {
                    browser->filter()->refresh_classes();
                    browser->apply_filter();
                    refresh_inference_result();
                }
            });
        }
    }
    if (changed) changed();
    refresh_step_availability();
    results_->refresh();
}

void TaskWorkspace::update_queue(const std::vector<QueueRow>& rows) {
    queue_->display(rows);
    if (rows.empty() || rows.front().state == QueueState::Pending) { return; }
    QString state;
    switch (rows.front().state) {
    case QueueState::Running: state = "running"; break;
    case QueueState::Pausing: state = "pausing"; break;
    case QueueState::Paused: state = "paused"; break;
    case QueueState::Stopping: state = "stopping"; break;
    case QueueState::Pending: return;
    }
    if (rows.front().training) { training_->show_execution_state(state); }
    else { inference_->show_execution_state(state); }
}

void TaskWorkspace::set_activity(TaskActivity activity) {
    runtime_busy_ = activity.kind != TaskActivity::Kind::Idle;
    back_->setEnabled(!runtime_busy_);
    pages_->widget(static_cast<int>(Step::Annotation))->setEnabled(!runtime_busy_);
    const bool owner = node_id_ == activity.node_id;
    training_->set_busy(owner && activity.kind == TaskActivity::Kind::Training);
    training_->set_queue_enabled(runtime_busy_);
    inference_->set_busy(owner && activity.kind == TaskActivity::Kind::Inference, runtime_busy_);
    if (!runtime_busy_ && (pages_->currentWidget() == training_ || pages_->currentWidget() == inference_)) {
        active_step_ = pages_->currentWidget() == training_ ? Step::Training : Step::Inference;
    }
    refresh_step_availability();
    if (!runtime_busy_ && review_) {
        if (pages_->currentWidget() == review_) {
            const QString sample = review_->current_sample_id();
            activate_step(Step::Annotation);
            if (annotation_->browser() && !sample.isEmpty()) {
                annotation_->browser()->activate_sample_id(sample);
            }
        }
        discard_review();
    }
}

void TaskWorkspace::training_started(int epochs) {
    activate_step(Step::Training);
    training_->begin(epochs);
    if (changed) changed();
}

void TaskWorkspace::update_training_progress(
    const TrainingProgress& progress)
{
    training_->update_progress(progress);
    if (review_) { review_->refresh_models(); }
}

void TaskWorkspace::finish_training(
    bool stopped,
    bool failed)
{
    training_->finish(stopped, failed);
    results_->refresh();
    if (changed) changed();
}

void TaskWorkspace::inference_started(const QString& model_id, const QString& weight_id) {
    activate_step(Step::Inference);
    inference_->begin(model_id, weight_id);
    if (changed) changed();
}

void TaskWorkspace::inference_preview(InferencePreview preview) {
    const QString key = QFileInfo(preview.image_path).absoluteFilePath();
    inference_->publish_preview(key, std::move(preview));
    if (review_) { review_->refresh_prediction(key); }
}

void TaskWorkspace::update_inference_progress(
    size_t done, size_t total, const QString& image, double ms_per_image)
{
    inference_->update_progress(done, total, image, ms_per_image);
}

void TaskWorkspace::finish_inference(bool failed)
{
    inference_->finish(failed);
    results_->refresh();
    if (!failed) {
        if (annotation_binding_dirty_) {
            refresh_annotation();
        } else {
            refresh_inference_result();
        }
    }
    if (changed) changed();
}

} // namespace studio
