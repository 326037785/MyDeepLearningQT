#pragma once

#include "common/diagnostics/exception.h"

#include <inference/inference_service.h>

#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <functional>
#include <optional>

namespace studio {

struct InferenceOutcome {
    QString summary;
    std::optional<ErrorInfo> error;
    jocelin::inference::InferenceReport report;
};

class InferenceJob final : public QObject {
public:
    explicit InferenceJob(QObject* parent = nullptr);
    ~InferenceJob() override;
    void start(jocelin::inference::InferenceRequest request, jocelin::inference::InferenceBatch samples);
    bool is_running() const { return watcher_.isRunning(); }
    std::function<void(const QString&)> warning;
    std::function<void(size_t, size_t, const QString&)> progress;
    std::function<void(const InferenceOutcome&)> completed;

private:
    QFutureWatcher<InferenceOutcome> watcher_;
};

} // namespace studio
