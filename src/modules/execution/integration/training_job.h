#pragma once

#include "common/diagnostics/exception.h"

#include <training/training_service.h>

#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>

namespace studio {

struct TrainingProgress {
    int epoch = 0;
    int total_epochs = 0;
    jocelin::train::EpochResult result;
};

struct TrainingOutcome {
    int epoch = 0;
    int total_epochs = 0;
    std::optional<jocelin::training::EpochMetric> best_record;
    std::string best_model_path;
    std::string last_model_path;
    bool stopped = false;
    std::optional<ErrorInfo> error;
};

class TrainingJob final : public QObject {
public:
    explicit TrainingJob(QObject* parent = nullptr);
    ~TrainingJob() override;

    void start(jocelin::training::TrainingRequest request, int total_epochs);
    void request_stop();
    void request_pause();
    bool request_resume();
    bool is_running() const { return watcher_.isRunning(); }

    std::function<void(const TrainingProgress&)> progress;
    std::function<void()> paused;
    std::function<void(const QString&)> log;
    std::function<void(const QString&)> warning;
    std::function<void(const TrainingOutcome&)> completed;

private:
    enum class Command { Run, Pausing, Paused, Stop };

    TrainingOutcome run(const jocelin::training::TrainingRequest& request, int total_epochs);

    QFutureWatcher<TrainingOutcome> watcher_;
    std::mutex command_mutex_;
    std::condition_variable command_changed_;
    Command command_ = Command::Run;
};

} // namespace studio
