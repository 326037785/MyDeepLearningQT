#include "modules/task/ui/annotation/shared/annotation_image_info.h"

#include <QCursor>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QTimer>
#include <QVariant>
#include <utility>

namespace studio {

AnnotationImageInfo::AnnotationImageInfo(
    QWidget* canvas, std::function<QSize()> image_size,
    std::function<QPoint(const QPoint&)> image_point)
    : QWidget(canvas->parentWidget()), canvas_(canvas),
      image_size_(std::move(image_size)), image_point_(std::move(image_point)) {
    setObjectName("annotationImageInfo");
    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 4, 10, 4);
    position_ = new QLabel(tr("Position   X: —   Y: —"), this);
    dimensions_ = new QLabel(tr("—"), this);
    position_->setProperty("meta", true);
    dimensions_->setProperty("meta", true);
    layout->addWidget(position_);
    layout->addStretch();
    layout->addWidget(dimensions_);
    canvas_->setMouseTracking(true);
    canvas_->installEventFilter(this);
}

bool AnnotationImageInfo::eventFilter(QObject* watched, QEvent* event) {
    if (watched == canvas_) {
        switch (event->type()) {
        case QEvent::MouseMove:
        case QEvent::Enter:
        case QEvent::Leave:
        case QEvent::Wheel:
        case QEvent::Resize:
        case QEvent::Show:
        case QEvent::Paint:
            if (!refresh_pending_) {
                refresh_pending_ = true;
                // Read the viewport after the existing pan/zoom handler has run.
                QTimer::singleShot(0, this, [this] {
                    refresh_pending_ = false;
                    refresh();
                });
            }
            break;
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void AnnotationImageInfo::refresh() {
    if (!canvas_) {
        return;
    }
    const QSize size = image_size_();
    const QString dimensions = size.isEmpty() ? tr("—")
        : tr("%1 × %2 px").arg(size.width()).arg(size.height());
    QString position = tr("Position   X: —   Y: —");
    const QPoint cursor = canvas_->mapFromGlobal(QCursor::pos());
    if (!size.isEmpty() && canvas_->isVisible() && canvas_->rect().contains(cursor)) {
        const QPoint pixel = image_point_(cursor);
        if (pixel.x() >= 0 && pixel.y() >= 0 &&
            pixel.x() < size.width() && pixel.y() < size.height()) {
            position = tr("Position   X: %1   Y: %2").arg(pixel.x()).arg(pixel.y());
        }
    }
    if (position_->text() != position) {
        position_->setText(position);
    }
    if (dimensions_->text() != dimensions) {
        dimensions_->setText(dimensions);
    }
}

} // namespace studio
