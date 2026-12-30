#pragma once

#include "modules/task/ui/results/result_inspection.h"
#include <QImage>

namespace studio {

// Complete replacement, including empty fields. Mask and heatmap can coexist.
struct PreviewLayers {
    QImage mask;
    QImage heatmap;
    QVector<ResultPresentationItem> boxes;
    QSize source_size;
    QString prediction;
    QColor status_color;
    QString score;
};

} // namespace studio
