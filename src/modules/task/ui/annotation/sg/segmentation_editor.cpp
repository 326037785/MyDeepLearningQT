#include "modules/task/ui/annotation/annotation_editor.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/ui/annotation/sg/segmentation_annotation.h"
#include "modules/task/ui/annotation/sg/segmentation_classes.h"

#include <QListWidget>
#include <QMessageBox>
#include <QTabWidget>
#include <QTimer>

#include <stdexcept>

namespace studio {

AnnotationEditor create_segmentation_editor(QWidget* parent, const AnnotationContext& context) {
    auto* inspector = new QTabWidget(parent);
    auto* widget = new SegmentationAnnotationWidget(parent, inspector);
    auto* service = &context.service;
    AnnotationEditor editor;
    editor.widget = widget;
    editor.inspector = inspector;
    editor.browser = widget->browser();
    editor.roi = widget->roi_editor;
    widget->sample_split_requested = context.assign_split;
    const auto changed = context.changed;
    auto* classes = new SegmentationClasses(inspector, widget);
    classes->set_service(service);
    classes->changed = changed;
    classes->choose_class = context.choose_class;
    editor.classes = classes->list();
    editor.deselect_row = 0;
    editor.class_added = [classes] {
        const AnnotationClass* selected = classes->selected_class();
        classes->refresh(selected ? selected->id : std::string{});
    };
    editor.color_changed = [classes](const std::string& id) {
        QTimer::singleShot(0, classes, [classes, id] { classes->refresh(id); });
    };
    editor.confirm_transition = [widget] { return widget->confirm_transition(); };
    editor.clear_draft = [widget] { widget->canvas()->clear(); };
    widget->status = context.status;
    widget->save_mask = [service, widget, changed](const std::string& sample_id, const QImage& mask) {
        try {
            service->set_segmentation_mask(sample_id, mask);
            widget->refresh_samples(service->binding().samples, {});
            changed();
            return true;
        } catch (const std::exception& error) {
            QMessageBox::warning(widget, QWidget::tr("Mask metadata failed"),
                                 QString::fromUtf8(error.what()));
            return false;
        }
    };
    widget->samples_empty_requested = [service, widget, changed](const std::vector<std::string>& ids) {
        try {
            service->set_segmentation_samples_empty(ids);
            widget->refresh_samples(service->binding().samples, ids);
            changed();
        } catch (const std::exception& error) {
            QMessageBox::warning(widget, QWidget::tr("Cannot set empty target"), QString::fromUtf8(error.what()));
        }
    };
    editor.refresh_samples = [widget, service, refresh = editor.class_added] {
        refresh();
        if (service->source_node_id() != 0) {
            widget->set_task_dataset(service->binding().samples);
        } else {
            widget->set_task_dataset({});
        }
    };
    editor.refresh_prediction = [widget, service] {
        const auto* model = service->find_model(service->selected_model_id());
        // Partial inference may replace the result between image changes.
        const auto current_result = [service]() -> const InferenceResultSet* {
            return service->source_node_id() != 0 ? service->selected_inference_result() : nullptr;
        };
        QHash<int, QString> names;
        if (model) {
            for (const auto& value : model->classes) {
                names.insert(names.size(), QString::fromStdString(value.name));
            }
            widget->set_inference_result(current_result, names, model->classes, service->binding().classes);
        } else {
            widget->set_inference_result(current_result, names);
        }
    };
    return editor;
}

} // namespace studio
