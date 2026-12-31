#include "modules/task/application/training/training_fields.h"
#include "modules/model_management/application/model_actions.h"
#include "common/diagnostics/exception.h"
#include "modules/task/integration/storage/model_list_storage.h"
#include "modules/task/integration/storage/model_weight_assets.h"
#include "common/io/json_file_writer.h"
#include "modules/workflow/ui/node_workspace.h"
#include "modules/task/application/catalog/model_spec_catalog.h"
#include "modules/project/storage/project_storage.h"
#include "modules/project/ui/project_operation.h"
#include <exception>
#include "modules/task/application/task_workspace_service.h"
#include <common/model/model_weight_matcher.h>
#include <checkpoint/checkpoint_catalog.h>
#include <infer_network/ov/common/openvino_runtime.h>
#include <QComboBox>
#include <QCheckBox>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QTableWidget>
#include <QPushButton>
#include <QUuid>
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
#include <QMessageBox>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <algorithm>
#include <filesystem>
#include <set>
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

// The class table describes source channel order, not the target Node order.
class ImportClassList final : public QWidget {
public:
    ImportClassList(bool segmentation, const std::vector<jocelin::model::ModelClass>& node_classes,
                    QSpinBox* count, QWidget* parent)
        : QWidget(parent), segmentation_(segmentation), node_classes_(node_classes), count_(count) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        register_ = new QCheckBox(tr("Register model class list"), this);
        register_->setObjectName("importRegisterClasses");
        layout->addWidget(register_);
        details_ = new QWidget(this);
        auto* details_layout = new QVBoxLayout(details_);
        details_layout->setContentsMargins(0, 0, 0, 0);
        auto* use_node = new QPushButton(tr("Use Node classes"), details_);
        use_node->setObjectName("importUseNodeClasses");
        details_layout->addWidget(use_node);
        table_ = new QTableWidget(details_);
        table_->setObjectName("importModelClasses");
        table_->setColumnCount(1);
        table_->setHorizontalHeaderLabels({tr("Class name (output order)")});
        table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table_->setMinimumHeight(150);
        details_layout->addWidget(table_);
        error_ = new QLabel(details_);
        error_->setWordWrap(true);
        details_layout->addWidget(error_);
        layout->addWidget(details_);
        details_->hide();
        connect(register_, &QCheckBox::toggled, this, [this](bool enabled) {
            if (enabled) resize_rows();
            details_->setVisible(enabled);
        });
        connect(count_, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) {
            if (register_->isChecked()) resize_rows();
        });
        connect(use_node, &QPushButton::clicked, this, [this] {
            if (static_cast<int>(node_classes_.size()) != count_->value()) {
                error_->setText(tr("Node class count differs from model output count."));
                return;
            }
            resize_rows();
            for (int i = segmentation_ ? 1 : 0; i < table_->rowCount(); ++i) {
                table_->item(i, 0)->setText(QString::fromStdString(node_classes_[static_cast<size_t>(i)].name));
            }
            error_->clear();
        });
    }

    bool collect(std::vector<jocelin::model::ModelClass>& classes) {
        classes.clear();
        if (!register_->isChecked()) return true;
        std::set<std::string> names;
        for (int i = 0; i < table_->rowCount(); ++i) {
            const std::string name = table_->item(i, 0)->text().trimmed().toStdString();
            if (name.empty() || !names.insert(name).second) {
                error_->setText(tr("Enter a unique, nonempty name for every output class."));
                classes.clear();
                return false;
            }
            const std::string id = segmentation_ && i == 0 ? "background" :
                QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
            classes.push_back({id, name});
        }
        return true;
    }

private:
    void resize_rows() {
        table_->setRowCount(count_->value());
        for (int i = 0; i < table_->rowCount(); ++i) {
            table_->setVerticalHeaderItem(i, new QTableWidgetItem(QString::number(i)));
            if (!table_->item(i, 0)) table_->setItem(i, 0, new QTableWidgetItem);
        }
        if (segmentation_ && table_->rowCount() > 0) {
            auto* background = table_->item(0, 0);
            background->setText(QStringLiteral("background"));
            background->setFlags(background->flags() & ~Qt::ItemIsEditable);
        }
        error_->clear();
    }

    bool segmentation_;
    std::vector<jocelin::model::ModelClass> node_classes_;
    QSpinBox* count_;
    QCheckBox* register_;
    QWidget* details_;
    QTableWidget* table_;
    QLabel* error_;
};

