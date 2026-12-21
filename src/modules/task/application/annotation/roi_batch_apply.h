#pragma once

#include <common/geometry/annular.h>

#include <QRect>
#include <string>
#include <vector>

namespace studio {
struct TaskDatasetBinding;
enum class RoiApplyScope { All, Forward, Specific };
enum class RoiShape { Rectangle, Annulus };

struct RoiBatchRequest {
    std::string source_id;
    int image_index;
    QRect draft;
    QRect effective;
    RoiApplyScope scope;
    bool auto_match;
    // Ordered working set after filtering.
    std::vector<std::string> ids;
    double max_error = 0.10;
    RoiShape shape = RoiShape::Rectangle;
    jocelin::geo::Annulus annulus{};
};

// Returns the number of skipped images, or -1 if the source is unavailable.
int apply_roi_batch(TaskDatasetBinding& data, const RoiBatchRequest& request);
}
