#pragma once

#include "modules/task/ui/image/image_viewport_transform.h"
#include <common/geometry/annular.h>
#include <QImage>
#include <QMouseEvent>
#include <QMenu>
#include <QKeyEvent>
#include <QPainter>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <functional>

namespace studio {

class RoiCanvas final : public QWidget {
public:
    RoiCanvas(QWidget* parent, std::function<QRectF()> target)
        : QWidget(parent), target_(std::move(target)) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setMouseTracking(true);
        setFocusPolicy(Qt::ClickFocus);
        setObjectName("roiCanvas");
        setGeometry(parent->rect());
        parent->installEventFilter(this);
    }

    void reset(QSize size, QRect rect, bool editing, QImage alternate = {}) {
        image_size_ = size;
        alternate_ = std::move(alternate);
        annular_ = false;
        draft_ = rect;
        original_ = rect;
        annulus_ = {};
        original_annulus_ = {};
        dragging_ = false;
        setAttribute(Qt::WA_TransparentForMouseEvents, !editing);
        setCursor(editing ? Qt::CrossCursor : Qt::ArrowCursor);
        update();
    }

    void reset_annulus(QSize size, jocelin::geo::Annulus annulus, bool editing, QImage alternate = {}) {
        image_size_ = size;
        alternate_ = std::move(alternate);
        annular_ = true;
        annulus_ = annulus;
        original_annulus_ = annulus;
        draft_ = {};
        original_ = {};
        dragging_ = false;
        setAttribute(Qt::WA_TransparentForMouseEvents, !editing);
        setCursor(editing ? Qt::CrossCursor : Qt::ArrowCursor);
        update();
    }

    bool is_annular() const { return annular_; }
    QRect draft() const { return annular_ ? QRect{} : draft_; }
    QRect effective() const {
        if (annular_) {
            return {};
        }
        return draft_.intersected(QRect(QPoint(), image_size_));
    }
    jocelin::geo::Annulus draft_annulus() const {
        return annular_ ? annulus_ : jocelin::geo::Annulus{};
    }
    jocelin::geo::Annulus effective_annulus() const {
        if (!annular_ || image_size_.isEmpty() ||
            !annulus_.fits(image_size_.width(), image_size_.height())) {
            return {};
        }
        return annulus_;
    }

    std::function<void()> changed;

