#pragma once

#include "modules/task/application/inference_preview.h"
#include "modules/task/presentation/preview_layers.h"
#include <QHash>

namespace studio {
class TaskWorkspaceService;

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
