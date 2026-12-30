#pragma once

#include "modules/task/ui/image/image_viewport_transform.h"
#include "modules/task/ui/annotation/tools/annotation_tool_interaction.h"
#include "modules/task/ui/results/result_inspection.h"

#include <QImage>
#include <QPointer>
#include <QWidget>

namespace studio {
struct PreviewLayers;

// Read-only image and prediction display. It owns no annotation target or edit history.
class ImageResultCanvas final : public QWidget {
public:
    explicit ImageResultCanvas(QWidget* parent = nullptr);
    bool load(const QString& image_path, QString* error);
    void clear();
    void set_prediction(PreviewLayers layers);
    void set_prediction_overlay(const QImage& image);
    void set_annotation_visible(bool visible) { annotation_visible_ = visible; update(); }
    void set_annotation_overlay(const QImage& image) { annotation_overlay_ = image; update(); }
    void set_annotation_boxes(QVector<ResultPresentationItem> items);
    void set_result_items(QVector<ResultPresentationItem> items, const QSize& source_size);
    bool has_prediction_overlay() const { return !prediction_overlay_.isNull() || !result_items_.isEmpty(); }
    void set_prediction_visible(bool visible);
    void set_heatmap_visible(bool visible) { heatmap_visible_ = visible; update(); }
    void set_annotation_text(const QString& text) { annotation_text_ = text; update(); }
    void set_overlay_opacity(double opacity) { overlay_opacity_ = opacity; update(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    QRectF image_rect() const;
    QImage image_;
    QImage prediction_overlay_;
    QImage heatmap_;
    bool heatmap_visible_ = false;
    QString annotation_text_;
    QString status_;
    QString score_;
    QColor status_color_;
    QVector<ResultPresentationItem> result_items_;
    QPointer<QMenu> result_popup_;
    ImageViewportTransform viewport_;
    bool prediction_visible_ = true;
    bool annotation_visible_ = true;
    QImage annotation_overlay_;
    QVector<ResultPresentationItem> annotation_boxes_;
    double overlay_opacity_ = 0.42;
    ImagePanInteraction pan_;
};

} // namespace studio