void remove_with_progress(ProjectManager& project, QWidget& parent, const QString& message,
                          int node_id, const QStringList& ids = {}, const QString& weight = {},
                          const ModelWeightSelection& weights = {}) {
    std::exception_ptr failure;
    run_project_operation(project, parent, message, [node_id, ids, weight, weights, &failure](ProjectManager& candidate) {
        try {
            candidate.remove_models(node_id, ids, weight, weights);
        } catch (...) {
            // Deletions already completed on disk cannot be rolled back. Publish the
            // updated list before reporting a later deletion or project save failure.
            failure = std::current_exception();
        }
    });
    if (failure) {
        std::rethrow_exception(failure);
    }
}

} // namespace

ModelActions::ModelActions(ProjectManager& project, QWidget* parent)
    : QObject(parent), project_(project), dialog_parent_(parent) {}

void ModelActions::mount(NodeWorkspace& workspace) {
    workspace.import_model_requested = [this](int id) { import_model(id); };
    workspace.export_model_requested = [this](int id, const ModelWeightSelection& weights) { export_model(id, weights); };
    workspace.rename_model_requested = [this](int id, const QString& model) { rename_model(id, model); };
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
                value.value("name").toString().toStdString()});
        }
        std::set<std::string> class_ids;
        std::set<std::string> class_names;
        const bool manifest_has_class_space = !classes.empty() && std::all_of(classes.begin(), classes.end(),
            [&](const auto& entry) {
                return !entry.id.empty() && !entry.name.empty() &&
                    class_ids.insert(entry.id).second && class_names.insert(entry.name).second;
            });
        config.num_classes = static_cast<int>(manifest_has_class_space ? classes.size() : task_service.binding().classes.size());
        if (inference_package && config.tool_type == jocelin::config::ToolType::Cls && classes.empty()) {
            throw std::runtime_error("OpenVINO classification model package requires classes");
        }
        const int declared_class_channels = config.num_classes;
        bool class_list_confirmed = false;
        std::optional<jocelin::checkpoint::CheckpointMetadata> metadata;
        if (!inference_package) {
            try {
                metadata = jocelin::checkpoint::inspect_checkpoint(libtorch->source_path.toStdString());
            } catch (const std::exception&) {
                // External state dictionaries need not carry project metadata.
            }
        }
        if (manifest_spec) {
            config.tool_type = jocelin::config::tool_type_from_string(object.value("task").toString().toStdString());
            std::string stored_scale = object.value("model_scale").toString().toStdString();
            config.model_index = object.value("model_index").toInt(-1);
            migrate_ad_spec(object.value("task").toString().toStdString(), stored_scale, config.model_index);
            config.model_scale = jocelin::config::model_scale_from_string(stored_scale);
            config.image_width = object.value("image_width").toInt(config.image_width);
            config.image_height = object.value("image_height").toInt(config.image_height);
        }
        if (metadata) {
            if (manifest_spec && (config.tool_type != metadata->tool_type ||
                                  config.model_scale != metadata->model_scale ||
                                  config.model_index != metadata->model_index)) {
                throw std::runtime_error("model package spec does not match its LibTorch checkpoint");
            }
            config.tool_type = metadata->tool_type;
            config.model_index = metadata->model_index;
            config.model_scale = metadata->model_scale;
            config.image_width = metadata->image_width;
            config.image_height = metadata->image_height;
            config.num_classes = metadata->num_classes;
            std::copy(metadata->mean.begin(), metadata->mean.end(), config.mean);
            std::copy(metadata->std.begin(), metadata->std.end(), config.std);
        } else if (!manifest_spec) {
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
                if (task.model_scale == option.scale && task.model_index == option.index) {
                    spec->setCurrentIndex(spec->count() - 1);
                }
            }
            QSpinBox* width = nullptr;
            QSpinBox* height = nullptr;
            QSpinBox* count = nullptr;
            QComboBox* canvas_size = nullptr;
            layout->addRow(tr("Target model"), spec);
            if (detection) {
                canvas_size = new QComboBox(&dialog);
                canvas_size->setObjectName("importOdCanvasSize");
                for (const int size : detection_input_sizes) {
                    canvas_size->addItem(tr("%1 × %1").arg(size), size);
                }
                const int selected_size = canvas_size->findData(config.image_width);
                canvas_size->setCurrentIndex(selected_size >= 0 ? selected_size : 1);
                layout->addRow(tr("Input size"), canvas_size);
            } else {
                width = new QSpinBox(&dialog);
                height = new QSpinBox(&dialog);
                width->setObjectName("importImageWidth");
                height->setObjectName("importImageHeight");
                width->setRange(1, task.task == "cls" ? 1024 : 65536);
                height->setRange(1, task.task == "cls" ? 1024 : 65536);
                width->setValue(config.image_width);
                height->setValue(config.image_height);
                layout->addRow(tr("Input width"), width);
                layout->addRow(tr("Input height"), height);
            }
            count = new QSpinBox(&dialog);
            count->setObjectName("importClassCount");
            count->setRange(detection ? 1 : 2, task.task == "sg" ? 256 : 65536);
            count->setValue(std::max(2, config.num_classes));
            layout->addRow(task.task == "sg" ? tr("Output classes (including background)") : tr("Output classes"), count);
            QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            ImportClassList* class_list = new ImportClassList(task.task == "sg", task_service.training_classes(), count, &dialog);
            layout->addRow(class_list);
            layout->addRow(buttons);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
                if (class_list->collect(classes)) {
                    class_list_confirmed = true;
                    dialog.accept();
                }
            });
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (dialog.exec() != QDialog::Accepted) {
                return;
            }
            config.model_index = spec->currentData().toInt();
            config.model_scale = jocelin::config::model_scale_from_string(spec->currentData(Qt::UserRole + 1).toString().toStdString());
            if (detection) {
                config.image_width = config.image_height = canvas_size->currentData().toInt();
            } else {
                config.image_width = width->value();
                config.image_height = height->value();
            }
            config.num_classes = count->value();
        }
        config.normalize = metadata ? metadata->normalize : task_service.binding().preprocessing.normalize;
        const auto imported_task = jocelin::config::to_string(config.tool_type);
        if (imported_task != task.task)
            throw std::runtime_error("imported model belongs to a different task repository");
        const std::string imported_scale = jocelin::config::to_string(config.model_scale);
        if (!supports_model_spec(imported_task, imported_scale, config.model_index)) {
            throw std::runtime_error("imported model spec is not registered for this task");
        }
        const bool package_class_space = manifest_spec && manifest_has_class_space &&
            declared_class_channels == config.num_classes &&
            (task.task != "sg" || classes.front().name == "background");
        if (!class_list_confirmed && !package_class_space && (metadata || manifest_spec) && !inference_package) {
            QDialog dialog(dialog_parent_);
            dialog.setObjectName("importModelClassDialog");
            dialog.setWindowTitle(tr("Model class list"));
            auto* layout = new QFormLayout(&dialog);
            auto* count = new QSpinBox(&dialog);
            count->setRange(1, std::max(1, config.num_classes));
            count->setValue(config.num_classes);
            count->setEnabled(false);
            layout->addRow(tr("Output classes"), count);
            auto* class_list = new ImportClassList(task.task == "sg", task_service.training_classes(), count, &dialog);
            layout->addRow(class_list);
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            layout->addRow(buttons);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
                if (class_list->collect(classes)) {
                    class_list_confirmed = true;
                    dialog.accept();
                }
            });
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (dialog.exec() != QDialog::Accepted) return;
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
        model.imported_from_software_training = manifest_spec && object.value("software_trained").toBool();
        if (class_list_confirmed || package_class_space) {
            model.classes = std::move(classes);
        }
        for (const auto& weight : import_weights) {
            const QFileInfo source_info(weight.source_path);
            const bool native = weight.format == jocelin::config::WeightType::LibTorch;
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
                    config, weight.source_path.toStdString(), destination.toStdString());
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

