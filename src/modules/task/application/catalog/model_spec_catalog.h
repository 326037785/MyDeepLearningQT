#pragma once

#include <array>
#include <string>

namespace studio {

struct ModelSpecOption {
    const char* task;
    const char* scale;
    int index;
    bool has_nms_iou_control = false;
};

inline constexpr std::array<ModelSpecOption, 13> model_spec_options{{
    {"sg", "n", 0},
    {"sg", "s", 0},
    {"sg", "m", 0},
    {"sg", "m", 1},
    {"sg", "m", 2},
    {"sg", "l", 0},
    {"cls", "s", 0},
    {"cls", "n", 0},
    {"od", "n", 0, true},
    {"od", "n", 1},
    {"ad", "n", 0},
    {"ad", "s", 0},
    {"ad", "s", 1},
}};

// Normalize the two original PatchCore identifiers only when reading persisted data.
inline void migrate_ad_spec(const std::string& task, std::string& scale, int& index) {
    if (task == "ad" && scale == "n" && (index == 1 || index == 2)) {
        scale = "s";
        --index;
    }
}

inline const ModelSpecOption* find_model_spec(const std::string& task, const std::string& scale, int index) {
    for (const ModelSpecOption& option : model_spec_options) {
        if (task == option.task && scale == option.scale && index == option.index) {
            return &option;
        }
    }
    return nullptr;
}

inline bool supports_model_spec(const std::string& task, const std::string& scale, int index) {
    return find_model_spec(task, scale, index) != nullptr;
}

inline const ModelSpecOption* first_model_spec(const std::string& task) {
    for (const auto& option : model_spec_options)
        if (task == option.task) return &option;
    return nullptr;
}

} // namespace studio
