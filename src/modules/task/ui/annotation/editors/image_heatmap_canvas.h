#pragma once

#include <QImage>
#include <QLabel>

namespace studio {

class ClassificationCanvas final : public QLabel {
public:
    explicit ClassificationCanvas(QWidget* parent = nullptr, QLabel* overlay = nullptr);
    void set_image(const QImage& image);
    void set_heatmap(const QImage& image);
    void set_heatmap_visible(bool visible);
    void clear_canvas();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void update_view();
    QLabel* overlay_ = nullptr;
    QImage image_;
    QImage heatmap_;
    bool heatmap_visible_ = false;
};

} // namespace studio
