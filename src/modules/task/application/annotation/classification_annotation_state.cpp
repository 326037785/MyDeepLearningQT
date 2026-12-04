#include "modules/task/application/annotation/classification_annotation_state.h"
#include "modules/workflow/model/workflow.h"

#include <algorithm>

namespace studio {
namespace {

bool valid_class(const std::vector<AnnotationClass>& classes, const TaskSampleBinding& sample) {
    return sample.class_label >= 0 && static_cast<size_t>(sample.class_label) < classes.size();
}

} // namespace

void refresh_classification_annotation(const std::vector<AnnotationClass>& classes, TaskSampleBinding& sample) {
    sample.annotation_state = valid_class(classes, sample) ? "annotated" : "unannotated";
}

} // namespace studio
