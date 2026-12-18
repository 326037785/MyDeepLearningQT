#pragma once

#include <QRect>
#include <string>
#include <vector>

namespace studio {
struct TaskDatasetBinding;
enum class RoiApplyScope { All, Forward, Specific };

struct RoiBatchRequest {
    std::string source_id;
    int image_index;
    QRect draft;
    QRect effective;
    RoiApplyScope scope;
    bool auto_match;
    // Visible selection for Specific, otherwise the ordered working set.
    std::vector<std::string> ids;
};

// Returns the number of skipped images, or -1 if the source is unavailable.
int apply_roi_batch(TaskDatasetBinding& data, const RoiBatchRequest& request);
}
