#include "modules/label_analysis/ui/sg_analysis_views.h"
#include <common/processor/mat_processing.h>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <QCache>
#include <QDialog>
#include <QFutureWatcher>
#include <QGraphicsView>
#include <QGraphicsScene>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QStyledItemDelegate>
#include <QThreadPool>
#include <QToolTip>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace studio {
namespace {
enum CardRole { PathRole = Qt::UserRole + 1, BoundsRole, IdentityRole };
QThreadPool* region_preview_pool() {
    static QThreadPool pool;
    pool.setMaxThreadCount(1);
    return &pool;
}
// Use the extraction decoder and unrotated source coordinates, including TIFF.
QImage region_image(const QString& path, const QRect& bounds, bool full) {
    try {
        const cv::Mat source = jocelin::processor::read_image_file(path.toStdString(), cv::IMREAD_COLOR);
        if (source.empty()) { return {}; }
        const QRect source_rect(0, 0, source.cols, source.rows);
        const int margin = std::max(8, std::max(bounds.width(), bounds.height()) / 5);
        const QRect crop = full ? source_rect : bounds.adjusted(-margin, -margin, margin, margin).intersected(source_rect);
        if (crop.isEmpty()) { return {}; }
        const QSize target = crop.size().scaled(full ? QSize(4096, 4096) : QSize(192, 132), Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
        cv::Mat resized, rgb;
        cv::resize(source(cv::Rect(crop.x(), crop.y(), crop.width(), crop.height())), resized,
                   cv::Size(target.width(), target.height()), 0, 0, cv::INTER_AREA);
        cv::cvtColor(resized, rgb, cv::COLOR_BGR2RGB);
        QImage image = QImage(rgb.data, rgb.cols, rgb.rows, int(rgb.step), QImage::Format_RGB888).copy();
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        const double sx = double(image.width()) / crop.width(), sy = double(image.height()) / crop.height();
        QRectF box((bounds.x() - crop.x()) * sx, (bounds.y() - crop.y()) * sy,
                   bounds.width() * sx, bounds.height() * sy);
        box = box.intersected(QRectF(image.rect()).adjusted(1, 1, -1, -1));
        painter.setPen(QPen(Qt::black, 4));
        painter.drawRect(box);
        painter.setPen(QPen(QColor(255, 211, 70), 2));
        painter.drawRect(box);
        return image;
    } catch (const std::exception&) {
        return {};
    }
}
class RegionCardDelegate final : public QStyledItemDelegate {
public:
    explicit RegionCardDelegate(QListWidget* view) : QStyledItemDelegate(view), view_(view) {}
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const QString path = index.data(PathRole).toString();
        const QRect bounds = index.data(BoundsRole).toRect();
        const QString key = path + QString("|%1,%2,%3,%4").arg(bounds.x()).arg(bounds.y()).arg(bounds.width()).arg(bounds.height());
        const QImage* image = cache_.object(key);
        // Painting requests only visible cards; at most two jobs can be pending.
        if (image == nullptr && !pending_.contains(key) && pending_.size() < 2) {
            pending_.insert(key);
            QFutureWatcher<QImage>* watcher = new QFutureWatcher<QImage>(view_);
            connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, key] {
                const QImage result = watcher->result();
                cache_.insert(key, new QImage(result), std::max(1, int(result.sizeInBytes())));
                pending_.remove(key);
                watcher->deleteLater();
                view_->viewport()->update();
            });
            watcher->setFuture(QtConcurrent::run(region_preview_pool(), [path, bounds] { return region_image(path, bounds, false); }));
        }
        painter->save();
        const QRect card = option.rect.adjusted(4, 4, -4, -4);
        painter->setPen(option.palette.mid().color());
        painter->setBrush(option.state & QStyle::State_Selected ? option.palette.highlight() : option.palette.base());
        painter->drawRoundedRect(card, 6, 6);
        const QRect thumbnail(card.x() + 8, card.y() + 8, card.width() - 16, 132);
        painter->setPen(option.state & QStyle::State_Selected ? option.palette.highlightedText().color() : option.palette.text().color());
        if (image != nullptr && !image->isNull()) {
            const QSize size = image->size().scaled(thumbnail.size(), Qt::KeepAspectRatio);
            painter->drawImage(QRect(thumbnail.center() - QPoint(size.width()/2, size.height()/2), size), *image);
        } else {
            painter->drawText(thumbnail, Qt::AlignCenter, image == nullptr ? tr("Loading preview…") : tr("Image unavailable"));
        }
        painter->drawText(QRect(card.x()+10, card.y()+146, card.width()-20, 66),
                          Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, index.data().toString());
        painter->restore();
    }
