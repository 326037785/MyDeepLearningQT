#include "modules/task/ui/samples/thumbnail_loader.h"

#include <QCache>
#include <QSet>
#include <QEvent>
#include <QDateTime>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImageReader>
#include <QListWidget>
#include <QTimer>
#include <QtConcurrentRun>

namespace studio {
namespace {

class ThumbnailCache : public QObject {
public:
    explicit ThumbnailCache(QObject* owner) : QObject(owner) {}
    QCache<QString, QIcon> icons{128 * 1024};
    QSet<QString> pending;
    int generation = 0;
    QList<QTimer*> consumers;

    void request(const QString& path, const QString& key) {
        if (pending.size() >= 2 || pending.contains(key)) {
            return;
        }
        pending.insert(key);
        const int version = generation;
        auto* watcher = new QFutureWatcher<QImage>(this);
        connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, key, version] {
            pending.remove(key);
            if (generation == version) {
                const QImage image = watcher->result();
                // Cache failures too, so a broken file cannot trigger a repaint loop.
                icons.insert(key, new QIcon(QPixmap::fromImage(image)),
                             qMax(1, int(image.sizeInBytes() / 1024)));
            }
            watcher->deleteLater();
            for (QTimer* timer : consumers) {
                timer->start();
            }
        });
        watcher->setFuture(QtConcurrent::run([path] {
            QImageReader reader(path);
            reader.setAutoTransform(true);
            reader.setScaledSize(QSize(144, 108));
            return reader.read();
        }));
    }
};

ThumbnailCache* cache_for(QWidget* owner) {
    for (QObject* child : owner->children()) {
        if (auto* cache = dynamic_cast<ThumbnailCache*>(child)) {
            return cache;
        }
    }
    return new ThumbnailCache(owner);
}

class VisibleThumbnails : public QObject {
public:
    VisibleThumbnails(QListWidget* list, int role, ThumbnailCache* cache)
        : QObject(list), list_(list), role_(role), cache_(cache) {
        timer_.setSingleShot(true);
        connect(&timer_, &QTimer::timeout, this, [this] { update_visible(); });
        cache->consumers.append(&timer_);
        connect(&timer_, &QObject::destroyed, cache, [cache, timer = &timer_] {
            cache->consumers.removeOne(timer);
        });
        list->viewport()->installEventFilter(this);
    }

private:
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::Paint && !timer_.isActive()) {
            timer_.start();
        }
        return false;
    }

    void update_visible() {
        if (generation_ != cache_->generation) {
            generation_ = cache_->generation;
            for (const QPersistentModelIndex& index : displayed_) {
                if (index.isValid()) {
                    list_->item(index.row())->setIcon(QIcon());
                }
            }
            displayed_.clear();
        }
        if (!list_->isVisible()) {
            return;
        }
        // Re-evaluate the viewport after each completion. Never retain item pointers
        // across a filter change, list reset or asynchronous decode.
        QSet<QPersistentModelIndex> visible;
        const int height = list_->viewport()->height();
        for (int y = 0; y < height; ) {
            const QModelIndex index = list_->indexAt(QPoint(2, y));
            if (!index.isValid()) {
                ++y;
                continue;
            }
            y = qMax(y + 1, list_->visualRect(index).bottom() + 1);
            visible.insert(index);
            QListWidgetItem* item = list_->item(index.row());
            if (!item->icon().isNull()) {
                continue;
            }
            const QString path = item->data(role_).toString();
            if (path.isEmpty() || cache_->pending.size() >= 2) {
                continue;
            }
            const QFileInfo file(path);
            const QString key = path + QChar(0) + QString::number(file.lastModified().toMSecsSinceEpoch())
                + '/' + QString::number(file.size());
            if (const QIcon* icon = cache_->icons.object(key)) {
                if (!icon->isNull()) {
                    item->setIcon(*icon);
                }
            } else {
                cache_->request(path, key);
            }
        }
        for (const QPersistentModelIndex& index : displayed_) {
            if (index.isValid() && !visible.contains(index)) {
                list_->item(index.row())->setIcon(QIcon());
            }
        }
        displayed_ = visible;
    }

    QListWidget* list_;
    int role_;
    int generation_ = 0;
    ThumbnailCache* cache_;
    QTimer timer_;
    QSet<QPersistentModelIndex> displayed_;
};

QWidget* thumbnail_owner(QWidget* widget) {
    for (QWidget* parent = widget; parent; parent = parent->parentWidget()) {
        if (parent->property("thumbnailScope").toBool()) {
            return parent;
        }
    }
    return widget->window();
}
} // namespace

void attach_thumbnails(QListWidget* list, int path_role) {
    new VisibleThumbnails(list, path_role, cache_for(thumbnail_owner(list)));
}

void reset_thumbnails(QWidget* workspace) {
    ThumbnailCache* cache = cache_for(thumbnail_owner(workspace));
    ++cache->generation;
    cache->icons.clear();
    for (QTimer* timer : cache->consumers) {
        timer->start();
    }
}
}
