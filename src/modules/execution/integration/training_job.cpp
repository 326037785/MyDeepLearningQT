#include "modules/task/application/training/training_fields.h"
#include "modules/settings/application/annotation_preferences.h"
#include <QTemporaryDir>
#include "modules/execution/integration/training_job.h"

#include <QtConcurrent/QtConcurrentRun>
#include <runtime/device_service.h>

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace studio {
namespace {

using jocelin::training::EpochMetric;

bool improves(const std::optional<EpochMetric>& candidate, const std::optional<EpochMetric>& best) {
    return candidate && (!best || candidate->value > best->value);
}

} // namespace

TrainingJob::TrainingJob(QObject* parent) : QObject(parent) {
    connect(&watcher_, &QFutureWatcher<TrainingOutcome>::finished, this, [this] {
        if (completed) {
            completed(watcher_.result());
        }
    });
}

TrainingJob::~TrainingJob() {
    request_stop();
    watcher_.waitForFinished();
}

void TrainingJob::start(jocelin::training::TrainingRequest request, int total_epochs, TrainingRings rings) {
    if (watcher_.isRunning()) {
        throw std::runtime_error("training job is already running");
    }
    {
        const std::lock_guard<std::mutex> lock(command_mutex_);
        command_ = Command::Run;
    }
    if (request.config.save_interval < 1 || total_epochs < 1) {
        throw std::invalid_argument("training requires a positive save interval and epoch count");
    }
    if (!jocelin::runtime::device_is_available(request.config.device)) {
        const QString selected = QString::fromStdString(request.config.device.id);
        request.config.device = jocelin::config::cpu_device();
        const QString message = tr("Training device fallback: %1 -> %2")
            .arg(selected, QString::fromStdString(request.config.device.id));
        if (log) {
            log(message);
        }
        if (warning) {
            warning(message);
        }
    }
    watcher_.setFuture(QtConcurrent::run([this, request = std::move(request), total_epochs,
                                          rings = std::move(rings), cache = annular_cache_enabled()]() mutable {
        return run(request, total_epochs, rings, cache);
    }));
}

TrainingOutcome TrainingJob::run(jocelin::training::TrainingRequest& request, int total_epochs,
                                 const TrainingRings& rings, bool cache) {
    namespace fs = std::filesystem;

    TrainingOutcome outcome;
    auto post_log = [this](const std::string& value) {
        const QString message = QString::fromStdString(value);
        QMetaObject::invokeMethod(this, [this, message] {
            if (log) {
                log(message);
            }
        }, Qt::QueuedConnection);
    };

    try {
        // Keep files alive through pause/resume and until Core releases its loaders.
        std::unique_ptr<QTemporaryDir> temporary;
        if (!rings.empty()) {
            if (!cache) {
                temporary = std::make_unique<QTemporaryDir>();
                if (!temporary->isValid()) { throw std::runtime_error("Cannot create annular training directory"); }
            }
            const AnnularCache maps = make_annular_cache();
            for (auto& sample : request.samples.samples) {
                const auto ring = rings.find(sample.sample_id);
                if (ring == rings.end()) { continue; }
                {
                    const std::lock_guard<std::mutex> lock(command_mutex_);
                    if (command_ == Command::Stop) { outcome.stopped = true; return outcome; }
                }
                prepare_annular_sample(sample, ring->second, temporary ? temporary->path() : QString{},
                                        request.config.num_classes, maps);
            }
        }
        jocelin::training::Training job(request, post_log);
        const auto& resume = job.resume();
        outcome.epoch = resume.epoch;
        outcome.total_epochs = total_epochs;
        outcome.best_record = resume.best_record;
        outcome.best_model_path = resume.best_model_path;
        if (request.weight_source.mode == jocelin::config::WeightMode::Resume) {
            outcome.last_model_path = request.weight_source.path;
        }
        for (const auto& adjustment : job.adjustments()) {
            if (adjustment.field == jocelin::train::ConfigField::Device) {
                const QString message = tr("Training device fallback: %1 -> %2. %3")
                    .arg(QString::fromStdString(adjustment.requested),
                         QString::fromStdString(adjustment.effective),
                         QString::fromStdString(adjustment.reason));
                QMetaObject::invokeMethod(this, [this, message] {
                    if (warning) {
                        warning(message);
                    }
                }, Qt::QueuedConnection);
            }
        }

        const fs::path directory = fs::u8path(request.config.model_save_dir);
        std::optional<EpochMetric> best_saved = resume.best_saved;
        int last_saved_epoch = resume.epoch;
        std::optional<EpochMetric> current;
        std::optional<ErrorInfo> last_error;
        std::optional<ErrorInfo> best_error;
        const auto save = [&](const char* filename, std::string& path, std::optional<ErrorInfo>& failure) {
            const std::string destination = (directory / filename).u8string();
            try {
                path = job.save_checkpoint(destination);
                failure.reset();
                post_log("Saved " + std::string(filename) + " at epoch " + std::to_string(outcome.epoch));
                return true;
            } catch (...) {
                failure = describe_current_error(ErrorDomain::Core, tr("Unknown checkpoint error"));
                post_log(tr("Saving %1 at epoch %2 failed: %3")
                    .arg(QString::fromLatin1(filename)).arg(outcome.epoch).arg(failure->log_text()).toStdString());
                return false;
            }
        };
        if (training_uses_fit(request.config.tool_type, request.config.model_scale, request.config.model_index)) {
            const auto stop_requested = [this] {
                const std::lock_guard<std::mutex> lock(command_mutex_);
                return command_ == Command::Stop;
            };
            if (stop_requested()) {
                outcome.stopped = true;
                return outcome;
            }
            const auto fitted = job.fit();
            if (stop_requested()) {
                outcome.stopped = true;
                return outcome;
            }
            outcome.epoch = 1;
            outcome.total_epochs = 1;
            outcome.last_model_path = job.save_checkpoint((directory / "last.pt").u8string());
            post_log("Fit completed on " + std::to_string(fitted.fitted_sample_count) + " OK images");
            return outcome;
        }
        const auto save_epoch = [&] {
            if (last_saved_epoch != outcome.epoch && save("last.pt", outcome.last_model_path, last_error)) {
                last_saved_epoch = outcome.epoch;
            }
            if (request.config.tool_type != jocelin::config::ToolType::Ad &&
                (outcome.best_model_path.empty() || improves(current, best_saved)) &&
                save("best.pt", outcome.best_model_path, best_error)) {
                best_saved = current;
            }
        };

        while (true) {
            bool stop = false;
            {
                std::unique_lock<std::mutex> lock(command_mutex_);
                if (command_ == Command::Pausing && outcome.epoch > resume.epoch &&
                    outcome.epoch < outcome.total_epochs) {
                    command_ = Command::Paused;
                    QMetaObject::invokeMethod(this, [this] {
                        {
                            const std::lock_guard<std::mutex> lock(command_mutex_);
                            if (command_ != Command::Paused) {
                                return;
                            }
                        }
                        if (paused) {
                            paused();
                        }
                    }, Qt::QueuedConnection);
                    command_changed_.wait(lock, [this] { return command_ != Command::Paused; });
                }
                stop = command_ == Command::Stop;
            }
            if (stop || outcome.epoch == outcome.total_epochs) {
                if (stop && outcome.epoch > resume.epoch &&
                    (!outcome.last_model_path.empty() || !outcome.best_model_path.empty())) {
                    save_epoch();
                }
                outcome.stopped = stop && outcome.epoch < outcome.total_epochs;
                break;
            }

            const auto result = job.train_epoch();
            ++outcome.epoch;
            current.reset();
            if (result.validation_metric && std::isfinite(*result.validation_metric)) {
                current = EpochMetric{outcome.epoch, *result.validation_metric, result.validation_metric_name};
            }
            if (improves(current, outcome.best_record)) {
                outcome.best_record = current;
            }
            {
                const std::lock_guard<std::mutex> lock(command_mutex_);
                if (command_ == Command::Stop && outcome.last_model_path.empty() && outcome.best_model_path.empty()) {
                    outcome.stopped = true;
                    break;
                }
            }
            if ((request.config.tool_type == jocelin::config::ToolType::Ad && outcome.epoch == outcome.total_epochs) ||
                outcome.epoch % request.config.save_interval == 0) {
                save_epoch();
            }
            const TrainingProgress update{outcome.epoch, outcome.total_epochs, result};
            QMetaObject::invokeMethod(this, [this, update] {
                if (progress) {
                    progress(update);
                }
            }, Qt::QueuedConnection);
        }

        outcome.error = last_error ? last_error : best_error;
    } catch (...) {
        outcome.error = describe_current_error(ErrorDomain::Core, tr("Unknown training error"));
    }
    return outcome;
}

void TrainingJob::request_stop() {
    {
        const std::lock_guard<std::mutex> lock(command_mutex_);
        command_ = Command::Stop;
    }
    command_changed_.notify_one();
}

void TrainingJob::request_pause() {
    const std::lock_guard<std::mutex> lock(command_mutex_);
    if (command_ == Command::Run) {
        command_ = Command::Pausing;
    }
}

bool TrainingJob::request_resume() {
    {
        const std::lock_guard<std::mutex> lock(command_mutex_);
        if (command_ != Command::Paused) {
            return false;
        }
        command_ = Command::Run;
    }
    command_changed_.notify_one();
    return true;
}

} // namespace studio
