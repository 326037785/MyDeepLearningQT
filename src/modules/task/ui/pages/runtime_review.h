#pragma once

#include <QSplitter>

class QComboBox;
class QLabel;

namespace studio {
class ImageResultCanvas;
class ProjectModelBrowser;
class SampleBrowser;
class TaskWorkspaceService;

// A running task exposes saved targets only. No editor, undo stack or model commands.
class RuntimeReview final : public QSplitter {
public:
    RuntimeReview(TaskWorkspaceService& service, const QString& sample_id, QWidget* parent);
    QString current_sample_id() const;
    void refresh_models();

private:
    void select_sample(int index);
    void show_image(int image_index);

    const TaskWorkspaceService& service_;
    SampleBrowser* samples_;
    ProjectModelBrowser* models_;
    ImageResultCanvas* canvas_;
    QComboBox* images_;
    QLabel* caption_;
    QLabel* label_;
};
} // namespace studio
