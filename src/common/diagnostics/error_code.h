#pragma once

#include <cstdint>

namespace studio {

// Keep these values in sync with docs/error_inventory.md.
enum class ErrorCode : std::int32_t {
    ProjectWriteFailed = 2000,
    InvalidStagedInferenceMetadata = 2001,
    TrainingCheckpointUnavailable = 3000,
};

} // namespace studio
