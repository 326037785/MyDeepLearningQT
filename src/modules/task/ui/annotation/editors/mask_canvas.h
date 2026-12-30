#pragma once

#include "modules/task/ui/image/image_viewport_transform.h"
#include "modules/task/ui/annotation/tools/annotation_tool_interaction.h"
#include "modules/task/ui/annotation/editors/annotation_region_edit_service.h"
#include "modules/task/ui/results/result_inspection.h"
#include <common/geometry/interval.h>

#include <QColor>
#include <QImage>
#include <QHash>
#include <QPoint>
#include <QPointer>
#include <QPolygonF>
#include <QSet>
#include <QStringList>
#include <QTransform>
#include <QWidget>

#include <functional>
#include <optional>
#include <vector>

class QCheckBox;
class QKeyEvent;
class QLabel;
class QResizeEvent;
class QSlider;
class QSplitter;
class QTableWidget;
class QTabWidget;
class QToolButton;
class QUndoStack;
class QPainter;

namespace studio {

class MaskCanvas final : public QWidget {
public:
    explicit MaskCanvas(QWidget* parent = nullptr);

    bool load(const QString& image_path, const QString& mask_path, QString* error);
    bool load_images(const QImage& image, const QImage& mask, QString* error);
    bool edit_threshold(const QRect& roi, const QImage& image, int& low, int& high,
                        bool& outside, bool& remember);
    void edit_grabcut(const QRect& roi, const QImage& image);
    QRectF image_target() const;
    QPoint image_point(const QPoint& widget_point) const;
    const QImage& mask_image() const { return mask_; }
    const QImage& source_image() const { return image_; }
    QImage annotation_overlay() const { return overlay_visible_ ? overlay_ : QImage{}; }
    void mark_saved();
    void clear();
    bool save(const QString& mask_path, QString* error);
    void set_brush_size(int size) { interaction_.set_brush_size(size); update(); }
    void set_class_value(int value) { class_value_ = value; update(); }
    void set_class_display(const QHash<int, QColor>& colors, const QSet<int>& hidden);
    void set_editing_enabled(bool enabled) { editing_enabled_ = enabled; update_tool_cursor(); update(); }
    void remap_class_labels(const std::vector<int>& labels);
    void set_eraser(bool eraser) { set_tool(eraser ? AnnotationTool::Eraser : AnnotationTool::Brush); }
    void set_tool(AnnotationTool tool);
    void set_overlay_visible(bool visible) {
        overlay_visible_ = visible;
        if (!visible) {
            clear_transform_edit();
        } else if (result_popup_) {
            result_popup_->close();
        }
        update();
    }
    void set_mask_visible(bool visible) { mask_visible_ = visible; update(); }
    void set_prediction_visible(bool visible) {
        prediction_visible_ = visible;
        if (!visible && result_popup_) {
            result_popup_->close();
        }
        update();
    }
    void set_heatmap_visible(bool visible) { heatmap_visible_ = visible; update(); }
    void set_overlay_opacity(double opacity) { overlay_opacity_ = opacity; update(); }
    void set_prediction_overlay(const QImage& image,
                                const QVector<ResultPresentationItem>& items = {});
    void set_heatmap_overlay(const QImage& image);
    void set_mask_overlay(const QImage& image);
    bool has_prediction_overlay() const { return !prediction_overlay_.isNull(); }
    bool has_heatmap_overlay() const { return !heatmap_overlay_.isNull(); }
    bool has_mask_overlay() const { return !mask_overlay_.isNull(); }
    void undo();
    void redo();
    bool can_undo() const;
    bool can_redo() const;
    bool is_dirty() const { return mask_ != saved_mask_; }
    void apply_mask(const QImage& mask, bool dirty);
    void apply_ellipse(const QRect& roi);
    void apply_threshold_roi(const QRect& roi,
                             const std::vector<jocelin::geo::Interval>& intervals,
                             bool keep_outside_range);
    void apply_grabcut_roi(const QRect& roi, const QImage& foreground);
    int zoom_percent() const;
    void zoom_by(double factor);
    void reset_view();

    std::function<void(bool)> dirty_changed;
    std::function<void(int)> class_picked;
    std::function<int()> choose_class;
    std::function<void(int)> zoom_changed;
    std::function<void(bool, bool)> undo_state_changed;
    std::function<void(bool)> polygon_active_changed;
    std::function<void(const QRect&, const QImage&)> threshold_roi_selected;
    std::function<void(const QRect&, const QImage&)> grabcut_roi_selected;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    using TransformHandle = SelectionTransformInteraction::Handle;

    QPoint annotation_point(const QPoint& widget_point) const;
    QPointF image_position(const QPointF& widget_point) const;
    QPointF widget_position(const QPointF& image_point) const;
    int resolve_class() const;
    void update_tool_cursor();
    QRectF brush_cursor_rect() const;
    void paint_at(const QPoint& point);
    void paint_segment(const QPoint& from, const QPoint& to);
    void fill_at(const QPoint& point);
    bool begin_transform_edit(const QPoint& point);
    void clear_transform_edit();
    void begin_transform_drag(TransformHandle handle, const QPointF& point);
    void update_transform_drag(const QPointF& point);
    void finish_transform_drag();
    TransformHandle transform_handle_at(const QPointF& widget_point) const;
    bool transform_region_contains(const QPointF& image_point) const;
    QPolygonF transform_frame() const;
    void paint_transform_controls(QPainter& painter) const;
    void finish_edit(const QImage& before);
    void finish_polygon();
    void cancel_polygon();
    void rebuild_overlay();

    QImage image_;
    QImage mask_;
    QImage saved_mask_;
    QImage overlay_;
    QImage prediction_overlay_;
    QVector<ResultPresentationItem> result_items_;
    QPointer<QMenu> result_popup_;
    QImage heatmap_overlay_;
    QImage mask_overlay_;
    QImage stroke_before_;
    QImage stroke_preview_;

    ImageViewportTransform viewport_;
    bool editing_enabled_ = true;
    ImagePanInteraction pan_;
    int class_value_ = 0;
    std::optional<QPoint> brush_cursor_position_;
    AnnotationToolInteraction interaction_;
    SelectionTransformInteraction transform_;
    std::optional<LabelRegionSelection> transform_region_;
    QImage transform_base_mask_;
    QImage transform_drag_before_;
    bool overlay_visible_ = true;
    bool mask_visible_ = true;
    bool prediction_visible_ = true;
    bool heatmap_visible_ = false;
    double overlay_opacity_;
    QUndoStack* undo_stack_ = nullptr;
    QHash<int, QColor> class_colors_;
    QSet<int> hidden_class_values_;
};

} // namespace studio