private:
    QListWidget* view_;
    mutable QCache<QString, QImage> cache_{16 * 1024 * 1024};
    mutable QSet<QString> pending_;
};
}

SgRegionGallery::SgRegionGallery(QWidget* parent) : QListWidget(parent) {
    setViewMode(QListView::IconMode);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setGridSize(QSize(218, 226));
    setUniformItemSizes(true);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setItemDelegate(new RegionCardDelegate(this));
    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (inspect) { inspect(size_t(item->data(IdentityRole).toULongLong())); }
    });
    connect(this, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        if (inspect) { inspect(size_t(item->data(IdentityRole).toULongLong())); }
    });
}
void SgRegionGallery::set_cards(const std::vector<SgRegionCard>& cards) {
    clear();
    for (const SgRegionCard& card : cards) {
        QListWidgetItem* item = new QListWidgetItem(card.caption, this);
        item->setData(PathRole, card.path);
        item->setData(BoundsRole, card.bounds);
        item->setData(IdentityRole, QVariant::fromValue<qulonglong>(card.region_index));
        item->setToolTip(card.detail);
        item->setSizeHint(QSize(218, 226));
    }
}
void show_sg_region_preview(QWidget* parent, const SgRegionCard& card) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Region inspection · read only"));
    dialog.resize(1000, 760);
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QLabel* heading = new QLabel(card.detail, &dialog);
    heading->setWordWrap(true);
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(heading);
    QLabel* hint = new QLabel(QObject::tr("Loading source image…"), &dialog);
    layout->addWidget(hint);
    QGraphicsScene* scene = new QGraphicsScene(&dialog);
    QGraphicsView* view = new QGraphicsView(scene, &dialog);
    view->setDragMode(QGraphicsView::ScrollHandDrag);
    view->setRenderHint(QPainter::SmoothPixmapTransform);
    layout->addWidget(view, 1);
    QHBoxLayout* actions = new QHBoxLayout();
    for (const QString& label : {QObject::tr("Fit image"), QObject::tr("Zoom in"), QObject::tr("Zoom out")}) {
        QPushButton* button = new QPushButton(label, &dialog);
        actions->addWidget(button);
        const int index = actions->count() - 1;
        QObject::connect(button, &QPushButton::clicked, &dialog, [view, scene, index] {
            if (index == 0) { view->fitInView(scene->sceneRect(), Qt::KeepAspectRatio); }
            else { const double factor = index == 1 ? 1.4 : 1.0/1.4; view->scale(factor, factor); }
        });
    }
    actions->addStretch();
    QPushButton* close = new QPushButton(QObject::tr("Close"), &dialog);
    actions->addWidget(close);
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addLayout(actions);
    QFutureWatcher<QImage>* watcher = new QFutureWatcher<QImage>(&dialog);
    QObject::connect(watcher, &QFutureWatcher<QImage>::finished, &dialog, [watcher, view, scene, hint] {
        const QImage image = watcher->result();
        watcher->deleteLater();
        if (image.isNull()) { hint->setText(QObject::tr("Cannot read source image. Check the source path.")); return; }
        scene->addPixmap(QPixmap::fromImage(image));
        scene->setSceneRect(QRectF(image.rect()));
        view->fitInView(scene->sceneRect(), Qt::KeepAspectRatio);
        hint->setText(QObject::tr("Yellow box: selected region bounds, not its pixel mask. Drag to pan. Preview limited to 4096 px."));
    });
    watcher->setFuture(QtConcurrent::run(region_preview_pool(), [card] { return region_image(card.path, card.bounds, true); }));
    dialog.exec();
}

