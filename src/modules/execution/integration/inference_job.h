#pragma once

#include "common/diagnostics/exception.h"
#include "modules/task/application/inference_preview.h"

#include <inference/inference_service.h>

#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <condition_variable>
#include <mutex>
#include <functional>
#include <map>
#include <optional>
#include <string>

namespace studio {

struct InferenceOutcome {
    bool stopped = false;
    QString summary;
    std::optional<ErrorInfo> error;
    jocelin::inference::InferenceReport report;
    // Batch-average milliseconds per image, keyed by input image path.
    std::map<std::string, double> inference_times_ms;
};

class InferenceJob final : public QObject {
public:
    explicit InferenceJob(QObject* parent = nullptr);
    ~InferenceJob() override;
    void start(jocelin::inference::InferenceRequest request, jocelin::inference::InferenceBatch samples);
    void request_pause();
    void request_resume();
    void request_stop();
    std::function<void()> paused;
    bool is_running() const { return watcher_.isRunning(); }
    std::function<void(const QString&)> warning;
    std::function<void(size_t, size_t, const QString&, double)> progress;
    std::function<void(InferencePreview)> preview_ready;
    std::function<void(InferenceOutcome)> completed;

private:
    enum class Command { Run, Pause, Stop };
    std::mutex mutex_;
    std::condition_variable wake_;
    Command command_ = Command::Run;
    QFutureWatcher<InferenceOutcome> watcher_;
};

} // namespace studio
