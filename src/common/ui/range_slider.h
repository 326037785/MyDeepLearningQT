#pragma once
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QWidget>
#include <functional>

namespace studio {
class RangeSlider final : public QWidget {
public:
    explicit RangeSlider(QWidget* parent, int steps = 255) : QWidget(parent), max_position(qMax(1, steps)) {
        setHandleSize(8, 14);
        QPalette colors = palette();
        colors.setColor(QPalette::Highlight, QColor("#008F78"));
        colors.setColor(QPalette::Mid, QColor("#E4ECEA"));
        colors.setColor(QPalette::Base, QColor("#FFFFFF"));
        colors.setColor(QPalette::Text, QColor("#173F46"));
        setPalette(colors);
        setMinimumWidth(96);
        setFocusPolicy(Qt::StrongFocus);
    }

    void setRangeValues(double low, double high) {
        low_ = qBound(0, qRound(low * max_position), max_position);
        high_ = qBound(low_, qRound(high * max_position), max_position);
        update();
    }
    bool lowActive() const { return low_active_; }
    // Geometry is in logical pixels; painting and hit testing share the track.
    void setHandleSize(int radius, int hit_radius) {
        handle_radius_ = qMax(1, radius);
        hit_radius_ = qMax(handle_radius_, hit_radius);
        setFixedHeight(qMax(24, 2 * (hit_radius_ + 2)));
        update();
    }
    double low() const { return double(low_) / max_position; }
    double high() const { return double(high_) / max_position; }
    std::function<void()> range_changed;
    std::function<void()> active_handle_changed;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const int y = height() / 2;
        const int left = position(low_);
        const int right = position(high_);
        const QColor accent = palette().color(QPalette::Highlight);
        painter.setPen(QPen(palette().color(QPalette::Mid), 3, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(position(0), y, position(max_position), y);
        painter.setPen(QPen(accent, 3, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(left, y, right, y);

        painter.setBrush(palette().color(QPalette::Base));
        painter.setPen(QPen(palette().color(QPalette::Text), 1));
        painter.drawEllipse(QPoint(left, y), handle_radius_, handle_radius_);
        painter.drawEllipse(QPoint(right, y), handle_radius_, handle_radius_);
        if (hasFocus()) {
            painter.setPen(QPen(accent, 2));
            painter.drawEllipse(QPoint(low_active_ ? left : right, y), handle_radius_, handle_radius_);
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) {
            return;
        }
        const int x = event->pos().x();
        const int left = position(low_);
        const int right = position(high_);
        set_low_active(left == right ? x <= left : qAbs(x - left) <= qAbs(x - right));
        const int offset = x - (low_active_ ? left : right);
        drag_offset_ = qAbs(offset) <= hit_radius_ ? offset : 0;
        choose_overlapping_handle_ = left == right && qAbs(offset) <= hit_radius_;
        move_handle(value_at(x - drag_offset_));
        update();
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (!(event->buttons() & Qt::LeftButton)) {
            return;
        }
        const int value = value_at(event->pos().x() - drag_offset_);
        if (choose_overlapping_handle_ && value != low_) {
            set_low_active(value < low_);
            choose_overlapping_handle_ = false;
        }
        move_handle(value);
    }

    void keyPressEvent(QKeyEvent* event) override {
        switch (event->key()) {
        case Qt::Key_Space:
            set_low_active(!low_active_);
            update();
            break;
        case Qt::Key_Left:
            move_handle((low_active_ ? low_ : high_) - 1);
            break;
        case Qt::Key_Right:
            move_handle((low_active_ ? low_ : high_) + 1);
            break;
        default:
            QWidget::keyPressEvent(event);
        }
    }

private:
    const int max_position;
    int handle_radius_ = 8;
    int hit_radius_ = 14;

    int margin() const { return qMax(handle_radius_ + 3, hit_radius_); }
    void set_low_active(bool low_active) {
        if (low_active_ != low_active) {
            low_active_ = low_active;
            if (active_handle_changed) {
                active_handle_changed();
            }
        }
    }

    int track_span() const { return qMax(1, width() - 2 * margin() - 1); }
    int position(int value) const {
        return margin() + QStyle::sliderPositionFromValue(0, max_position, value, track_span());
    }
    int value_at(int x) const {
        return QStyle::sliderValueFromPosition(0, max_position, x - margin(), track_span());
    }

    void move_handle(int value) {
        int& selected = low_active_ ? low_ : high_;
        const int bounded = low_active_ ? qBound(0, value, high_) : qBound(low_, value, max_position);
        if (selected == bounded) {
            return;
        }
        selected = bounded;
        update();
        if (range_changed) {
            range_changed();
        }
    }

    int low_ = 0;
    int high_ = max_position;
    int drag_offset_ = 0;
    bool low_active_ = true;
    bool choose_overlapping_handle_ = false;
};

} // namespace studio
