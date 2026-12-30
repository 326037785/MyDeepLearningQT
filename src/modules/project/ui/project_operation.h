#pragma once

#include <functional>

class QString;
class QWidget;

namespace studio {

class ProjectManager;

// For callers already displaying a modal progress dialog across multiple steps.
void run_project_operation(ProjectManager& project, std::function<void(ProjectManager&)> operation);

// Run on a private project copy and publish it on the UI thread after completion.
void run_project_operation(ProjectManager& project, QWidget& parent, const QString& message,
                           std::function<void(ProjectManager&)> operation);

} // namespace studio