    std::function<bool()> select_border;
    std::function<void()> confirm;
    std::function<void()> delete_selected;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched != parentWidget()) { return false; }
        if (event->type() == QEvent::Resize) {
            setGeometry(parentWidget()->rect());
        }
        // Only the outline is selectable outside ROI mode. Leave the interior
        // available for panning, selecting boxes and drawing annotations.
        if (!isVisible() || !testAttribute(Qt::WA_TransparentForMouseEvents) ||
            !has_shape() || event->type() != QEvent::MouseButtonPress) {
            return false;
        }
        auto* press = static_cast<QMouseEvent*>(event);
        if (press->button() != Qt::LeftButton && press->button() != Qt::RightButton) {
            return false;
        }
        const int mode = hit(press->localPos());
        return mode != Draw && mode != Move && select_border();
    }

    void keyPressEvent(QKeyEvent* event) override {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
            !(event->modifiers() & ~Qt::KeypadModifier)) {
            if (!dragging_ && !event->isAutoRepeat() && confirm) { confirm(); }
            return;
        }
        if (event->key() == Qt::Key_Delete && !event->isAutoRepeat()) {
            delete_selected();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent* event) override {
        event->accept();
        if (!has_shape() || hit(event->pos()) == Draw) { return; }
        QMenu menu(this);
        QAction* remove = menu.addAction(tr("Delete ROI"));
        if (menu.exec(event->globalPos()) == remove) { delete_selected(); }
    }

    void paintEvent(QPaintEvent*) override {
        if (image_size_.isEmpty()) { return; }
        QPainter painter(this);
        if (!alternate_.isNull()) {
            painter.fillRect(rect(), QColor("#18292D"));
            painter.drawImage(target(), alternate_);
        }
        if (annular_) {
            if (annulus_.outer_radius <= 0.0) {
                return;
            }
            const QTransform mapping = transform();
            const QPointF center = mapping.map(QPointF(annulus_.cx + 0.5, annulus_.cy + 0.5));
            const double sx = mapping.m11();
            const double sy = mapping.m22();
            const bool valid = effective_annulus().valid();
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(QPen(QColor(valid ? "#28e4cc" : "#B8C8C6"), 2,
                                valid ? Qt::SolidLine : Qt::DashLine));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(center, annulus_.outer_radius * sx, annulus_.outer_radius * sy);
            if (annulus_.inner_radius > 0.0) {
                painter.drawEllipse(center, annulus_.inner_radius * sx, annulus_.inner_radius * sy);
            }
            if (!valid || testAttribute(Qt::WA_TransparentForMouseEvents)) { return; }
            painter.setRenderHint(QPainter::Antialiasing, false);
            painter.setBrush(Qt::white);
            auto handle = [&painter](const QPointF& point) {
                painter.drawRect(QRectF(point.x() - 3, point.y() - 3, 6, 6));
            };
            handle(center);
            handle(center + QPointF(annulus_.outer_radius * sx, 0));
            if (annulus_.inner_radius > 0.0) {
                handle(center + QPointF(annulus_.inner_radius * sx, 0));
            }
            return;
        }
        if (draft_.isEmpty()) {
            return;
        }
        const QRectF box = transform().mapRect(QRectF(draft_));
        if (draft_ != effective()) {
            painter.setPen(QPen(Qt::white, 1, Qt::DashLine));
            painter.drawRect(box);
        }
        painter.setPen(QPen(QColor("#28e4cc"), 2));
        painter.drawRect(transform().mapRect(QRectF(effective())));
        if (testAttribute(Qt::WA_TransparentForMouseEvents)) { return; }
        painter.setBrush(Qt::white);
        for (double x : {box.left(), box.center().x(), box.right()}) {
            for (double y : {box.top(), box.center().y(), box.bottom()}) {
                if (QPointF(x, y) != box.center()) {
                    painter.drawRect(QRectF(x - 3, y - 3, 6, 6));
                }
            }
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) {
            return;
        }
        dragging_ = true;
        mode_ = hit(event->localPos());
        if (annular_) {
            start_ = image_pixel(event);
            original_annulus_ = annulus_;
            if (mode_ == Draw) {
                start_.setX(std::clamp(start_.x(), 0, std::max(0, image_size_.width() - 1)));
                start_.setY(std::clamp(start_.y(), 0, std::max(0, image_size_.height() - 1)));
                annulus_ = {};
                annulus_.cx = start_.x();
                annulus_.cy = start_.y();
            }
        } else {
            start_ = pixel(event);
            original_ = draft_;
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (!dragging_) {
            if (annular_) {
                const int mode = hit(event->localPos());
                setCursor(mode == Draw ? Qt::CrossCursor :
                    mode == Move ? Qt::SizeAllCursor : Qt::SizeHorCursor);
                return;
            }
            const int mode = hit(event->localPos());
            setCursor(mode == Move ? Qt::SizeAllCursor : mode == Draw ? Qt::CrossCursor :
                mode == Left || mode == Right ? Qt::SizeHorCursor :
                mode == Top || mode == Bottom ? Qt::SizeVerCursor :
                mode == (Left | Top) || mode == (Right | Bottom) ?
                Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
            return;
        }
        const QPoint point = annular_ ? image_pixel(event) : pixel(event);
        if (annular_) {
            const jocelin::geo::Annulus previous = annulus_;
            update_annulus(point);
            if (previous.cx == annulus_.cx && previous.cy == annulus_.cy &&
                previous.inner_radius == annulus_.inner_radius &&
                previous.outer_radius == annulus_.outer_radius) {
                return;
            }
            changed();
            update();
            return;
        }
        const QPoint delta = point - start_;
        if (mode_ == Move) {
            draft_ = original_.translated(delta);
        } else {
            QRectF box(original_);
            if (mode_ == Draw) {
                box = QRectF(start_, point);
            }
            if (mode_ & Left) { box.setLeft(box.left() + delta.x()); }
            if (mode_ & Right) { box.setRight(box.right() + delta.x()); }
            if (mode_ & Top) { box.setTop(box.top() + delta.y()); }
            if (mode_ & Bottom) { box.setBottom(box.bottom() + delta.y()); }
            draft_ = box.normalized().toRect();
        }
        changed();
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (dragging_ && event->button() == Qt::LeftButton) {
            mouseMoveEvent(event);
            dragging_ = false;
            if (annular_) {
                if (!effective_annulus().valid()) {
                    annulus_ = original_annulus_;
                    changed();
                    update();
                }
            } else if (draft_.isEmpty()) {
                draft_ = original_;
                changed();
                update();
            }
        }
    }

private:
    enum Mode { Draw = 0, Left = 1, Right = 2, Top = 4, Bottom = 8, Move = 16, Inner = 32, Outer = 64 };

    bool has_shape() const {
        return annular_ ? annulus_.valid() : !draft_.isEmpty();
    }

    double max_outer_radius(double cx, double cy) const {
        return std::min({cx + 0.5, image_size_.width() - 0.5 - cx,
                         cy + 0.5, image_size_.height() - 0.5 - cy});
    }

    void update_annulus(const QPoint& point) {
        if (mode_ == Move) {
            const double outer = original_annulus_.outer_radius;
            const double dx = point.x() - start_.x();
            const double dy = point.y() - start_.y();
            annulus_ = original_annulus_;
            annulus_.cx = std::clamp(original_annulus_.cx + dx,
                                     outer - 0.5, image_size_.width() - 0.5 - outer);
            annulus_.cy = std::clamp(original_annulus_.cy + dy,
                                     outer - 0.5, image_size_.height() - 0.5 - outer);
        } else if (mode_ == Inner) {
            const double start_distance = std::hypot(start_.x() - original_annulus_.cx,
                                                     start_.y() - original_annulus_.cy);
            const double distance = std::hypot(point.x() - original_annulus_.cx,
                                               point.y() - original_annulus_.cy);
            const double maximum = std::max(0.5, original_annulus_.outer_radius - 0.5);
            annulus_ = original_annulus_;
            annulus_.inner_radius = std::clamp(
                original_annulus_.inner_radius + std::round(distance - start_distance),
                0.5, maximum);
        } else if (mode_ == Outer) {
            const double start_distance = std::hypot(start_.x() - original_annulus_.cx,
                                                     start_.y() - original_annulus_.cy);
            const double distance = std::hypot(point.x() - original_annulus_.cx,
                                               point.y() - original_annulus_.cy);
            const double maximum = max_outer_radius(original_annulus_.cx, original_annulus_.cy);
            const double minimum = original_annulus_.inner_radius + 0.5;
            annulus_ = original_annulus_;
            if (maximum > minimum) {
                annulus_.outer_radius = std::clamp(
                    original_annulus_.outer_radius + std::round(distance - start_distance),
                    minimum, maximum);
            }
        } else {
            const double distance = std::hypot(point.x() - start_.x(), point.y() - start_.y());
            const double maximum = std::max(0.0, max_outer_radius(start_.x(), start_.y()));
            annulus_ = {};
            annulus_.cx = start_.x();
            annulus_.cy = start_.y();
            annulus_.outer_radius = std::clamp(std::round(distance), 0.0, maximum);
            annulus_.inner_radius = std::max(1.0, std::round(annulus_.outer_radius / 2.0));
            if (annulus_.inner_radius >= annulus_.outer_radius) {
                annulus_.inner_radius = 0.0;
            }
        }
    }

    QRectF target() const {
        if (alternate_.isNull()) { return target_(); }
        const QRect viewport = ImageViewportTransform::fit_viewport(size());
        return ImageViewportTransform().target_rect(image_size_, viewport.size())
            .translated(viewport.topLeft());
    }
    QTransform transform() const {
        const QRectF bounds = target();
        QTransform mapping;
        mapping.translate(bounds.x(), bounds.y());
        mapping.scale(bounds.width() / image_size_.width(), bounds.height() / image_size_.height());
        return mapping;
    }
    QPoint pixel(QMouseEvent* event) const {
        // Map pixel edges without clamping. Apply All needs the original extent.
        return transform().inverted().map(event->localPos()).toPoint();
    }
    QPoint image_pixel(QMouseEvent* event) const {
        const QPointF point = transform().inverted().map(event->localPos());
        return {static_cast<int>(std::floor(point.x())),
                static_cast<int>(std::floor(point.y()))};
    }
    int hit(QPointF point) const {
        if (annular_) {
            const QRectF area = target();
            if (!annulus_.valid() || image_size_.isEmpty() || area.isEmpty()) {
                return Draw;
            }
            const QPointF image = transform().inverted().map(point) - QPointF(0.5, 0.5);
            const double distance = std::hypot(image.x() - annulus_.cx, image.y() - annulus_.cy);
            const double scale = std::min(transform().m11(), transform().m22());
            const double tolerance = 6.0 / std::max(0.0001, scale);
            const double outer = std::abs(distance - annulus_.outer_radius);
            const double inner = std::abs(distance - annulus_.inner_radius);
            if (std::min(inner, outer) <= tolerance && distance > inner) {
                return inner < outer ? Inner : Outer;
            }
            return distance < annulus_.outer_radius ? Move : Draw;
        }
        const QRectF box = transform().mapRect(QRectF(draft_));
        if (box.isEmpty() || !box.adjusted(-6, -6, 6, 6).contains(point)) {
            return Draw;
        }
        const double dx = qAbs(point.x() - box.center().x());
        const double dy = qAbs(point.y() - box.center().y());
        int mode = Draw;
        if (dx >= box.width() * .25 && dx >= box.width() / 2 - 6) {
            mode |= point.x() < box.center().x() ? Left : Right;
        }
        if (dy >= box.height() * .25 && dy >= box.height() / 2 - 6) {
            mode |= point.y() < box.center().y() ? Top : Bottom;
        }
        return mode == Draw ? Move : mode;
    }

    std::function<QRectF()> target_;
    QSize image_size_;
    QImage alternate_;
    QRect draft_;
    QRect original_;
    jocelin::geo::Annulus annulus_{};
    jocelin::geo::Annulus original_annulus_{};
    bool annular_ = false;
    QPoint start_;
    int mode_ = Draw;
    bool dragging_ = false;
};

} // namespace studio
