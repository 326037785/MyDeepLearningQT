#include "modules/task/ui/annotation/annotation_editor.h"

namespace studio {

const TaskAnnotationSpec* find_task_annotation(const std::string& task) {
    static const TaskAnnotationSpec classification{false, create_classification_editor};
    static const TaskAnnotationSpec segmentation{true, create_segmentation_editor};
    static const TaskAnnotationSpec detection{true, create_detection_editor};
    static const TaskAnnotationSpec anomaly{false, create_anomaly_editor};
    if (task == "cls") {
        return &classification;
    }
    if (task == "sg") {
        return &segmentation;
    }
    if (task == "od") {
        return &detection;
    }
    if (task == "ad") {
        return &anomaly;
    }
    return nullptr;
}

} // namespace studio
