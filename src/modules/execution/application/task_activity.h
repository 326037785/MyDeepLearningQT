#pragma once

namespace studio {

// Read-only projection for the task pages. Conversion locks the entire editor.
struct TaskActivity {
    enum class Kind { Idle, Training, Inference };
    Kind kind = Kind::Idle;
    int node_id = 0;
};

} // namespace studio
