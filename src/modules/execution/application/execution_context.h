#pragma once

#include "modules/execution/integration/inference_job.h"
#include "modules/execution/integration/training_job.h"
#include <common/model/model_list.h>
#include <array>
#include <variant>

namespace studio {

// Each job belongs to one submission. ExecutionModule owns the QObjects and
// retires them after their last callback, without reusing the callback target.
struct TrainingExecution {
    TrainingJob* job;
    QString capacity;
    int model_index = 0;
    int epochs = 0;
    QString source_mode;
    QString parent_model_id;
    QString source_weight_id;
    QString run_id;
    int run_number = 0;
    QString run_directory;
    QString started_at;
    QString log_path;
    bool by_patch = false;
    std::array<int, 2> patch_size{};
    std::array<int, 2> step_size{};
};

struct InferenceExecution {
    InferenceJob* job;
    QString weight_id;
    QString staging;
    std::string previous_status;
};

struct ConversionOutcome {
    jocelin::model::ModelWeight weight;
    std::optional<ErrorInfo> error;
};

struct ConversionExecution {
    QFutureWatcher<ConversionOutcome>* job;
};

using ExecutionOperation = std::variant<TrainingExecution, InferenceExecution, ConversionExecution>;
enum class ExecutionPhase { Preparing, Running, Finalizing };

// GUI thread only. No context means idle. Pause/stop commands stay in TrainingJob.
struct ExecutionContext {
    quint64 id;
    QString project_id;
    QString workflow_id;
    int node_id;
    QString model_id;
    ExecutionOperation operation;
    ExecutionPhase phase = ExecutionPhase::Preparing;
};

} // namespace studio
