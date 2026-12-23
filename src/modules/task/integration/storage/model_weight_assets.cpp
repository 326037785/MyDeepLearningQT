#include "modules/task/integration/storage/model_weight_assets.h"
#include <runtime/inference_route.h>

#include <infer_network/ov/common/openvino_runtime.h>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <filesystem>
#include <stdexcept>

namespace studio::ModelWeightAssets {

bool inference_weight_available(const jocelin::model::ModelWeight& weight, const jocelin::config::Device& device) {
    if (!ModelWeightAssets::missing(weight).isEmpty() || !jocelin::model::weight_supports_device(weight, device.type)) {
        return false;
    }
    const auto capabilities = jocelin::runtime::available_runtime_capabilities();
    return jocelin::runtime::runtime_is_available(weight.format, capabilities) &&
        jocelin::runtime::runtime_supports_device(weight.format, device.type, capabilities);
}

using jocelin::config::WeightType;

QStringList files(WeightType format, const QString& primary) {
    QStringList result{primary};
    if (format == WeightType::OpenVino) {
        const std::filesystem::path bin = jocelin::Ov::ir_weights_path(std::filesystem::u8path(primary.toStdString()));
        if (!bin.empty()) {
            result.push_back(QString::fromStdString(bin.u8string()));
        }
    }
    return result;
}

QStringList files(const jocelin::model::ModelWeight& weight) {
    return files(weight.format, QString::fromStdString(weight.path));
}

QStringList missing(const jocelin::model::ModelWeight& weight) {
    const QStringList assets = files(weight);
    if (weight.format == WeightType::OpenVino && assets.size() != 2) {
        return assets;
    }
    QStringList result;
    for (const QString& asset : assets) {
        if (!QFileInfo(asset).isFile()) {
            result.push_back(asset);
        }
    }
    return result;
}

QString training_resume_path(const jocelin::model::ModelEntry& model) {
    using jocelin::model::ModelTrainingStatus;
    const auto* weight = jocelin::model::find_training_weight(model);
    if (!weight) {
        return {};
    }
    const QFileInfo primary(QString::fromStdString(weight->path));
    if (model.training_status == ModelTrainingStatus::Paused) {
        // Earlier Studio versions registered Last as the branch for a disk pause.
        return primary.isFile() ? primary.filePath() : QString{};
    }
    if (model.training_status != ModelTrainingStatus::Stopped) {
        return {};
    }
    const QString sibling = QDir(primary.absolutePath()).filePath("last.pt");
    if (QFileInfo(sibling).isFile()) {
        return sibling;
    }
    const QString last = QDir(QString::fromStdString(model.asset_directory)).filePath("last.pt");
    return QFileInfo(last).isFile() ? last : QString{};
}

QJsonValue associated_files(WeightType format, const QString& primary) {
    const QStringList assets = files(format, primary);
    if (assets.size() == 1) {
        return QJsonValue(QJsonValue::Undefined);
    }
    return QJsonArray{QFileInfo(assets.back()).fileName()};
}

void validate_associated_files(const QJsonValue& value, WeightType format, const QString& primary) {
    if (!value.isUndefined() && value != associated_files(format, primary)) {
        throw std::runtime_error(("invalid associated model weight files for " + primary).toStdString());
    }
}

} // namespace studio::ModelWeightAssets
