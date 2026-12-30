#pragma once

#include <functional>
#include <string>
#include <vector>

class QListWidget;
class QString;
class QTabWidget;
class QWidget;

namespace studio {

class RoiEditor;
class SampleBrowser;
class TaskWorkspaceService;

struct AnnotationContext {
    TaskWorkspaceService& service;
    std::function<void()> changed;
    std::function<void()> reload;
    std::function<void(const QString&)> status;
    std::function<std::string()> choose_class;
    std::function<void(const std::vector<std::string>&, const std::string&)> assign_split;
};

// The widget owns its inspector and browser. All callbacks expire with this binding.
struct AnnotationEditor {
    QWidget* widget = nullptr;
    QTabWidget* inspector = nullptr;
    SampleBrowser* browser = nullptr;
    RoiEditor* roi = nullptr;
    QListWidget* classes = nullptr;
    int deselect_row = -1;
    std::function<void()> refresh_samples;
    std::function<void()> refresh_prediction;
    std::function<bool()> confirm_transition;
    std::function<void()> clear_draft;
    std::function<void()> class_added;
    std::function<void(const std::string&)> color_changed;
};

struct TaskAnnotationSpec {
    bool allow_without_samples;
    AnnotationEditor (*create)(QWidget*, const AnnotationContext&);
};

const TaskAnnotationSpec* find_task_annotation(const std::string& task);
AnnotationEditor create_anomaly_editor(QWidget* parent, const AnnotationContext& context);
AnnotationEditor create_classification_editor(QWidget* parent, const AnnotationContext& context);
AnnotationEditor create_segmentation_editor(QWidget* parent, const AnnotationContext& context);
AnnotationEditor create_detection_editor(QWidget* parent, const AnnotationContext& context);

} // namespace studio
