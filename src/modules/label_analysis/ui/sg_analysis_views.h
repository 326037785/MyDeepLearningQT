#pragma once
#include <QColor>
#include <QListWidget>
#include <QWidget>
#include <functional>
#include <vector>

namespace studio {
// Lightweight display references; source images are never retained by a card.
struct SgRegionCard {
    size_t region_index = 0;
    QString path;
    QRect bounds;
    QString caption;
    QString detail;
};
class SgRegionGallery final : public QListWidget {
public:
    explicit SgRegionGallery(QWidget* parent = nullptr);
    void set_cards(const std::vector<SgRegionCard>& cards);
    std::function<void(size_t)> inspect;
};
void show_sg_region_preview(QWidget* parent, const SgRegionCard& card);

struct SgScatterPoint {
    double x = 0, y = 0;
    size_t region_index = 0;
    QColor color;
    bool second_group = false;
    QString label;
};
class SgFeatureScatterPlot final : public QWidget {
public:
    explicit SgFeatureScatterPlot(QWidget* parent = nullptr);
    void set_points(std::vector<SgScatterPoint> points, const QString& x, const QString& y);
    std::function<void(size_t)> inspect;
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
private:
    QRectF plot_rect() const;
    QPointF position(const SgScatterPoint& point) const;
    int nearest(const QPointF& position) const;
    std::vector<SgScatterPoint> points_;
    QString x_label_, y_label_;
    double xmin_ = 0, xmax_ = 1, ymin_ = 0, ymax_ = 1;
    int selected_ = -1;
};
}
