#pragma once

#include <QSplitter>

class QComboBox;
class QLabel;

namespace studio {
class ImageResultCanvas;
class InferencePreviewIndex;
class ProjectModelBrowser;
class SampleBrowser;
class TaskWorkspaceService;

// Saved targets and live predictions have separate read-only layers.
class RuntimeReview final : public QSplitter {
public:
    RuntimeReview(TaskWorkspaceService& service, const QString& sample_id,
                  const InferencePreviewIndex* previews, QWidget* parent);
    QString current_sample_id() const;
    void refresh_models();
    void refresh_prediction(const QString& key = {});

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
    const InferencePreviewIndex* previews_;
    QString image_path_;
    bool prediction_dirty_ = false;
    QLabel* prediction_;
};
} // namespace studio
