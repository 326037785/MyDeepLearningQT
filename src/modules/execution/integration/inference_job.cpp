#include "modules/execution/integration/inference_job.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QElapsedTimer>
#include <runtime/device_service.h>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace studio {

InferenceJob::InferenceJob(QObject* parent) : QObject(parent) {
    connect(&watcher_, &QFutureWatcher<InferenceOutcome>::finished, this, [this] {
        if (completed) {
            completed(watcher_.result());
        }
    });
}

InferenceJob::~InferenceJob() {
    watcher_.waitForFinished();
}

void InferenceJob::start(jocelin::inference::InferenceRequest request, jocelin::inference::InferenceBatch samples) {
    if (watcher_.isRunning()) {
        throw std::runtime_error("inference job is already running");
    }
    const size_t total = samples.image_paths.size();
    if (request.config.batch_size <= 0 || total == 0 ||
        (!samples.targets.empty() && samples.targets.size() != total)) {
        throw std::invalid_argument("inference requires a positive batch size and aligned samples");
    }
    const jocelin::config::Device selected = request.config.device;
    if (!jocelin::runtime::device_is_available(selected)) {
        request.config.device = jocelin::config::cpu_device();
    }
    watcher_.setFuture(QtConcurrent::run([this, selected, request = std::move(request), samples = std::move(samples), total] {
        InferenceOutcome outcome;
        ErrorDomain legacy_domain = ErrorDomain::Core;
        try {
            jocelin::inference::Inference job(request);
            const jocelin::config::Device device = job.device();
            if (device != selected) {
                const QString message = tr("Inference device fallback: %1 -> %2")
                    .arg(QString::fromStdString(selected.id), QString::fromStdString(device.id));
                QMetaObject::invokeMethod(this, [this, message] {
                    if (warning) {
                        warning(message);
                    }
                }, Qt::QueuedConnection);
            }
            const size_t batch_size = static_cast<size_t>(request.config.batch_size);
            for (size_t start = 0; start < total;) {
                const size_t count = std::min(batch_size, total - start);
                const size_t end = start + count;
                jocelin::inference::InferenceBatch batch;
                batch.first_sample = start;
                batch.total_samples = total;
                batch.image_paths.assign(samples.image_paths.begin() + start, samples.image_paths.begin() + end);
                if (!samples.targets.empty()) {
                    batch.targets.assign(samples.targets.begin() + start, samples.targets.begin() + end);
                }
                QElapsedTimer timer;
                timer.start();
                auto report = job.infer(batch);
                const double elapsed_ms = static_cast<double>(timer.nsecsElapsed()) / 1000000.0;
                const double ms_per_image = count > 0
                    ? elapsed_ms / static_cast<double>(count) : 0.0;
                for (size_t index = start; index < end; ++index) {
                    outcome.inference_times_ms[samples.image_paths[index]] = ms_per_image;
                }
                if (start == 0) {
                    outcome.report = std::move(report);
                } else {
                    std::visit([&outcome](auto& value) {
                        using Report = std::decay_t<decltype(value)>;
                        auto& combined = std::get<Report>(outcome.report).samples;
                        combined.insert(combined.end(), std::make_move_iterator(value.samples.begin()),
                                        std::make_move_iterator(value.samples.end()));
                    }, report);
                }

                const QString image = QString::fromStdString(samples.image_paths[end - 1]);
                QMetaObject::invokeMethod(this, [this, end, total, image, ms_per_image] {
                    if (progress) {
                        progress(end, total, image, ms_per_image);
                    }
                }, Qt::QueuedConnection);
                start = end;
            }
            // Core returns the metrics of the whole job separately; this job keeps them on the
            // report it hands to the Project.
            const auto metrics = job.metric_result();
            legacy_domain = ErrorDomain::Studio;
            std::visit([&metrics](auto& report) {
                using Report = std::decay_t<decltype(report)>;
                if constexpr (std::is_same_v<Report, jocelin::result::cls::ClsInferenceResult>) {
                    report.metrics = std::get<jocelin::metric::cls::ClsScopeMetrics>(metrics);
                } else if constexpr (std::is_same_v<Report, jocelin::result::od::OdInferenceResult>) {
                    report.metrics = std::get<std::optional<jocelin::metric::MetricResult>>(metrics);
                }
            }, outcome.report);
            std::visit([&outcome](const auto& report) {
                using Report = std::decay_t<decltype(report)>;
                outcome.summary = QObject::tr("Inference completed for %1 image(s).").arg(report.samples.size());
                for (const auto& record : report.samples) {
                    outcome.summary += "\n" + QString::fromStdString(record.image_path);
                    if constexpr (std::is_same_v<Report, jocelin::result::od::OdInferenceResult>) {
                        outcome.summary += QObject::tr(" detections=%1").arg(record.detections.size());
                    } else if constexpr (std::is_same_v<Report, jocelin::result::cls::ClsInferenceResult>) {
                        outcome.summary += " -> " + QString::fromStdString(record.result_name)
                            + QObject::tr(" class=%1 confidence=%2")
                                .arg(record.predicted_class == -1 ? QObject::tr("Unknown") : QString::number(record.predicted_class))
                                .arg(record.confidence);
                    } else {
                        outcome.summary += " -> " + QString::fromStdString(record.result_name)
                            + QObject::tr(" confidence=%1 area=%2")
                                .arg(record.mean_confidence).arg(record.predicted_area);
                    }
                }
            }, outcome.report);
        } catch (...) {
            outcome.error = describe_current_error(legacy_domain, QObject::tr("Unknown inference error"));
        }
        return outcome;
    }));
}

} // namespace studio