void ModelActions::export_model(int node_id, const ModelWeightSelection& selection) {
    TaskWorkspaceService service(project_.active_workflow().document.graph, node_id);
    QMap<QString, QSet<QString>> groups;
    for (const auto& [model_id, weight_id] : selection) {
        groups[model_id].insert(weight_id);
    }
    if (groups.isEmpty()) {
        return;
    }
    const QString parent = QFileDialog::getExistingDirectory(
        dialog_parent_, tr("Export Task model"), project_.root_directory());
    if (parent.isEmpty()) return;
    QStringList failures;
    for (auto group = groups.cbegin(); group != groups.cend(); ++group) {
        const auto* model = service.find_model(group.key());
        if (!model) {
            failures.append(group.key());
            continue;
        }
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
                    {"name", QString::fromStdString(value.name)}});
            QJsonArray weights;
            for (const auto& weight : model->weights) {
                if (!group.value().contains(QString::fromStdString(weight.id))) {
                    continue;
                }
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
                {"software_trained", model->creation_mode != jocelin::model::ModelCreationMode::Import ||
                    model->imported_from_software_training},
                {"metric_name", QString::fromStdString(model->metric_name)},
                {"metric", model->metric},
                {"weights", weights}});
            ProjectStorage::commit_staging(staging.path(), destination);
            status(
                tr("%1 exported to %2").arg(QString::fromStdString(model->name), destination), 5000);
        } catch (const std::exception& error) {
            failures.append(group.key() + " · " + QString::fromUtf8(error.what()));
        }
    }
    if (!failures.empty()) {
        QMessageBox::warning(dialog_parent_, tr("Cannot export model"), failures.join("\n"));
    }
}

