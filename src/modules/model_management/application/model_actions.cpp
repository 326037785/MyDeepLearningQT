#include "modules/model_management/application/model_actions.h"
#include "common/diagnostics/exception.h"
#include "modules/task/integration/storage/model_list_storage.h"
#include "modules/task/integration/storage/model_weight_assets.h"
#include "common/io/json_file_writer.h"
#include "modules/workflow/ui/node_workspace.h"
#include "modules/task/application/catalog/model_spec_catalog.h"
#include "modules/project/storage/project_storage.h"
#include "modules/task/application/task_workspace_service.h"
#include <common/model/model_weight_matcher.h>
#include <checkpoint/checkpoint_catalog.h>
#include <infer_network/ov/common/openvino_runtime.h>
#include <infer_network/ov/od/od_native_export.h>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <algorithm>
#include <filesystem>
#include <stdexcept>

namespace studio {
namespace {

void copy_weight_files(jocelin::config::WeightType format, const QString& source, const QString& destination) {
    const QStringList sources = ModelWeightAssets::files(format, source);
    const QStringList destinations = ModelWeightAssets::files(format, destination);
    if (format == jocelin::config::WeightType::OpenVino && (sources.size() != 2 || destinations.size() != 2)) {
        throw std::runtime_error("OpenVINO model weight must have an XML entry path");
    }
    for (const QString& asset : sources) {
        if (!QFileInfo(asset).isFile()) {
            throw std::runtime_error(("model weight asset is missing: " + asset).toStdString());
        }
    }
    for (int index = 0; index < sources.size(); ++index) {
        if (!QFile::copy(sources[index], destinations[index])) {
            throw std::runtime_error(("cannot copy model weight asset: " + sources[index]).toStdString());
        }
    }
}

} // namespace

ModelActions::ModelActions(ProjectManager& project, QWidget* parent)
    : QObject(parent), project_(project), dialog_parent_(parent) {}

void ModelActions::mount(NodeWorkspace& workspace) {
    workspace.import_model_requested = [this](int id) { import_model(id); };
    workspace.export_model_requested = [this](int id, const QString& model) { export_model(id, model); };
    workspace.delete_models_requested = [this](int id, const QStringList& models) { delete_models(id, models); };
    workspace.delete_model_weights_requested = [this](int id, const ModelWeightSelection& weights) {
        delete_models(id, {}, {}, weights);
    };
    workspace.delete_model_weight_requested = [this](int id, const QString& model, const QString& weight) {
        delete_models(id, {model}, weight);
    };
    workspace.clear_models_requested = [this](int id) { clear_models(id); };
}

void ModelActions::import_model(int node_id) {
    if (!project_.has_storage()) {
        QMessageBox::information(
            dialog_parent_, tr("Save Project first"),
            tr("Save the Project before importing model assets."));
        return;
    }
    const QString manifest_path = QFileDialog::getOpenFileName(
        dialog_parent_, tr("Import model weights"), {},
        tr("Model weights or manifest (*.pt *.pth *.bin *.ckpt *.json *.xml);;All files (*)"));
    if (manifest_path.isEmpty()) return;
    QString imported_asset_directory;
    bool import_added = false;
    ErrorDomain legacy_domain = ErrorDomain::Unknown;
    try {
        const std::filesystem::path ir_weights = jocelin::Ov::ir_weights_path(
            std::filesystem::u8path(manifest_path.toStdString()));
        if (!ir_weights.empty()) {
            if (!QFileInfo(QString::fromStdString(ir_weights.u8string())).isFile()) {
                throw std::runtime_error(
                    tr("OpenVINO IR requires a BIN file with the same name as the XML file.").toStdString());
            }
            throw std::runtime_error(
                tr("OpenVINO IR was recognized. Standalone OpenVINO import is unavailable.").toStdString());
        }
        const bool raw_weights = QFileInfo(manifest_path).suffix().compare("json", Qt::CaseInsensitive) != 0;
        QJsonObject object;
        if (!raw_weights) {
            QFile manifest_file(manifest_path);
            if (!manifest_file.open(QIODevice::ReadOnly))
                throw std::runtime_error("cannot read model manifest");
            const auto document = QJsonDocument::fromJson(manifest_file.readAll());
            if (!document.isObject())
                throw std::runtime_error("model manifest must contain a JSON object");
            object = document.object();
            if (object.value("format").toString() != "deep_learning_project_model")
                throw std::runtime_error("unsupported model manifest");
        }
        const QString source_directory = QFileInfo(manifest_path).absolutePath();
        struct ImportWeight {
            std::string id;
            jocelin::config::WeightType format;
            jocelin::model::WeightPrecision precision;
            jocelin::model::WeightRole role;
            QString source_path;
            std::string parent_weight_id;
            std::string created_at;
            std::vector<jocelin::config::DeviceType> supported_device_types;
            std::string runtime_name;
            std::string runtime_version;
            std::string artifact_version;
            int onnx_opset = 0;
            std::string input_signature;
            std::string output_signature;
            std::string target_architecture;
            std::optional<jocelin::model::WeightNormalization> normalization;
        };
        std::vector<ImportWeight> import_weights;
        if (raw_weights) {
            import_weights.push_back({
                "libtorch_fp32", jocelin::config::WeightType::LibTorch,
                jocelin::model::WeightPrecision::Float32,
                jocelin::model::WeightRole::Training, manifest_path, {}, {}});
        } else {
            if (!object.value("weights").isArray()) {
                throw std::runtime_error("model manifest requires a weights array");
            }
            for (const auto& entry : object.value("weights").toArray()) {
                if (!entry.isObject()) {
                    throw std::runtime_error("model manifest weight must be an object");
                }
                const auto weight = entry.toObject();
                const QString file = ProjectStorage::validated_relative_path(weight.value("file").toString(), "model weight file");
                const QString source = QDir(source_directory).absoluteFilePath(file);
                if (!QFileInfo(source).isFile())
                    throw std::runtime_error("model weight file is missing");
                const auto format = jocelin::config::weight_type_from_string(
                    weight.value("format").toString().toStdString());
                ModelWeightAssets::validate_associated_files(weight.value("associated_files"), format, source);
                const auto role = jocelin::model::weight_role_from_string(
                    weight.value("role").toString().toStdString());
                ImportWeight imported{
                    weight.value("id").toString().toStdString(),
                    format,
                    jocelin::model::weight_precision_from_string(
                        weight.value("precision").toString().toStdString()),
                    role,
                    source,
                    weight.value("parent_weight_id").toString().toStdString(),
                    weight.value("created_at").toString().toStdString()};
                for (const auto device : weight.value("supported_devices").toArray())
                    imported.supported_device_types.push_back(
                        jocelin::config::device_type_from_string(device.toString().toStdString()));
                imported.runtime_name = weight.value("runtime_name").toString().toStdString();
                imported.runtime_version = weight.value("runtime_version").toString().toStdString();
                imported.artifact_version = weight.value("artifact_version").toString().toStdString();
                imported.onnx_opset = weight.value("onnx_opset").toInt();
                imported.input_signature = weight.value("input_signature").toString().toStdString();
                imported.output_signature = weight.value("output_signature").toString().toStdString();
                imported.target_architecture = weight.value("target_architecture").toString().toStdString();
                imported.normalization = ModelListStorage::normalization_from_json(weight.value("normalization"), format);
                if (format == jocelin::config::WeightType::OpenVino &&
                    (role != jocelin::model::WeightRole::Inference ||
                     imported.precision != jocelin::model::WeightPrecision::Float32 || !imported.normalization)) {
                    throw std::runtime_error("OpenVINO model package requires an FP32 inference weight with normalization metadata");
                }
                import_weights.push_back(std::move(imported));
            }
        }
        if (import_weights.empty())
            throw std::runtime_error("model manifest contains no weights");
        const auto libtorch = std::find_if(
            import_weights.begin(), import_weights.end(),
            [](const auto& weight) {
                return weight.format == jocelin::config::WeightType::LibTorch;
            });
        const bool manifest_spec = object.contains("task") &&
            object.contains("model_index") && object.contains("model_scale");
        const bool has_openvino = std::any_of(import_weights.begin(), import_weights.end(), [](const ImportWeight& weight) {
            return weight.format == jocelin::config::WeightType::OpenVino;
        });
        const bool inference_package = libtorch == import_weights.end();
        if (inference_package && (!has_openvino || !manifest_spec || !object.value("classes").isArray() ||
            object.value("format").toString() != "deep_learning_project_model" ||
            object.value("image_width").toInt() <= 0 || object.value("image_height").toInt() <= 0 ||
            std::any_of(import_weights.begin(), import_weights.end(), [](const ImportWeight& weight) {
                return weight.role != jocelin::model::WeightRole::Inference;
            }))) {
            throw std::runtime_error("import requires a LibTorch weight or a Studio model package with complete OpenVINO metadata");
        }
        TaskWorkspaceService task_service(project_.active_workflow().document.graph, node_id);
        const auto& task = task_service.task();
        const bool detection = task.task == "od";
        jocelin::config::AiConfig config;
        config.tool_type = jocelin::config::tool_type_from_string(task.task);
        config.model_index = task.model_index;
        config.model_scale = jocelin::config::model_scale_from_string(task.model_scale);
        config.image_width = task.training.image_width;
        config.image_height = task.training.image_height;
        std::vector<jocelin::model::ModelClass> classes;
        for (const auto& entry : object.value("classes").toArray()) {
            const auto value = entry.toObject();
            classes.push_back({value.value("id").toString().toStdString(),
                value.value("name").toString().toStdString(), value.value("mask_value").toInt()});
        }
        if (classes.empty() && !inference_package && (!detection || raw_weights)) {
            classes = task_service.training_classes();
        }
        config.num_classes = static_cast<int>(classes.size());
        if (inference_package && config.tool_type == jocelin::config::ToolType::Cls && classes.empty()) {
            throw std::runtime_error("OpenVINO classification model package requires classes");
        }
        if (config.tool_type == jocelin::config::ToolType::Sg) {
            config.num_classes = 1;
            for (const auto& value : classes)
                config.num_classes = std::max(config.num_classes, value.mask_value + 1);
        }
        std::optional<jocelin::checkpoint::CheckpointMetadata> metadata;
        if (!inference_package) {
            try {
                metadata = jocelin::checkpoint::inspect_checkpoint(libtorch->source_path.toStdString());
            } catch (const std::exception&) {
                // External state dictionaries need not carry project metadata.
            }
        }
        if (metadata) {
            config.tool_type = metadata->tool_type;
            if (detection && config.tool_type == jocelin::config::ToolType::Od) {
                classes = metadata->classes;
            }
            config.model_index = metadata->model_index;
            config.model_scale = metadata->model_scale;
            config.image_width = metadata->image_width;
            config.image_height = metadata->image_height;
            config.num_classes = metadata->num_classes;
            std::copy(metadata->mean.begin(), metadata->mean.end(), config.mean);
            std::copy(metadata->std.begin(), metadata->std.end(), config.std);
        } else if (manifest_spec) {
            config.tool_type = jocelin::config::tool_type_from_string(object.value("task").toString().toStdString());
            config.model_index = object.value("model_index").toInt();
            config.model_scale = jocelin::config::model_scale_from_string(object.value("model_scale").toString().toStdString());
            config.image_width = object.value("image_width").toInt(config.image_width);
            config.image_height = object.value("image_height").toInt(config.image_height);
        } else {
            QDialog dialog(dialog_parent_);
            dialog.setObjectName("importModelSpecDialog");
            dialog.setWindowTitle(tr("Choose target model"));
            QFormLayout* layout = new QFormLayout(&dialog);
            layout->addRow(tr("Task"), new QLabel(QString::fromStdString(task.task), &dialog));
            QComboBox* spec = new QComboBox(&dialog);
            spec->setObjectName("importModelSpec");
            for (const ModelSpecOption& option : model_spec_options) {
                if (task.task != option.task) {
                    continue;
                }
                spec->addItem(tr("Capacity %1 / Index %2").arg(option.scale).arg(option.index), option.index);
                spec->setItemData(spec->count() - 1, option.scale, Qt::UserRole + 1);
                if (task.model_index == option.index && task.model_scale == option.scale) {
                    spec->setCurrentIndex(spec->count() - 1);
                }
            }
            QSpinBox* width = nullptr;
            QSpinBox* height = nullptr;
            QSpinBox* count = nullptr;
            QComboBox* canvas_size = nullptr;
            QListWidget* class_order = nullptr;
            layout->addRow(tr("Target model"), spec);
            if (detection) {
                if (classes.empty()) {
                    throw std::runtime_error("add Task classes before importing an external OD state dictionary");
                }
                canvas_size = new QComboBox(&dialog);
                class_order = new QListWidget(&dialog);
                canvas_size->setObjectName("importOdCanvasSize");
                for (const int size : {320, 640, 960}) {
                    canvas_size->addItem(tr("%1 × %1").arg(size), size);
                }
                const int selected_size = canvas_size->findData(config.image_width);
                canvas_size->setCurrentIndex(selected_size >= 0 ? selected_size : 1);
                layout->addRow(tr("Input size"), canvas_size);
                class_order->setObjectName("importOdClassOrder");
                class_order->setDragDropMode(QAbstractItemView::InternalMove);
                for (int row = 0; row < config.num_classes; ++row) {
                    const jocelin::model::ModelClass& cls = classes[row];
                    QListWidgetItem* item = new QListWidgetItem(QString::fromStdString(cls.name), class_order);
                    item->setData(Qt::UserRole, row);
                    item->setToolTip(QString::fromStdString(cls.id));
                    item->setCheckState(Qt::Checked);
                }
                QLabel* ordering_hint = new QLabel(
                    tr("Check the output classes and drag them into channel order, starting at channel 0."), &dialog);
                ordering_hint->setWordWrap(true);
                layout->addRow(ordering_hint);
                layout->addRow(tr("Output classes"), class_order);
            } else {
                width = new QSpinBox(&dialog);
                height = new QSpinBox(&dialog);
                count = new QSpinBox(&dialog);
                width->setObjectName("importImageWidth");
                height->setObjectName("importImageHeight");
                count->setObjectName("importClassCount");
                width->setRange(1, task.task == "cls" ? 1024 : 65536);
                height->setRange(1, task.task == "cls" ? 1024 : 65536);
                count->setRange(1, 65536);
                width->setValue(config.image_width);
                height->setValue(config.image_height);
                count->setValue(std::max(2, config.num_classes));
                layout->addRow(tr("Input width"), width);
                layout->addRow(tr("Input height"), height);
                layout->addRow(task.task == "sg" ? tr("Output classes (including background)") : tr("Output classes"), count);
            }
            QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            layout->addRow(buttons);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (dialog.exec() != QDialog::Accepted) {
                return;
            }
            config.model_index = spec->currentData().toInt();
            config.model_scale = jocelin::config::model_scale_from_string(spec->currentData(Qt::UserRole + 1).toString().toStdString());
            if (detection) {
                config.image_width = config.image_height = canvas_size->currentData().toInt();
                std::vector<jocelin::model::ModelClass> ordered;
                for (int row = 0; row < class_order->count(); ++row) {
                    const QListWidgetItem* item = class_order->item(row);
                    if (item->checkState() == Qt::Checked) {
                        ordered.push_back(classes.at(item->data(Qt::UserRole).toInt()));
                    }
                }
                classes = std::move(ordered);
                config.num_classes = static_cast<int>(classes.size());
            } else {
                config.image_width = width->value();
                config.image_height = height->value();
                config.num_classes = count->value();
            }
        }
        config.normalize = metadata ? metadata->normalize : task_service.binding().preprocessing.normalize;
        const auto imported_task = jocelin::config::to_string(config.tool_type);
        if (imported_task != task.task)
            throw std::runtime_error("imported model belongs to a different task repository");
        if (!supports_model_spec(imported_task, config.model_index, jocelin::config::to_string(config.model_scale)))
            throw std::runtime_error("imported model spec is not registered for this task");
        if (detection && classes.empty()) {
            throw std::runtime_error("OD import requires an ordered class table");
        }
        const QString stamp = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmsszzz");
        const QString asset_directory = QDir(project_.node_models_directory(node_id))
            .filePath("imported/" + stamp);
        if (!QDir().mkpath(asset_directory))
            throw std::runtime_error("cannot create imported model directory");

        imported_asset_directory = asset_directory;
        ProjectModel model;
        model.training_run_id = ("import-" + stamp).toStdString();
        model.created_at = object.value("created_at").toString().toStdString();
        if (model.created_at.empty())
            model.created_at = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
        model.task = config.tool_type;
        model.model_index = config.model_index;
        model.model_scale = config.model_scale;
        model.image_width = config.image_width;
        model.image_height = config.image_height;
        model.asset_directory = asset_directory.toStdString();
        model.metric_name = object.value("metric_name").toString().toStdString();
        model.metric = object.value("metric").toDouble(0.0);
        model.creation_mode = jocelin::model::ModelCreationMode::Import;
        model.training_status = jocelin::model::ModelTrainingStatus::Imported;
        if (detection) {
            model.classes = std::move(classes);
        } else {
            const int last_class = config.tool_type == jocelin::config::ToolType::Cls
                ? config.num_classes : config.num_classes - 1;
            for (int label = 1; label <= last_class; ++label) {
                const auto found = config.tool_type == jocelin::config::ToolType::Cls
                    ? (label <= static_cast<int>(classes.size()) ? classes.begin() + label - 1 : classes.end())
                    : std::find_if(classes.begin(), classes.end(),
                        [label](const auto& value) { return value.mask_value == label; });
                model.classes.push_back(found != classes.end() ? *found : jocelin::model::ModelClass{
                    "imported_" + std::to_string(label), "Class " + std::to_string(label), label});
            }
        }
        for (const auto& weight : import_weights) {
            const QFileInfo source_info(weight.source_path);
            const bool native = weight.format == jocelin::config::WeightType::LibTorch;
            if (detection && !native &&
                (weight.format != jocelin::config::WeightType::OpenVino || !jocelin::Ov::supports_od_network(config))) {
                throw std::runtime_error("unsupported OD weight format for the imported model spec");
            }
            const QString id = QString::fromStdString(weight.id);
            if (ProjectStorage::validated_relative_path(id, "model weight id") != id || QFileInfo(id).fileName() != id) {
                throw std::runtime_error("model weight id must be a file name");
            }
            const QString filename = id +
                (native ? ".pt" : (source_info.suffix().isEmpty() ? QString{} : "." + source_info.suffix()));
            const QString destination = QDir(asset_directory).filePath(filename);
            if (native) {
                legacy_domain = ErrorDomain::Core;
                const auto report = jocelin::model::import_model_weights(
                    config, weight.source_path.toStdString(), destination.toStdString(),
                    detection ? model.classes : std::vector<jocelin::model::ModelClass>{});
                legacy_domain = ErrorDomain::Unknown;
                QFile report_file(QDir(asset_directory).filePath(QString::fromStdString(weight.id) + "-load-report.txt"));
                if (!report_file.open(QIODevice::WriteOnly | QIODevice::Text))
                    throw std::runtime_error("cannot save model import report");
                report_file.write(QByteArray::fromStdString(report.summary() + "\n"));
                for (const auto& message : report.messages)
                    report_file.write(QByteArray::fromStdString(message + "\n"));
                log(tr("[import] %1: %2").arg(QString::fromStdString(weight.id),
                    QString::fromStdString(report.summary())));
                log(tr("Load report: %1").arg(report_file.fileName()));
            } else {
                copy_weight_files(weight.format, weight.source_path, destination);
            }
            jocelin::model::ModelWeight imported;
            imported.id = weight.id;
            imported.format = weight.format;
            imported.precision = native ? jocelin::model::WeightPrecision::Float32 : weight.precision;
            imported.role = weight.role;
            imported.path = destination.toStdString();
            imported.parent_weight_id = weight.parent_weight_id;
            imported.created_at = weight.created_at.empty() ? model.created_at : weight.created_at;
            imported.supported_device_types = weight.supported_device_types.empty()
                ? jocelin::model::default_supported_devices(weight.format)
                : weight.supported_device_types;
            imported.runtime_name = weight.runtime_name;
            imported.runtime_version = weight.runtime_version;
            imported.artifact_version = weight.artifact_version;
            imported.onnx_opset = weight.onnx_opset;
            imported.input_signature = weight.input_signature;
            imported.output_signature = weight.output_signature;
            imported.target_architecture = weight.target_architecture;
            imported.normalization = native ? std::nullopt : weight.normalization;
            model.weights.push_back(std::move(imported));
        }
        const auto added = task_service.add_model(std::move(model));
        import_added = true;
        project_.mark_active_dirty();
        project_.save_project();
        if (models_changed) models_changed();
        status(
            tr("%1 imported into Task Model List").arg(QString::fromStdString(added.name)), 5000);
    } catch (const std::exception& error) {
        if (!import_added && !imported_asset_directory.isEmpty()) {
            QDir(imported_asset_directory).removeRecursively();
        }
        const ErrorInfo failure = describe_error(error, legacy_domain);
        if (log) {
            log(tr("Cannot import model") + ": " + failure.log_text());
        }
        QMessageBox::warning(
            dialog_parent_, tr("Cannot import model"), failure.diagnostic);
    }
}

void ModelActions::export_model(int node_id, const QString& model_id) {
    TaskWorkspaceService service(project_.active_workflow().document.graph, node_id);
    const auto* model = service.find_model(model_id);
    if (!model) return;
    const QString parent = QFileDialog::getExistingDirectory(
        dialog_parent_, tr("Export Task model"), project_.root_directory());
    if (parent.isEmpty()) return;
    try {
        const QString stamp = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss");
        const QString destination = QDir(parent).filePath(
            QString::fromStdString(model->id) + "-" + stamp);
        QTemporaryDir staging(QDir(parent).filePath(".model-export-XXXXXX"));
        if (!staging.isValid()) {
            throw std::runtime_error("cannot create model export directory");
        }
        QJsonArray classes;
        for (const auto& value : model->classes)
            classes.append(QJsonObject{
                {"id", QString::fromStdString(value.id)},
                {"name", QString::fromStdString(value.name)},
                {"mask_value", value.mask_value}});
        QJsonArray weights;
        for (const auto& weight : model->weights) {
            const QFileInfo source(QString::fromStdString(weight.path));
            const QString id = QString::fromStdString(weight.id);
            if (ProjectStorage::validated_relative_path(id, "model weight id") != id || QFileInfo(id).fileName() != id) {
                throw std::runtime_error("model weight id must be a file name");
            }
            const QString filename = id +
                (source.suffix().isEmpty() ? QString{} : "." + source.suffix());
            copy_weight_files(weight.format, source.absoluteFilePath(), QDir(staging.path()).filePath(filename));
            QJsonArray supported_devices;
            const auto device_types = weight.supported_device_types.empty()
                ? jocelin::model::default_supported_devices(weight.format)
                : weight.supported_device_types;
            for (const auto type : device_types)
                supported_devices.append(QString::fromStdString(jocelin::config::to_string(type)));
            QJsonObject weight_object{
                {"id", QString::fromStdString(weight.id)},
                {"format", QString::fromStdString(jocelin::config::to_string(weight.format))},
                {"precision", QString::fromStdString(jocelin::model::to_string(weight.precision))},
                {"role", QString::fromStdString(jocelin::model::to_string(weight.role))},
                {"file", filename},
                {"parent_weight_id", QString::fromStdString(weight.parent_weight_id)},
                {"created_at", QString::fromStdString(weight.created_at)},
                {"supported_devices", supported_devices},
                {"runtime_name", QString::fromStdString(weight.runtime_name)},
                {"runtime_version", QString::fromStdString(weight.runtime_version)},
                {"artifact_version", QString::fromStdString(weight.artifact_version)},
                {"onnx_opset", weight.onnx_opset},
                {"input_signature", QString::fromStdString(weight.input_signature)},
                {"output_signature", QString::fromStdString(weight.output_signature)},
                {"target_architecture", QString::fromStdString(weight.target_architecture)}};
            weight_object.insert("normalization", ModelListStorage::normalization_to_json(weight.normalization, weight.format));
            weight_object.insert("associated_files", ModelWeightAssets::associated_files(weight.format, filename));
            weights.append(weight_object);
        }
        write_json_file(QDir(staging.path()).filePath("model.json"), QJsonObject{
            {"format", "deep_learning_project_model"},
            {"name", QString::fromStdString(model->name)},
            {"created_at", QString::fromStdString(model->created_at)},
            {"task", QString::fromStdString(jocelin::config::to_string(model->task))},
            {"model_index", model->model_index},
            {"model_scale", QString::fromStdString(jocelin::config::to_string(model->model_scale))},
            {"image_width", model->image_width},
            {"image_height", model->image_height},
            {"classes", classes},
            {"metric_name", QString::fromStdString(model->metric_name)},
            {"metric", model->metric},
            {"weights", weights}});
        ProjectStorage::commit_staging(staging.path(), destination);
        status(
            tr("%1 exported to %2").arg(QString::fromStdString(model->name), destination), 5000);
    } catch (const std::exception& error) {
        QMessageBox::warning(
            dialog_parent_, tr("Cannot export model"), QString::fromUtf8(error.what()));
    }
}

void ModelActions::delete_models(int node_id, const QStringList& model_ids, const QString& weight_id,
                                 const ModelWeightSelection& weights) {
    if (!project_.has_storage() || (model_ids.isEmpty() && weights.empty())) {
        return;
    }

    TaskWorkspaceService service(project_.active_workflow().document.graph, node_id, QFileInfo(project_.node_models_directory(node_id)).absolutePath());
    QStringList valid_model_ids;
    QStringList model_names;
    QStringList weight_names;
    ModelWeightSelection valid_weights;
    for (const auto& [model_id, selected_weight_id] : weights) {
        const auto* model = service.find_model(model_id);
        if (!model || !jocelin::model::find_weight(*model, selected_weight_id.toStdString()) ||
            std::find(valid_weights.begin(), valid_weights.end(), std::make_pair(model_id, selected_weight_id)) != valid_weights.end()) {
            continue;
        }
        valid_weights.emplace_back(model_id, selected_weight_id);
        weight_names.push_back(QString::fromStdString(model->name) + " / " + selected_weight_id);
        if (!valid_model_ids.contains(model_id)) {
            valid_model_ids.push_back(model_id);
            model_names.push_back(QString::fromStdString(model->name));
        }
    }
    for (const auto& model_id : model_ids) {
        const auto* model = service.find_model(model_id);
        if (!model || (!weight_id.isEmpty() && !jocelin::model::find_weight(*model, weight_id.toStdString()))) {
            continue;
        }
        valid_model_ids.push_back(model_id);
        model_names.push_back(QString::fromStdString(model->name));
    }
    if (valid_model_ids.isEmpty()) {
        return;
    }

    const QString prompt = !valid_weights.empty()
        ? tr("Permanently delete %1 selected weight branch(es)?\n\n%2\n\nTheir assets and inference results will be deleted. Model rows and other branches will be retained.")
            .arg(valid_weights.size()).arg(weight_names.join("\n"))
        : weight_id.isEmpty()
        ? tr("Permanently delete %1 selected model(s)?\n\n%2\n\nTheir model assets and all associated inference results will be deleted.")
            .arg(valid_model_ids.size()).arg(model_names.join("\n"))
        : tr("Permanently delete weight %1 from %2?\n\nOnly this weight's assets and inference results will be deleted.")
            .arg(weight_id, model_names.join("\n"));
    if (QMessageBox::question(
            dialog_parent_, !valid_weights.empty() || !weight_id.isEmpty() ? tr("Delete Weight") : tr("Delete Model"),
            prompt,
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    try {
        project_.remove_models(node_id, valid_model_ids, weight_id, valid_weights);
        if (models_changed) {
            models_changed();
        }
        status(
            !valid_weights.empty() ? tr("%1 weight branch(es) deleted").arg(valid_weights.size())
                : weight_id.isEmpty() ? tr("%1 model(s) deleted").arg(valid_model_ids.size())
                                : tr("Weight deleted: %1").arg(weight_id), 5000);
    } catch (const std::exception& error) {
        if (models_changed) {
            models_changed();
        }
        QMessageBox::warning(
            dialog_parent_, tr("Cannot save model deletion"), QString::fromUtf8(error.what()));
    }
}

void ModelActions::clear_models(int node_id) {
    if (!project_.has_storage()) return;
    TaskWorkspaceService service(project_.active_workflow().document.graph, node_id, QFileInfo(project_.node_models_directory(node_id)).absolutePath());
    if (service.models().empty()) return;

    if (QMessageBox::question(
            dialog_parent_, tr("Clear Task models"),
            tr("Permanently delete all %1 Task models?\n\nAll model assets and inference results will be deleted.")
                .arg(service.models().size()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    try {
        project_.remove_models(node_id);
        if (models_changed) {
            models_changed();
        }
        status(tr("Task ModelList cleared"), 5000);
    } catch (const std::exception& error) {
        if (models_changed) {
            models_changed();
        }
        QMessageBox::warning(
            dialog_parent_, tr("Cannot save ModelList clear"), QString::fromUtf8(error.what()));
    }
}

} // namespace studio
