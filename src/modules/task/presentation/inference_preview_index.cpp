#include "modules/task/presentation/inference_preview_index.h"

#include "modules/task/application/task_workspace_service.h"
#include "modules/task/presentation/prediction_presentation.h"
#include <QFileInfo>

namespace studio {

PreviewLayers InferencePreviewIndex::lookup(const TaskWorkspaceService& service,
                                           const QString& path, const QString& sample_id) const {
    const QString model_key = model_id.isEmpty() ? service.selected_model_id() : model_id;
    const QString weight_key = model_id.isEmpty() ? service.selected_weight_id() : weight_id;
    const auto* model = service.find_model(model_key);
    if (!model) { return {}; }
    const PresentationContext context{model->classes, service.binding().classes};
    const auto present = [&context](const auto& record) {
        return present_prediction(record, context);
    };
    const QString key = QFileInfo(path).absoluteFilePath();
    const auto live = completed.constFind(key);
    if (live != completed.cend()) {
        // Completion supersedes history even if the prediction has no visible content.
        return std::visit(present, live->payload);
    }

    const auto* history = service.inference_result(model_key, weight_key);
    if (!history) { return {}; }
    const std::string id = sample_id.toStdString();
    for (const auto& reference : history->samples) {
        if (reference.source_sample_id != id) { continue; }
        if (!std::visit([&](const auto& record) {
                return QFileInfo(QString::fromStdString(record.image_path)).absoluteFilePath() == key;
            }, reference.result)) { continue; }
        return std::visit(present, reference.result);
    }
    return {};
}
} // namespace studio