SgFeatureScatterPlot::SgFeatureScatterPlot(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(240);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}
QRectF SgFeatureScatterPlot::plot_rect() const { return QRectF(82, 24, std::max(1, width()-108), std::max(1, height()-90)); }
QPointF SgFeatureScatterPlot::position(const SgScatterPoint& p) const {
    const QRectF plot = plot_rect();
    return QPointF(plot.left() + (p.x-xmin_)/(xmax_-xmin_)*plot.width(),
                   plot.bottom() - (p.y-ymin_)/(ymax_-ymin_)*plot.height());
}
void SgFeatureScatterPlot::set_points(std::vector<SgScatterPoint> points, const QString& x, const QString& y) {
    points_ = std::move(points); x_label_ = x; y_label_ = y; selected_ = -1;
    if (!points_.empty()) {
        xmin_ = xmax_ = points_.front().x; ymin_ = ymax_ = points_.front().y;
        for (const SgScatterPoint& p : points_) {
            xmin_ = std::min(xmin_, p.x); xmax_ = std::max(xmax_, p.x);
            ymin_ = std::min(ymin_, p.y); ymax_ = std::max(ymax_, p.y);
        }
        const double dx = xmax_ == xmin_ ? std::max(0.5, std::abs(xmin_)*0.05) : (xmax_-xmin_)*0.05;
        const double dy = ymax_ == ymin_ ? std::max(0.5, std::abs(ymin_)*0.05) : (ymax_-ymin_)*0.05;
        xmin_ -= dx; xmax_ += dx; ymin_ -= dy; ymax_ += dy;
    }
    update();
}
void SgFeatureScatterPlot::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), palette().base());
    const QRectF plot = plot_rect();
    painter.setPen(palette().text().color());
    if (points_.empty()) { painter.drawText(rect(), Qt::AlignCenter, tr("Analyze samples to explore two features.\nOnly regions with both measurements are shown.")); return; }
    for (int i=0; i<=4; ++i) {
        const double f = i/4.0, x = plot.left()+f*plot.width(), y = plot.bottom()-f*plot.height();
        painter.setPen(QPen(palette().mid().color(), 0.5, Qt::DotLine));
        painter.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        painter.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        painter.setPen(palette().text().color());
        painter.drawText(QRectF(x-35, plot.bottom()+8, 70, 20), Qt::AlignCenter, QString::number(xmin_+f*(xmax_-xmin_), 'g', 4));
        painter.drawText(QRectF(2, y-10, 72, 20), Qt::AlignRight|Qt::AlignVCenter, QString::number(ymin_+f*(ymax_-ymin_), 'g', 4));
    }
    painter.drawText(QRectF(plot.left(), height()-28, plot.width(), 24), Qt::AlignCenter, x_label_);
    painter.drawText(QRectF(plot.left(), 0, plot.width(), 22), Qt::AlignLeft, y_label_);
    for (const SgScatterPoint& p : points_) {
        QColor fill = p.color; fill.setAlpha(150);
        painter.setPen(QPen(p.color, 1)); painter.setBrush(fill);
        const QPointF at = position(p);
        if (p.second_group) { painter.drawRect(QRectF(at.x()-3, at.y()-3, 6, 6)); }
        else { painter.drawEllipse(at, 3.5, 3.5); }
    }
    if (selected_ >= 0) {
        painter.setPen(QPen(palette().text().color(), 2)); painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(position(points_[size_t(selected_)]), 8, 8);
    }
}
int SgFeatureScatterPlot::nearest(const QPointF& at) const {
    int found = -1; double distance = 100;
    for (size_t i=0; i<points_.size(); ++i) {
        const QPointF delta = position(points_[i])-at;
        const double d = delta.x()*delta.x()+delta.y()*delta.y();
        if (d < distance) { distance = d; found = int(i); }
    }
    return found;
}
void SgFeatureScatterPlot::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) { return; }
    selected_ = nearest(event->localPos()); update();
    if (selected_ >= 0 && inspect) { inspect(points_[size_t(selected_)].region_index); }
}
void SgFeatureScatterPlot::mouseMoveEvent(QMouseEvent* event) {
    const int index = nearest(event->localPos());
    if (index >= 0) { QToolTip::showText(event->globalPos(), points_[size_t(index)].label, this); }
    else { QToolTip::hideText(); }
}
}
