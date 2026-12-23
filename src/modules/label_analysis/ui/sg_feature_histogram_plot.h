#pragma once
#include "modules/label_analysis/application/sg_analysis_statistics.h"
#include <QWidget>

namespace studio {
class SgFeatureHistogramPlot final : public QWidget {
public:
    explicit SgFeatureHistogramPlot(QWidget* parent=nullptr);
    void set_distribution(const SgDistribution& value);
protected:
    void paintEvent(QPaintEvent* event) override;
private:
    SgDistribution distribution_;
};
}
