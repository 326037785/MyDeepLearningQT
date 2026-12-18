#pragma once

#include "modules/task/ui/image/image_viewport_transform.h"
#include <QImage>
#include <QMouseEvent>
#include <QMenu>
#include <QKeyEvent>
#include <QPainter>
#include <QWidget>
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
        draft_ = rect;
        dragging_ = false;
        setAttribute(Qt::WA_TransparentForMouseEvents, !editing);
        setCursor(editing ? Qt::CrossCursor : Qt::ArrowCursor);
        update();
    }

    QRect draft() const { return draft_; }
    QRect effective() const { return draft_.intersected(QRect(QPoint(), image_size_)); }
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
            draft_.isEmpty() || event->type() != QEvent::MouseButtonPress) {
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
        if (draft_.isEmpty() || hit(event->pos()) == Draw) { return; }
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
        if (event->button() == Qt::LeftButton) {
            dragging_ = true;
            start_ = pixel(event);
            original_ = draft_;
            mode_ = hit(event->localPos());
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (!dragging_) {
            const int mode = hit(event->localPos());
            setCursor(mode == Move ? Qt::SizeAllCursor : mode == Draw ? Qt::CrossCursor :
                mode == Left || mode == Right ? Qt::SizeHorCursor :
                mode == Top || mode == Bottom ? Qt::SizeVerCursor :
                mode == (Left | Top) || mode == (Right | Bottom) ?
                Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
            return;
        }
        const QPoint point = pixel(event);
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
            if (draft_.isEmpty()) {
                draft_ = original_;
                changed();
                update();
            }
        }
    }

private:
    enum Mode { Draw = 0, Left = 1, Right = 2, Top = 4, Bottom = 8, Move = 16 };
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
    int hit(QPointF point) const {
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
    QPoint start_;
    int mode_ = Draw;
    bool dragging_ = false;
};

} // namespace studio
