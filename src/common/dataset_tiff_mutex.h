#pragma once
#include <mutex>

namespace studio {
// Share the full-resolution TIFF budget across import, preview and thumbnails.
inline std::mutex& dataset_tiff_mutex() {
    static std::mutex mutex;
    return mutex;
}
}