void ModelActions::rename_model(int node_id, const QString& model_id) {
    TaskWorkspaceService service(project_.active_workflow().document.graph, node_id);
    const auto* current = service.find_model(model_id);
    if (!current) {
        return;
    }
    bool accepted = false;
    const QString name = QInputDialog::getText(
        dialog_parent_, tr("Rename model"), tr("Model name"), QLineEdit::Normal,
        QString::fromStdString(current->name), &accepted).trimmed();
    if (!accepted) {
        return;
    }
    if (name.isEmpty()) {
        QMessageBox::warning(dialog_parent_, tr("Rename model"), tr("Model name cannot be empty."));
        return;
    }

    auto* model = service.find_model(model_id);
    if (!model || name == QString::fromStdString(model->name)) {
        return;
    }
    const std::string previous = model->name;
    model->name = name.toStdString();
    try {
        const QString node_directory = QFileInfo(project_.node_models_directory(node_id)).absolutePath();
        ModelListStorage::save(ModelListStorage::serialize(service.task().model_list, project_.root_directory()),
                               node_directory);
    } catch (const std::exception& error) {
        model->name = previous;
        QMessageBox::warning(dialog_parent_, tr("Cannot rename model"), QString::fromUtf8(error.what()));
        return;
    }
    if (models_changed) {
        models_changed();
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
        ? tr("Permanently delete %1 selected weight branch(es)?\n\n%2\n\nTheir assets and inference results will be deleted. Deleting the last weight also deletes its model and all associated assets.")
            .arg(valid_weights.size()).arg(weight_names.join("\n"))
        : weight_id.isEmpty()
        ? tr("Permanently delete %1 selected model(s)?\n\n%2\n\nTheir model assets and all associated inference results will be deleted.")
            .arg(valid_model_ids.size()).arg(model_names.join("\n"))
        : tr("Permanently delete weight %1 from %2?\n\nThis deletes the weight and its inference results. Deleting the last weight also deletes the model and all associated assets.")
            .arg(weight_id, model_names.join("\n"));
    if (QMessageBox::question(
            dialog_parent_, !valid_weights.empty() || !weight_id.isEmpty() ? tr("Delete Weight") : tr("Delete Model"),
            prompt,
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    try {
        const QString message = valid_weights.empty() && weight_id.isEmpty()
            ? tr("Deleting models…") : tr("Deleting weights…");
        remove_with_progress(project_, *dialog_parent_, message, node_id, valid_model_ids, weight_id, valid_weights);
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
        remove_with_progress(project_, *dialog_parent_, tr("Clearing models…"), node_id);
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
