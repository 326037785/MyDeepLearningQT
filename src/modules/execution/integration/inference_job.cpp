#include "modules/execution/integration/inference_job.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QElapsedTimer>
#include <QThreadPool>
#include <runtime/device_service.h>

#include <algorithm>
#include <exception>
#include <memory>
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
    request_stop();
    watcher_.waitForFinished();
}

void InferenceJob::request_pause() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (command_ == Command::Run) { command_ = Command::Pause; }
}

void InferenceJob::request_resume() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (command_ == Command::Pause) { command_ = Command::Run; }
    wake_.notify_one();
}

void InferenceJob::request_stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    command_ = Command::Stop;
    wake_.notify_one();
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
            // One writer per job, independent of the global pool running inference.
            // Pool destruction joins a pending write even if the next computation throws.
            QThreadPool writer;
            writer.setMaxThreadCount(1);
            std::optional<QFuture<std::exception_ptr>> pending;
            const auto drain = [&pending] {
                if (!pending) { return; }
                const std::exception_ptr failure = pending->result();
                pending.reset();
                if (failure) { std::rethrow_exception(failure); }
            };
            const auto submit = [&](jocelin::inference::ResultWrite write) {
                drain();
                // Qt 5 copies its runnable. Keep a single owner of the sample payload.
                auto task = std::make_shared<jocelin::inference::ResultWrite>(std::move(write));
                pending = QtConcurrent::run(&writer, [this, task, &report = outcome.report]() -> std::exception_ptr {
                    try {
                        (*task)(report);
                        // Read only the newly appended CPU record on the single writer.
                        // The queued event owns its data independently of report reallocation.
                        InferencePreview preview;
                        std::visit([&preview](const auto& batch) {
                            const auto& record = batch.samples.back();
                            using Record = std::decay_t<decltype(record)>;
                            preview.image_path = QString::fromStdString(record.image_path);
                            if constexpr (std::is_same_v<Record, jocelin::result::ad::AdResult>) {
                                preview.heatmap_path = QString::fromStdString(record.heatmap_path);
                                preview.predicted_class = record.ng ? 1 : 0;
                            } else if constexpr (std::is_same_v<Record, jocelin::result::sg::SgResult>) {
                                preview.mask_path = QString::fromStdString(record.mask_path);
                            } else if constexpr (std::is_same_v<Record, jocelin::result::cls::ClsResult>) {
                                preview.heatmap_path = QString::fromStdString(record.heatmap_path);
                                preview.predicted_class = record.predicted_class;
                            } else {
                                preview.detection_size = QSize(record.source_size.width, record.source_size.height);
                                preview.detections = record.detections;
                            }
                        }, report);
                        QMetaObject::invokeMethod(this, [this, preview = std::move(preview)]() mutable {
                            if (preview_ready) { preview_ready(std::move(preview)); }
                        }, Qt::QueuedConnection);
                        return {};
                    } catch (...) {
                        return std::current_exception();
                    }
                });
            };
            const size_t batch_size = static_cast<size_t>(request.config.batch_size);
            size_t start = 0;
            while (start < total) {
                if (start > 0) {
                    std::unique_lock<std::mutex> lock(mutex_);
                    if (command_ != Command::Run) {
                        lock.unlock();
                        drain();
                        lock.lock();
                        if (command_ == Command::Pause) {
                            QMetaObject::invokeMethod(this, [this] {
                                if (paused) { paused(); }
                            }, Qt::QueuedConnection);
                            wake_.wait(lock, [this] { return command_ != Command::Pause; });
                        }
                        if (command_ == Command::Stop) {
                            outcome.stopped = true;
                            break;
                        }
                    }
                }
                const size_t count = std::min(batch_size, total - start);
                const size_t end = start + count;
                jocelin::inference::InferenceBatch batch;
                batch.first_sample = start;
                batch.total_samples = total;
                batch.image_paths.assign(samples.image_paths.begin() + start, samples.image_paths.begin() + end);
                if (!samples.targets.empty()) {
                    batch.targets.assign(samples.targets.begin() + start, samples.targets.begin() + end);
                }

                // Allow Core to decode one image ahead without changing the batch boundary.
                if (request.config.tool_type == jocelin::config::ToolType::Sg && end < total) {
                    batch.next_image_path = samples.image_paths[end];
                }

                QElapsedTimer timer;
                timer.start();
                job.infer_to(batch, submit);
                if (end == total) { drain(); }
                const double elapsed_ms = static_cast<double>(timer.nsecsElapsed()) / 1000000.0;
                const double ms_per_image = count > 0
                    ? elapsed_ms / static_cast<double>(count) : 0.0;
                for (size_t index = start; index < end; ++index) {
                    outcome.inference_times_ms[samples.image_paths[index]] = ms_per_image;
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
            const size_t written = std::visit([](const auto& report) {
                return report.samples.size();
            }, outcome.report);
            if (written != start) {
                throw std::runtime_error("Incomplete inference report after result writes");
            }
            if (outcome.stopped) {
                outcome.summary = QObject::tr("Inference stopped after %1 of %2 images.").arg(start).arg(total);
                return outcome;
            }
            auto metrics = job.metric_result();
            legacy_domain = ErrorDomain::Studio;
            std::visit([&metrics](auto& report) {
                report.metrics = std::get<decltype(report.metrics)>(std::move(metrics));
            }, outcome.report);
            std::visit([&outcome](const auto& report) {
                using Report = std::decay_t<decltype(report)>;
                outcome.summary = QObject::tr("Inference completed for %1 image(s).").arg(report.samples.size());
                for (const auto& record : report.samples) {
                    outcome.summary += "\n" + QString::fromStdString(record.image_path);
                    if constexpr (std::is_same_v<Report, jocelin::result::ad::AdInferenceResult>) {
                        outcome.summary += tr(" %1 score=%2").arg(record.ng ? "NG" : "OK").arg(record.anomaly_score);
                    } else if constexpr (std::is_same_v<Report, jocelin::result::od::OdInferenceResult>) {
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
