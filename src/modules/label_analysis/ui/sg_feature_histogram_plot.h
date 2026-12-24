#pragma once
#include "modules/label_analysis/application/sg_analysis_statistics.h"
#include <QWidget>

namespace studio {
class SgFeatureHistogramPlot final : public QWidget {
public:
    explicit SgFeatureHistogramPlot(QWidget* parent=nullptr);
    void set_distribution(const SgDistribution& value);
    void set_feature_label(const QString& value) { feature_label_ = value; update(); }
protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
private:
    SgDistribution distribution_;
    QString feature_label_;
};
}
