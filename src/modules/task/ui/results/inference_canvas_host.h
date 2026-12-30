#pragma once

#include <QStackedWidget>
#include <string>

class QLabel;

namespace studio {
class ClassificationCanvas;
class ImageResultCanvas;
struct PreviewLayers;

class InferenceCanvasHost final : public QStackedWidget {
public:
    explicit InferenceCanvasHost(QWidget* parent);
    bool bind(const std::string& task_id);
    bool supported() const;
    QString layer_title() const;
    bool show_image(const QString& path);
    void set_prediction(PreviewLayers layers);
    void set_prediction_visible(bool visible);
    void set_heatmap_visible(bool visible);
    void set_annotation_visible(bool visible);
    void set_annotation_text(const QString& text);
    void clear();

private:
    ImageResultCanvas* image_;
    ClassificationCanvas* classification_;
    QLabel* unsupported_;
    std::string task_id_;
    QString image_key_;
};
} // namespace studio
