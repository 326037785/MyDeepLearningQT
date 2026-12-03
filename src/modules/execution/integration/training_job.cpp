#include "modules/execution/integration/training_job.h"

#include <QtConcurrent/QtConcurrentRun>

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

void TrainingJob::start(jocelin::training::TrainingRequest request) {
    if (watcher_.isRunning()) {
        throw std::runtime_error("training job is already running");
    }
    {
        const std::lock_guard<std::mutex> lock(command_mutex_);
        command_ = Command::Run;
    }
    watcher_.setFuture(QtConcurrent::run([this, request = std::move(request)] { return run(request); }));
}

TrainingOutcome TrainingJob::run(const jocelin::training::TrainingRequest& request) {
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
        jocelin::training::Training job(request, post_log);
        const auto& effective = job.effective_config();
        const auto& resume = job.resume();
        outcome.epoch = resume.epoch;
        outcome.total_epochs = effective.num_epochs;
        outcome.best_record = resume.best_record;
        outcome.best_model_path = resume.best_model_path;
        if (resume.epoch > 0) {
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

        const fs::path directory = fs::u8path(effective.model_save_dir);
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
        const auto save_epoch = [&] {
            if (last_saved_epoch != outcome.epoch && save("last.pt", outcome.last_model_path, last_error)) {
                last_saved_epoch = outcome.epoch;
            }
            if ((outcome.best_model_path.empty() || improves(current, best_saved)) &&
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
                if (stop && outcome.epoch > resume.epoch) {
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
            const TrainingProgress update{outcome.epoch, outcome.total_epochs, result};
            QMetaObject::invokeMethod(this, [this, update] {
                if (progress) {
                    progress(update);
                }
            }, Qt::QueuedConnection);
            if (outcome.epoch % effective.save_interval == 0) {
                save_epoch();
            }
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
