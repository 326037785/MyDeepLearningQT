#pragma once

#include "modules/task/ui/results/result_inspection.h"
#include <QImage>

namespace studio {

// Complete replacement, including empty fields. Current tasks supply at most one raster.
struct PreviewLayers {
    QImage mask;
    QImage heatmap;
    QVector<ResultPresentationItem> boxes;
    QSize source_size;
    QString prediction;
};

} // namespace studio
