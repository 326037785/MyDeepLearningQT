#include "project_operation.h"
#include "modules/project/application/project_manager.h"

#include "common/ui/busy_progress_dialog.h"
#include <QEventLoop>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <exception>
#include <utility>

namespace studio {

void run_project_operation(ProjectManager& project, QWidget& parent,
                           const QString& message, std::function<void(ProjectManager&)> operation) {
    BusyProgressDialog progress(message, &parent);
    progress.show();
    run_project_operation(project, std::move(operation));
}

void run_project_operation(ProjectManager& project, std::function<void(ProjectManager&)> operation) {
    // Views keep reading the current project while the worker owns a separate copy.
    // Publish only on the UI thread, after all I/O succeeds.
    ProjectManager candidate = project;
    std::exception_ptr failure;
    QFutureWatcher<void> watcher;
    QEventLoop wait;
    QObject::connect(&watcher, &QFutureWatcher<void>::finished, &wait, &QEventLoop::quit);
    watcher.setFuture(QtConcurrent::run([&candidate, &failure, operation] {
        try {
            operation(candidate);
        } catch (...) {
            failure = std::current_exception();
        }
    }));
    wait.exec();
    watcher.waitForFinished();
    if (failure) {
        std::rethrow_exception(failure);
    }
    // Saving must retain the addresses of WorkflowDocument/graph objects bound to views.
    if (project.workflows().size() == candidate.workflows().size()) {
        for (size_t index = 0; index < project.workflows().size(); ++index) {
            project.workflows()[index] = std::move(candidate.workflows()[index]);
        }
        candidate.workflows() = std::move(project.workflows());
    }
    project = std::move(candidate);
}

} // namespace studio
