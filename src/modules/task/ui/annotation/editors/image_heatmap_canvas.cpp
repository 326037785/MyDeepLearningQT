#include "modules/task/ui/annotation/editors/image_heatmap_canvas.h"
#include "common/ui/ui_metrics.h"
#include "modules/task/ui/image/image_viewport_transform.h"

#include <QPainter>
#include <QResizeEvent>
#include <QStyle>
#include <algorithm>

namespace studio {

ClassificationCanvas::ClassificationCanvas(QWidget* parent, QLabel* overlay)
    : QLabel(parent), overlay_(overlay) {
    setAlignment(Qt::AlignCenter);
    setProperty("imagePreview", true);
    setStyleSheet(QStringLiteral("padding: 0;"));
    setMinimumSize(480, 320);
    setText(tr("Select an image"));
    if (overlay_) {
        overlay_->setParent(this);
        overlay_->hide();
    }
}

void ClassificationCanvas::set_image(const QImage& image) {
    image_ = image;
    update_view();
}

void ClassificationCanvas::set_heatmap(const QImage& image) {
    heatmap_ = image;
    update_view();
}

void ClassificationCanvas::set_heatmap_visible(bool visible) {
    heatmap_visible_ = visible;
    update_view();
}

void ClassificationCanvas::clear_canvas() {
    image_ = {};
    heatmap_ = {};
    clear();
    setText(tr("Select an image"));
    if (overlay_) {
        overlay_->hide();
    }
}

void ClassificationCanvas::resizeEvent(QResizeEvent* event) {
    QLabel::resizeEvent(event);
    update_view();
}

void ClassificationCanvas::update_view() {
    if (image_.isNull()) {
        setPixmap({});
        if (overlay_) {
            overlay_->hide();
        }
        if (text().isEmpty()) {
            setText(tr("Select an image"));
        }
        return;
    }
    const QSize available = ImageViewportTransform::fit_viewport(contentsRect().size(), ThemeTokens::Space3).size();
    QPixmap frame = QPixmap::fromImage(image_).scaled(
        available, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!frame.isNull() && heatmap_visible_ && !heatmap_.isNull()) {
        QPainter painter(&frame);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.setOpacity(0.42);
        painter.drawImage(frame.rect(), heatmap_);
    }
    setPixmap(frame);
    if (overlay_) {
        const QRect image_rect = QStyle::alignedRect(layoutDirection(), alignment(), frame.size(), contentsRect());
        const QRect bounds = image_rect.adjusted(8, 8, -8, -8);
        overlay_->setVisible(bounds.isValid() && !overlay_->text().isEmpty());
        if (bounds.isValid()) {
            const int width = std::min(bounds.width(), overlay_->sizeHint().width());
            const int height = std::min(bounds.height(), overlay_->heightForWidth(width));
            overlay_->setGeometry(bounds.right() - width + 1, bounds.top(), width, height);
        }
    }
}

} // namespace studio
