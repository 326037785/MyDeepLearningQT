#pragma once

#include <string_view>

namespace studio {

enum class InferenceCanvasMode { Image, Classification, Unsupported };

inline bool separate_heatmap(std::string_view task) {
    return task == "ad";
}

// Page composition only. Tasks provide prediction data and never own the canvas.
inline InferenceCanvasMode inference_canvas_mode(std::string_view task) {
    if (task == "cls") {
        return InferenceCanvasMode::Classification;
    }
    if (task == "sg" || task == "od" || task == "ad") {
        return InferenceCanvasMode::Image;
    }
    return InferenceCanvasMode::Unsupported;
}

} // namespace studio
