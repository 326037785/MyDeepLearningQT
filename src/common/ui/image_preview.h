#pragma once
#include "common/processor/height_image.h"
#include <QImage>
#include <QFuture>
#include <QObject>
#include <QTimer>
#include <functional>
#include <memory>

class QLabel;
class QAbstractItemView;

namespace studio {
QFuture<QImage> load_preview_image(const QString& path, QSize limit);
void install_thumbnails(QAbstractItemView* view, int column, int path_role);

class ImagePreview final : public QObject {
public:
    explicit ImagePreview(QLabel* label);
    void clear();
    void load(const QString& path, const QString& error);
    void set_color(bool enabled, double low, double high);
    std::function<void()> height_ready;

private:
    bool eventFilter(QObject* object, QEvent* event) override;
    void render();
    QLabel* label_;
    QTimer timer_;
    QImage image_;
    jocelin::processor::NormalizedHeight height_;
    std::shared_ptr<int> request_;
    std::shared_ptr<int> frame_;
    quint64 selection_ = 0;
    quint64 revision_ = 0;
    bool color_ = false;
    double low_ = 0;
    double high_ = 1;
};
}
