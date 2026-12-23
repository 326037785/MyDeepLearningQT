#pragma once

#include "modules/task/application/inference_preview.h"
#include "modules/task/ui/results/result_inspection.h"
#include <QHash>
#include <QImage>

namespace studio {
class TaskWorkspaceService;

struct PreviewLayers {
    QImage overlay;
    QVector<ResultPresentationItem> boxes;
    QSize source_size;
    QString prediction;
};

// GUI thread only. The running branch stays fixed while the user browses.
class InferencePreviewIndex {
public:
    QString model_id;
    QString weight_id;
    QHash<QString, InferencePreview> completed;

    PreviewLayers lookup(const TaskWorkspaceService& service, const QString& path,
                         const QString& sample_id) const;
};
} // namespace studio
