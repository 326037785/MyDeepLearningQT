#include "modules/task/ui/annotation/annotation_editor.h"
#include "modules/task/application/task_workspace_service.h"
#include "modules/task/ui/annotation/od/detection_annotation.h"

#include <QTabWidget>

namespace studio {

AnnotationEditor create_detection_editor(QWidget* parent, const AnnotationContext& context) {
    auto* inspector = new QTabWidget(parent);
    auto* widget = new DetectionAnnotationWidget(inspector, parent);
    auto* service = &context.service;
    AnnotationEditor editor;
    editor.widget = widget;
    editor.inspector = inspector;
    editor.browser = widget->browser();
    editor.roi = widget->roi_editor;
    widget->sample_split_requested = context.assign_split;
    editor.classes = widget->class_list();
    widget->choose_class = context.choose_class;
    QObject::connect(widget, &DetectionAnnotationWidget::changed, widget, context.changed);
    editor.refresh_samples = [widget, service] { widget->set_service(service); };
    editor.refresh_prediction = [widget] { widget->refresh_prediction(); };
    editor.confirm_transition = [widget] { return widget->confirm_transition(); };
    editor.color_changed = [widget](const std::string&) { widget->refresh_class_display(); };
    return editor;
}

} // namespace studio
