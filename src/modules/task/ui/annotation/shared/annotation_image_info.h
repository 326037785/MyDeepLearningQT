#pragma once

#include <QWidget>
#include <QPointer>
#include <functional>

class QLabel;

namespace studio {

// Read-only footer; observes canvas events without consuming them.
class AnnotationImageInfo final : public QWidget {
public:
    AnnotationImageInfo(QWidget* canvas, std::function<QSize()> image_size,
                        std::function<QPoint(const QPoint&)> image_point);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void refresh();

    QPointer<QWidget> canvas_;
    std::function<QSize()> image_size_;
    std::function<QPoint(const QPoint&)> image_point_;
    QLabel* position_;
    QLabel* dimensions_;
    bool refresh_pending_ = false;
};

} // namespace studio
