#include "modules/task/application/training/training_source.h"
#include "modules/task/application/task_workspace_service.h"

#include <QFileInfo>
#include <QObject>
#include <algorithm>

namespace studio {

std::vector<jocelin::model::ModelClass> TaskWorkspaceService::training_classes() const {
    std::vector<jocelin::model::ModelClass> classes;
    if (task().task == "ad") { return {{"ok", "OK"}, {"ng", "NG"}}; }
    classes.reserve(binding().classes.size());
    for (const auto& value : binding().classes) {
        classes.push_back({value.id, value.name});
    }
    return classes;
}

const jocelin::model::ModelWeight* TaskWorkspaceService::training_source_weight(
    const jocelin::model::ModelEntry& model) const {
    if (task().task == "ad" && (task().model_scale != "n" || task().model_index != 0 || model.model_index != 0 ||
        model.model_scale != jocelin::config::ModelScale::N || model.task != jocelin::config::ToolType::Ad ||
        model.creation_mode == jocelin::model::ModelCreationMode::Import || !training_class_space_matches(model))) {
        return nullptr;
    }
    using jocelin::model::ModelTrainingStatus;
    const bool eligible = model.training_status == ModelTrainingStatus::Completed ||
        model.training_status == ModelTrainingStatus::Stopped ||
        model.training_status == ModelTrainingStatus::Imported;
    if (!eligible) {
        return nullptr;
    }
    const jocelin::model::ModelWeight* weight = jocelin::model::find_training_weight(model);
    if (!weight || !QFileInfo::exists(QString::fromStdString(weight->path))) {
        return nullptr;
    }
    return weight;
}

TrainingLaunchRequest TaskWorkspaceService::training_launch_request(
    const jocelin::model::ModelEntry* source) const {
    if (!source) {
        return {};
    }
    const auto& target = task();
    const bool same_spec = source->task == jocelin::config::tool_type_from_string(target.task) &&
        source->model_index == target.model_index &&
        source->model_scale == jocelin::config::model_scale_from_string(target.model_scale);
    const bool trained_here = source->creation_mode != jocelin::model::ModelCreationMode::Import;
    const bool inherit = trained_here && same_spec && training_class_space_matches(*source);
    return {inherit ? QStringLiteral("inherit") : QStringLiteral("transfer"), QString::fromStdString(source->id)};
}

bool TaskWorkspaceService::training_class_space_matches(const jocelin::model::ModelEntry& model) const {
    const auto classes = training_classes();
    return !model.classes.empty() && std::equal(model.classes.begin(), model.classes.end(), classes.begin(), classes.end(),
        [](const auto& source, const auto& target) { return source.name == target.name; });
}

QStringList training_source_issues(const TaskWorkspaceService& service,
                                   const jocelin::model::ModelEntry& model, const QString& mode) {
    QStringList issues;
    const auto& task = service.task();
    const auto type = jocelin::config::tool_type_from_string(task.task);
    if (!service.training_source_weight(model)) {
        issues << QObject::tr("LibTorch training weight is missing");
    }
    if (mode == "inherit" || type == jocelin::config::ToolType::Od) {
        if (model.task != type) {
            issues << QObject::tr("task type differs");
        }
        if (model.model_scale != jocelin::config::model_scale_from_string(task.model_scale)) {
            issues << QObject::tr("capacity differs");
        }
        if (model.model_index != task.model_index) {
            issues << QObject::tr("network/weight family differs");
        }
    }
    return issues;
}

} // namespace studio
