#pragma once
#include <QString>
#include <vector>

namespace studio {

// Read-only projection for the task pages. Conversion locks the entire editor.
enum class QueueAction { MoveUp, Cancel, Pause, Resume, Stop };
enum class QueueState { Pending, Running, Pausing, Paused, Stopping };

struct QueueRow {
    quint64 id = 0;
    QString name;
    bool training = false;
    QueueState state = QueueState::Pending;
    int percent = 0;
    bool controllable = true;
};

struct TaskActivity {
    enum class Kind { Idle, Training, Inference };
    Kind kind = Kind::Idle;
    int node_id = 0;
};

} // namespace studio
