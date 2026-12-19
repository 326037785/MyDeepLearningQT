#include "common/dataset_tiff_mutex.h"
#include "common/ui/image_preview.h"
#include <QAbstractItemView>
#include <QCache>
#include <QEvent>
#include <QImageReader>
#include <QLabel>
#include <QSet>
#include <QStyledItemDelegate>
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>
#include <opencv2/imgproc.hpp>

namespace studio {
namespace {
using jocelin::processor::NormalizedHeight;

QThreadPool* preview_pool() {
    static QThreadPool pool;
    pool.setMaxThreadCount(1);
    return &pool;
}

QSize bounded(QSize size, QSize limit) {
    if (size.width() > limit.width() || size.height() > limit.height()) {
        size.scale(limit, Qt::KeepAspectRatio);
        size = size.expandedTo(QSize(1, 1));
    }
    return size;
}

QImage read_image(const QString& path, QSize limit) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize original = reader.size();
    if (original.isValid()) {
        reader.setScaledSize(bounded(original, limit));
    }
    const QImage image = reader.read();
    return image.scaled(bounded(image.size(), limit), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

class ThumbnailDelegate final : public QStyledItemDelegate {
public:
    ThumbnailDelegate(QAbstractItemView* view, int role)
        : QStyledItemDelegate(view), view_(view), role_(role) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        const QString path = index.data(role_).toString();
        if (!path.isEmpty() && !cache_.contains(path) && !pending_.contains(path) && pending_.size() < 16) {
            pending_.insert(path);
            auto* watcher = new QFutureWatcher<QImage>(view_);
            connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, path] {
                watcher->deleteLater();
                pending_.remove(path);
                const QImage image = watcher->result();
                cache_.insert(path, new QIcon(QPixmap::fromImage(image)),
                              qMax(1024, image.width() * image.height() * 4));
                view_->viewport()->update();
            });
            static QThreadPool pool;
            pool.setMaxThreadCount(2);
            watcher->setFuture(QtConcurrent::run(&pool, [path] {
                std::unique_lock<std::mutex> lock(dataset_tiff_mutex(), std::defer_lock);
                if (jocelin::processor::is_height_tiff_path(path.toStdString())) {
                    lock.lock();
                }
                return read_image(path, QSize(160, 120));
            }));
        }
        QStyledItemDelegate::paint(painter, option, index);
    }

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        const QIcon* icon = cache_.object(index.data(role_).toString());
        if (icon && !icon->isNull()) {
            option->features |= QStyleOptionViewItem::HasDecoration;
            option->icon = *icon;
        }
    }

private:
    QAbstractItemView* view_;
    int role_;
    mutable QCache<QString, QIcon> cache_{64 * 1024 * 1024};
    mutable QSet<QString> pending_;
};

struct Source {
    QImage image;
    NormalizedHeight height;
};

Source decode(const QString& path, QSize limit = QSize(2048, 2048)) {
    const std::string file = path.toStdString();
    if (!jocelin::processor::is_height_tiff_path(file)) {
        return {read_image(path, limit), {}};
    }
    try {
        const std::lock_guard<std::mutex> lock(dataset_tiff_mutex());
        cv::Mat raw = jocelin::processor::read_height_image_tiff(file);
        if (raw.empty()) {
            return {};
        }
        NormalizedHeight height = jocelin::processor::NormalizedHeightImage(raw);
        raw.release();
        const QSize size = bounded(QSize(height.values.cols, height.values.rows), limit);
        if (size.width() != height.values.cols || size.height() != height.values.rows) {
            // Sample matching pixels to avoid mixing invalid heights into valid ones.
            for (cv::Mat* plane : {&height.values, &height.valid_mask}) {
                cv::resize(*plane, *plane, cv::Size(size.width(), size.height()), 0, 0, cv::INTER_NEAREST);
            }
        }
        return {{}, height};
    } catch (const cv::Exception&) {
        return {};
    }
}
}

QFuture<QImage> load_preview_image(const QString& path, QSize limit) {
    return QtConcurrent::run(preview_pool(), [path, limit] {
        try {
            const Source source = decode(path, limit);
            if (!source.image.isNull() || source.height.values.empty()) {
                return source.image;
            }
            cv::Mat gray;
            source.height.values.convertTo(gray, CV_8U, 255);
            return QImage(gray.data, gray.cols, gray.rows, int(gray.step), QImage::Format_Grayscale8).copy();
        } catch (const std::exception&) {
            return QImage{};
        }
    });
}

void install_thumbnails(QAbstractItemView* view, int column, int path_role) {
    view->setItemDelegateForColumn(column, new ThumbnailDelegate(view, path_role));
}

ImagePreview::ImagePreview(QLabel* label) : QObject(label), label_(label) {
    label->installEventFilter(this);
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &ImagePreview::render);
}

void ImagePreview::clear() {
    frame_.reset();
    request_.reset();
    ++selection_;
    ++revision_;
    timer_.stop();
    image_ = {};
    height_ = {};
    label_->clear();
}

void ImagePreview::load(const QString& path, const QString& error) {
    clear();
    label_->setText(tr("Loading…"));
    auto* watcher = new QFutureWatcher<Source>(this);
    connect(watcher, &QFutureWatcher<Source>::finished, this, [this, watcher, id = selection_, error] {
        watcher->deleteLater();
        if (selection_ != id) {
            return;
        }
        const Source source = watcher->result();
        image_ = source.image;
        height_ = source.height;
        if (image_.isNull() && height_.values.empty()) {
            label_->setText(error);
            return;
        }
        if (!height_.values.empty() && height_ready) {
            height_ready();
        }
        timer_.start(0);
    });
    request_ = std::make_shared<int>(0);
    const std::weak_ptr<int> request = request_;
    watcher->setFuture(QtConcurrent::run(preview_pool(), [request, path] {
        return request.expired() ? Source{} : decode(path);
    }));
}

bool ImagePreview::eventFilter(QObject*, QEvent* event) {
    if (event->type() == QEvent::Resize) {
        ++revision_;
        timer_.start(30);
    }
    return false;
}

void ImagePreview::set_color(bool enabled, double low, double high) {
    color_ = enabled;
    low_ = low;
    high_ = high;
    ++revision_;
    timer_.start(12);
}

void ImagePreview::render() {
    const QSize size = label_->contentsRect().size();
    if (size.isEmpty() || (image_.isNull() && height_.values.empty())) {
        return;
    }
    auto* watcher = new QFutureWatcher<QImage>(this);
    connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, id = revision_] {
        watcher->deleteLater();
        if (id == revision_) {
            label_->setPixmap(QPixmap::fromImage(watcher->result()));
        }
    });
    frame_ = std::make_shared<int>(0);
    const std::weak_ptr<int> frame = frame_;
    watcher->setFuture(QtConcurrent::run(preview_pool(), [frame, size, image = image_, height = height_,
                                                         color = color_, low = low_, high = high_] {
        if (frame.expired()) {
            return QImage{};
        }
        if (!image.isNull()) {
            return image.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        cv::Mat rgba;
        if (color) {
            cv::cvtColor(jocelin::processor::PseudocolorHeightImage(height, low, high),
                         rgba, cv::COLOR_BGR2RGBA);
        } else {
            cv::Mat gray;
            height.values.convertTo(gray, CV_8U, 255.0);
            cv::cvtColor(gray, rgba, cv::COLOR_GRAY2RGBA);
        }
        cv::insertChannel(height.valid_mask, rgba, 3);
        return QImage(rgba.data, rgba.cols, rgba.rows, QImage::Format_RGBA8888)
            .copy().scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }));
}
}
