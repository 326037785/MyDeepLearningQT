#include "modules/task/ui/annotation/annotation_editor.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/ui/annotation/cls/classification_annotation.h"

#include <QListWidget>
#include <QMessageBox>
#include <QSet>
#include <QTabWidget>

#include <algorithm>
#include <stdexcept>

namespace studio {

AnnotationEditor create_classification_editor(QWidget* parent, const AnnotationContext& context) {
    auto* inspector = new QTabWidget(parent);
    auto* widget = new ClassificationAnnotationWidget(parent, inspector);
    auto* service = &context.service;
    AnnotationEditor editor;
    editor.widget = widget;
    editor.inspector = inspector;
    editor.browser = widget->browser();
    editor.roi = widget->roi_editor;
    widget->sample_split_requested = context.assign_split;
    editor.classes = widget->class_list();
    const auto changed = context.changed;
    const auto reload = context.reload;
    widget->class_assigned = [service, changed](const std::vector<std::string>& sample_ids, int class_index) {
        if (class_index < 0 ||
            class_index >= static_cast<int>(service->binding().classes.size())) {
            return;
        }
        const std::string class_id = service->binding().classes[static_cast<size_t>(class_index)].id;
        for (const std::string& sample_id : sample_ids) {
            service->set_class_for_sample(sample_id, class_id);
        }
        changed();
    };
    widget->assignment()->move_requested = [service, widget, reload, changed](const std::string& id, int direction) {
        if (service->move_class(id, direction).empty()) {
            return;
        }
        reload();
        widget->class_list()->setCurrentRow(annotation_class_label(service->binding(), id));
        changed();
    };
    widget->assignment()->remove_requested = [service, widget, reload, changed](const std::string& id) {
        const auto& binding = service->binding();
        const int label = annotation_class_label(binding, id);
        if (label < 0) {
            return;
        }
        const bool used = std::any_of(binding.samples.begin(), binding.samples.end(),
            [label](const TaskSampleBinding& sample) { return sample.class_label == label; });
        if (used && QMessageBox::question(widget, QWidget::tr("Delete class"),
                QWidget::tr("Delete “%1” and its labels from all samples?")
                    .arg(QString::fromStdString(binding.classes[label].name)),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
            return;
        }
        service->remove_class(id);
        reload();
        changed();
    };
    widget->class_add_requested = [service, widget, changed](const QString& name) -> std::vector<AnnotationClass> {
        try {
            service->add_class(name.toStdString());
            changed();
            return service->binding().classes;
        } catch (const std::exception& error) {
            QMessageBox::warning(widget, QWidget::tr("Cannot add class"),
                                 QString::fromUtf8(error.what()));
            return {};
        }
    };
    editor.refresh_samples = [widget, service] {
        if (service->source_node_id() == 0) {
            widget->set_dataset({}, {}, {});
            return;
        }
        QVector<int> labels;
        QStringList class_names;
        const std::vector<AnnotationClass>& classes = service->binding().classes;
        for (const AnnotationClass& value : classes) {
            class_names.push_back(QString::fromStdString(value.name));
        }
        for (const auto& sample : service->binding().samples) {
            labels.push_back(sample.class_label);
        }
        widget->set_dataset(
            service->binding().samples,
            class_names,
            labels,
            classes);
    };
    editor.refresh_prediction = [widget, service] {
        const auto* model = service->find_model(service->selected_model_id());
        // Partial inference may replace the result between image changes.
        const auto current_result = [service]() -> const InferenceResultSet* {
            return service->source_node_id() != 0 ? service->selected_inference_result() : nullptr;
        };
        const auto* selected = current_result();
        QStringList classes;
        if (model) {
            for (const auto& value : model->classes) {
                classes.push_back(QString::fromStdString(value.name));
            }
        }
        std::optional<jocelin::inference::InferenceMetric> filtered;
        const jocelin::metric::cls::ClsScopeMetrics* metrics = nullptr;
        if (selected) {
            QSet<QString> ids;
            for (const auto& sample : service->binding().samples) {
                if (sample.selected) {
                    ids.insert(QString::fromStdString(sample.sample_id));
                }
            }
            std::vector<const ResultReference*> included;
            for (const auto& entry : selected->samples) {
                if (ids.contains(QString::fromStdString(entry.source_sample_id))) {
                    included.push_back(&entry);
                }
            }
            if (included.size() != selected->samples.size()) {
                filtered = service->metrics(*selected, included);
            }
            const auto& scope = filtered ? *filtered : service->full_metrics(*selected);
            metrics = std::get_if<jocelin::metric::cls::ClsScopeMetrics>(&scope);
        }
        widget->set_inference_result(current_result, classes, metrics);
    };
    return editor;
}

} // namespace studio
