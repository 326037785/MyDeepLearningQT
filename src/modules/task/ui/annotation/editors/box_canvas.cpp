#include "modules/task/ui/annotation/editors/box_canvas.h"
#include "modules/task/presentation/box_geometry.h"

namespace studio {

DetectionCanvas::DetectionCanvas(QWidget* parent) : QWidget(parent)
{
    setObjectName("odAnnotationCanvas");
    setMinimumSize(280, 220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    set_tool(AnnotationTool::Rectangle);
}

void DetectionCanvas::load(QImage image, const std::vector<Box>& boxes)
{
    history.clear();
    boxes_ = boxes;
    image_ = std::move(image);
    cancel_edit();
    fit();
}

void DetectionCanvas::cancel_edit()
{
    gesture_.reset();
    transform_.reset();
    pan_.end();
    selected_ = -1;
    edit_mode_ = false;
    update_cursor();
    update();
    selection_changed();
}

void DetectionCanvas::set_tool(AnnotationTool tool)
{
    gesture_.set_tool(tool);
    cancel_edit();
}

void DetectionCanvas::set_layers(bool annotations, bool predictions)
{
    show_annotations_ = annotations;
    show_predictions_ = predictions;
    if (!annotations) {
        cancel_edit();
    }
    if (!predictions && result_popup_) {
        result_popup_->close();
    }
    update();
}

void DetectionCanvas::set_classes(const std::vector<AnnotationClass>& classes)
{
    if (result_popup_) {
        result_popup_->close();
    }
    classes_ = classes;
    if (!selected_box()) {
        cancel_edit();
    }
    update_cursor();
    update();
}

void DetectionCanvas::set_prediction(QSize source_size, QVector<Prediction> predictions) {
    if (result_popup_) {
        result_popup_->close();
    }
    predictions_ = image_.size() == source_size ? std::move(predictions) : QVector<Prediction>{};
    update();
}

bool DetectionCanvas::prediction_visible(const Prediction& prediction) const {
    const auto found = std::find_if(classes_.begin(), classes_.end(), [&prediction](const AnnotationClass& value) {
        return QString::fromStdString(value.name) == prediction.name;
    });
    return found == classes_.end() || found->visible;
}

void DetectionCanvas::fit()
{
    viewport_.reset();
    update();
    zoom_changed();
}

void DetectionCanvas::zoom_at(const QPointF& anchor, double factor)
{
    const QRect viewport = ImageViewportTransform::fit_viewport(size());
    if (viewport_.zoom_at(anchor - QPointF(viewport.topLeft()), factor, image_.size(), viewport.size())) {
        zoom_changed();
        update();
    }
}

const std::vector<Box>& DetectionCanvas::boxes() const
{ return boxes_; }

bool DetectionCanvas::has_image() const
{ return !image_.isNull(); }

int DetectionCanvas::zoom_percent() const
{ return qRound(viewport_.zoom() * 100); }

bool DetectionCanvas::selected_box() const
{
    return show_annotations_ && selected_ >= 0 && selected_ < static_cast<int>(boxes_.size()) &&
        visible(boxes_[static_cast<size_t>(selected_)].class_label);
}

void DetectionCanvas::remove_selected()
{
    if (selected_box()) {
        const int index = selected_;
        const Box before = boxes_[static_cast<size_t>(index)];
        cancel_edit();
        history.push(new DetectionBoxEdit(boxes_, index, before, std::nullopt));
    }
}

void DetectionCanvas::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    if (image_.isNull()) {
        painter.setPen(QColor("#B8C8C6"));
        painter.drawText(rect(), Qt::AlignCenter, empty_text);
        return;
    }
    const QRectF target = image_rect();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(target, image_);
    painter.setClipRect(target.intersected(rect()));
    painter.setRenderHint(QPainter::Antialiasing);
    if (show_predictions_) {
        for (const auto& prediction : predictions_) {
            if (prediction_visible(prediction)) {
                paint_labeled_box(painter, to_widget(prediction.item.outline), image_rect().intersected(rect()),
                                  prediction.name, prediction.score, prediction.item.color, true);
            }
        }
    }
    if (show_annotations_) {
        for (int index = 0; index < static_cast<int>(boxes_.size()); ++index) {
            const Box& box = boxes_[static_cast<size_t>(index)];
            const bool selected = index == selected_;
            const QRectF outline = selected && transform_.dragging()
                ? edited_rect() : detection_box_rect(box);
            paint_box(painter, box, outline, selected);
        }
        if (edit_mode_ && selected_box()) {
            painter.setClipRect(rect());
            SelectionTransformInteraction::paint_controls(painter, edit_frame(), false);
        }
        if (gesture_.painting() || !draft_.isEmpty()) {
            painter.setClipRect(rect());
            const QRectF preview = gesture_.painting() && gesture_.shape_started() && gesture_.has_hover_point()
                ? QRectF(QRect(gesture_.shape_start(), gesture_.hover_point()).normalized()) : draft_;
            painter.setPen(QPen(Qt::white, 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(to_widget(preview));
        }
    }
}

void DetectionCanvas::mousePressEvent(QMouseEvent* event)
{
    if (image_.isNull()) {
        return;
    }
    setFocus(Qt::MouseFocusReason);
    const QPointF point = event->localPos();
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton) {
        pan_.begin(point);
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const Handle handle = handle_at(point);
    if (handle != Handle::None) {
        transform_.begin_drag(handle, to_source(point));
        update_cursor();
        return;
    }
    edit_mode_ = false;
    selected_ = gesture_.tool() == AnnotationTool::Rectangle ? -1 : box_at(point);
    if (can_draw()) {
        gesture_.press(source_pixel(point));
    }
    selection_changed();
    update_cursor();
    update();
}

void DetectionCanvas::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const int hit = box_at(event->localPos());
    if (hit < 0) {
        if (show_predictions_ && image_rect().contains(event->localPos())) {
            const QPointF source = to_source(event->localPos());
            const auto prediction = std::find_if(predictions_.rbegin(), predictions_.rend(),
                [this, &source](const Prediction& box) {
                    return prediction_visible(box) && box.item.outline.contains(source);
                });
            if (prediction != predictions_.rend()) {
                gesture_.reset();
                if (result_popup_) {
                    result_popup_->close();
                }
                result_popup_ = show_result_properties(this, event->globalPos(),
                    prediction->item);
            }
        }
        return;
    }
    gesture_.reset();
    transform_.reset();
    selected_ = hit;
    edit_mode_ = true;
    selection_changed();
    update_cursor();
    update();
}

void DetectionCanvas::mouseMoveEvent(QMouseEvent* event)
{
    const QPointF point = event->localPos();
    if (pan_.active()) {
        viewport_.pan_by(pan_.move(point));
    } else if (transform_.dragging() && selected_box()) {
        transform_.update_box_drag(detection_box_rect(boxes_[static_cast<size_t>(selected_)]), to_source(point), image_.size());
    } else if (gesture_.painting()) {
        gesture_.move(source_pixel(point));
    } else {
        if (edit_mode_) { update_cursor(); }
        return;
    }
    update();
}

void DetectionCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (pan_.active() && (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton)) {
        pan_.end();
        update_cursor();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (transform_.dragging() && selected_box()) {
        const int index = selected_;
        const Box before = boxes_[static_cast<size_t>(index)];
        transform_.update_box_drag(detection_box_rect(before), to_source(event->localPos()), image_.size());
        const QRectF edited = edited_rect();
        transform_.reset();
        if (edited != detection_box_rect(before)) {
            Box after = before;
            after.box.x_center = edited.center().x();
            after.box.y_center = edited.center().y();
            after.box.width = edited.width();
            after.box.height = edited.height();
            history.push(new DetectionBoxEdit(boxes_, index, before, after));
        }
        update_cursor();
    } else if (gesture_.painting()) {
        gesture_.move(source_pixel(event->localPos()));
        const AnnotationGesture completed = gesture_.release();
        const QRect clipped = completed.rect.intersected(image_.rect());
        if (completed.kind == AnnotationGesture::Kind::Rectangle &&
            clipped.width() > 1 && clipped.height() > 1 &&
            QLineF(to_widget(completed.rect).topLeft(), to_widget(completed.rect).bottomRight()).length()
                >= QApplication::startDragDistance()) {
            finish_box(clipped);
        }
    }
    update();
}

void DetectionCanvas::wheelEvent(QWheelEvent* event)
{
    zoom_at(event->position(), std::pow(1.2, event->angleDelta().y() / 120.0));
    event->accept();
}

QRectF DetectionCanvas::image_rect() const
{
    const QRect viewport = ImageViewportTransform::fit_viewport(size());
    return viewport_.target_rect(image_.size(), viewport.size()).translated(viewport.topLeft());
}

QPointF DetectionCanvas::to_source(const QPointF& point) const
{
    const QRect viewport = ImageViewportTransform::fit_viewport(size());
    return viewport_.map_to_image_unclamped(
        point - QPointF(viewport.topLeft()), image_.size(), viewport.size());
}

QRectF DetectionCanvas::to_widget(const QRectF& box) const
{
    const QRectF target = image_rect();
    const double sx = target.width() / image_.width();
    const double sy = target.height() / image_.height();
    return {target.x() + box.x() * sx, target.y() + box.y() * sy,
            box.width() * sx, box.height() * sy};
}

QPoint DetectionCanvas::source_pixel(const QPointF& point) const
{
    const QPointF source = to_source(point);
    return {static_cast<int>(std::floor(source.x())),
            static_cast<int>(std::floor(source.y()))};
}

QRectF DetectionCanvas::edited_rect() const
{
    return transform_.matrix().mapRect(detection_box_rect(boxes_[static_cast<size_t>(selected_)]));
}

QPolygonF DetectionCanvas::edit_frame() const
{
    const QRectF box = to_widget(edited_rect());
    QPolygonF frame;
    frame << box.topLeft() << box.topRight() << box.bottomRight() << box.bottomLeft();
    return frame;
}

DetectionCanvas::Handle DetectionCanvas::handle_at(const QPointF& point) const
{
    if (!edit_mode_ || !selected_box()) { return Handle::None; }
    return SelectionTransformInteraction::handle_at(point, edit_frame(), box_at(point) == selected_, false);
}

bool DetectionCanvas::can_draw() const
{
    return show_annotations_ && gesture_.tool() == AnnotationTool::Rectangle;
}

void DetectionCanvas::update_cursor()
{
    const Handle handle = transform_.dragging() ? transform_.active_handle() : handle_at(mapFromGlobal(QCursor::pos()));
    switch (handle) {
    case Handle::TopLeft:
    case Handle::BottomRight: setCursor(Qt::SizeFDiagCursor); break;
    case Handle::TopRight:
    case Handle::BottomLeft: setCursor(Qt::SizeBDiagCursor); break;
    case Handle::Left:
    case Handle::Right: setCursor(Qt::SizeHorCursor); break;
    case Handle::Top:
    case Handle::Bottom: setCursor(Qt::SizeVerCursor); break;
    case Handle::Body: setCursor(transform_.dragging() ? Qt::ClosedHandCursor : Qt::SizeAllCursor); break;
    default: setCursor(can_draw() ? Qt::CrossCursor : Qt::ArrowCursor); break;
    }
}

const AnnotationClass* DetectionCanvas::find_class(int label) const
{
    return label >= 0 && static_cast<size_t>(label) < classes_.size() ? &classes_[label] : nullptr;
}

bool DetectionCanvas::visible(int label) const
{
    const AnnotationClass* value = find_class(label);
    return value && value->visible;
}

int DetectionCanvas::box_at(const QPointF& point) const
{
    if (!show_annotations_ || !image_rect().contains(point)) {
        return -1;
    }
    const QPointF source = to_source(point);
    for (int index = static_cast<int>(boxes_.size()) - 1; index >= 0; --index) {
        const Box& box = boxes_[static_cast<size_t>(index)];
        if (visible(box.class_label) && detection_box_rect(box).contains(source)) {
            return index;
        }
    }
    return -1;
}

void DetectionCanvas::paint_box(QPainter& painter, const Box& box, const QRectF& outline,
                                bool selected) const
{
    const auto* value = find_class(box.class_label);
    if (value && !value->visible) {
        return;
    }
    const QString name = value ? QString::fromStdString(value->name) : QString{};
    const QColor configured = value ? QColor(QString::fromStdString(value->color)) : QColor();
    const QColor color = configured.isValid() ? configured : QColor("#458BF0");
    paint_labeled_box(painter, to_widget(outline), image_rect().intersected(rect()),
                      name, {}, color, false, selected);
}

void DetectionCanvas::finish_box(const QRect& rect)
{
    const QRect clipped = rect.intersected(image_.rect());
    if (clipped.isEmpty()) {
        return;
    }
    draft_ = clipped;
    update();
    const int class_label = request_class ? request_class() : -1;
    draft_ = {};
    if (class_label >= 0) {
        const QPointF center = QRectF(clipped).center();
        Box box{class_label,
                {0.0, center.x(), center.y(), double(clipped.width()), double(clipped.height())}, std::nullopt};
        history.push(new DetectionBoxEdit(boxes_, static_cast<int>(boxes_.size()), std::nullopt, box));
    }
}

} // namespace studio
