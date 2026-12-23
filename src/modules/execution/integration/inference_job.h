#pragma once

#include "common/diagnostics/exception.h"
#include "modules/task/application/inference_preview.h"

#include <inference/inference_service.h>

#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <optional>
#include <string>

namespace studio {

struct InferenceOutcome {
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
    bool is_running() const { return watcher_.isRunning(); }
    std::function<void(const QString&)> warning;
    std::function<void(size_t, size_t, const QString&, double)> progress;
    std::function<void(InferencePreview)> preview_ready;
    std::function<void(InferenceOutcome)> completed;

private:
    QFutureWatcher<InferenceOutcome> watcher_;
};

} // namespace studio
