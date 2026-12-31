#include "model_grid_interaction.h"
#include "modules/execution/application/execution_module.h"
#include "modules/model_management/application/model_actions.h"
#include "modules/task/integration/storage/model_weight_assets.h"
#include "modules/workflow/ui/node_workspace.h"
#include "modules/project/application/project_manager.h"
#include "modules/project/storage/project_storage.h"
#include "modules/task/application/task_workspace_service.h"
#include "common/ui/ui_theme.h"
#include "modules/model_management/ui/weight_conversion_popup.h"

#include <checkpoint/checkpoint_catalog.h>
#include <common/processor/mat_processing.h>
#include <classification/cls_model_factory.h>
#include <inference/inference_service.h>
#include <segmentation/sg_model_factory.h>

#include <ATen/Parallel.h>
#include <torch/torch.h>

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QCheckBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

jocelin::inference::InferenceReport predict(const studio::InferenceInputs& inputs) {
    jocelin::inference::Inference job(inputs.request);
    return job.infer(inputs.samples);
}

void require_same_result(const jocelin::inference::InferenceReport& expected,
                         const jocelin::inference::InferenceReport& actual) {
    require(expected.index() == actual.index(), "conversion changed the task result type");
    if (const auto* classification = std::get_if<jocelin::result::cls::ClsInferenceResult>(&expected)) {
        const auto& converted = std::get<jocelin::result::cls::ClsInferenceResult>(actual);
        require(classification->samples.size() == 1 && converted.samples.size() == 1,
                "classification did not produce a result for the input image");
        const auto& source = classification->samples.front();
        const auto& result = converted.samples.front();
        require(source.predicted_class == result.predicted_class &&
                source.probabilities.size() == result.probabilities.size(), "classification prediction changed");
        for (size_t index = 0; index < source.probabilities.size(); ++index) {
            require(std::abs(source.probabilities[index] - result.probabilities[index]) < 1e-4,
                    "classification probabilities changed");
        }
    } else {
        const auto& segmentation = std::get<jocelin::result::sg::SgInferenceResult>(expected);
        const auto& converted = std::get<jocelin::result::sg::SgInferenceResult>(actual);
        require(segmentation.samples.size() == 1 && converted.samples.size() == 1,
                "segmentation did not produce a result for the input image");
        const auto& source = segmentation.samples.front();
        const auto& result = converted.samples.front();
        // Whole-image inference saves the mask and releases both dense matrices.
        const cv::Mat original = jocelin::processor::read_image_file(source.mask_path, cv::IMREAD_UNCHANGED);
        const cv::Mat restored = jocelin::processor::read_image_file(result.mask_path, cv::IMREAD_UNCHANGED);
        require(!original.empty() && original.size() == restored.size() && original.type() == restored.type(),
                "segmentation masks are missing or have different dimensions");
        const int different = cv::countNonZero(original != restored);
        std::cout << "Differing labels: " << different << "/" << original.total()
                  << ", mean confidence error: " << std::abs(source.mean_confidence - result.mean_confidence) << std::endl;
        require(different == 0, "segmentation changed the mask in original image coordinates");
        require(std::abs(source.mean_confidence - result.mean_confidence) < 1e-4 &&
                source.components.size() == result.components.size(), "segmentation components or confidence changed");
        for (size_t i = 0; i < source.components.size(); ++i) {
            require(std::abs(source.components[i].confidence - result.components[i].confidence) < 1e-4,
                    "segmentation component confidence changed");
        }
    }
}

} // namespace

int main(int argc, char** argv) try {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    studio::apply_ui_theme(app);
    at::set_num_threads(1);
    torch::manual_seed(42);
    using jocelin::config::ModelScale;
    using jocelin::config::ToolType;
    using jocelin::config::WeightType;
    struct Scenario {
        ToolType task;
        int index;
        ModelScale scale;
        bool normalize;
        bool project_actions;
        WeightType target = WeightType::Onnx;
    };
    std::vector<Scenario> scenarios{
        {ToolType::Cls, 0, ModelScale::N, true, true},
        {ToolType::Cls, 0, ModelScale::N, false, false},
        {ToolType::Cls, 0, ModelScale::S, true, false},
        {ToolType::Sg, 0, ModelScale::S, true, false},
        {ToolType::Sg, 0, ModelScale::M, true, false},
    };
    const auto capabilities = jocelin::runtime::available_runtime_capabilities();
    const bool openvino_available = capabilities.openvino_cpu_runtime_available;
    if (openvino_available) {
        scenarios.push_back({ToolType::Cls, 0, ModelScale::N, true, true, WeightType::OpenVino});
        scenarios.push_back({ToolType::Sg, 0, ModelScale::S, false, true, WeightType::OpenVino});
    }
    const auto gpu = std::find_if(capabilities.devices.begin(), capabilities.devices.end(), [](const auto& device) {
        return jocelin::config::is_gpu(device);
    });
    const bool tensorrt_available = jocelin::runtime::runtime_supports_device(
        WeightType::TensorRt, jocelin::config::DeviceType::Gpu, capabilities);
    const bool cuda_available = gpu != capabilities.devices.end() &&
        jocelin::runtime::runtime_supports_device(WeightType::Onnx, gpu->type, capabilities);
    if (app.arguments().contains("--tensorrt")) {
        require(tensorrt_available && gpu != capabilities.devices.end(), "TensorRT GPU unavailable");
        scenarios = {{ToolType::Sg, 1, ModelScale::M, true, false, WeightType::TensorRt}};
    }
    for (const auto& scenario : scenarios) {
        const bool normalize = scenario.normalize;
        const bool classification = scenario.task == ToolType::Cls;
        const bool openvino = scenario.target == WeightType::OpenVino;
        const bool tensorrt = scenario.target == WeightType::TensorRt;
        const std::string base_weight_id = jocelin::config::to_string(scenario.target) + "_fp32";
        const std::string repeated_id = base_weight_id + (openvino ? "_3" : "_2");
        const QString format_name = QString::fromStdString(jocelin::config::to_string(scenario.target));
        QTemporaryDir temporary;
        require(temporary.isValid(), "cannot create conversion fixture");

        studio::ProjectManager project;
        project.new_project("Conversion");
        studio::WorkflowGraph& graph = project.active_workflow().document.graph;
        const int node = graph.add_task_node({classification ? "cls" : "sg"});
        const int dataset = graph.add_node(studio::NodeKind::DatasetInput);
        const QString image_path = temporary.filePath("input.png");
        QImage image(224, 256, QImage::Format_RGB888);
        image.fill(Qt::white);
        require(image.save(image_path), "cannot create input image");
        std::get<studio::DatasetConfig>(graph.node(dataset).config).items = {
            {image_path.toStdString(), {}, true, "sample"}};
        graph.connect(dataset, 0, node, 0);
        project.active_workflow().document.positions[node] = {0, 0};
        project.active_workflow().document.positions[dataset] = {-200, 0};
        project.save_project(temporary.filePath(QString::fromUtf8("项目")));

        const QString model_directory = QDir(project.node_models_directory(node)).filePath("fixture");
        require(QDir().mkpath(model_directory), "cannot create model directory");
        const QString checkpoint = QDir(model_directory).filePath(QString::fromUtf8("源权重.pt"));
        jocelin::config::AiConfig config;
        config.tool_type = scenario.task;
        config.model_index = scenario.index;
        config.model_scale = scenario.scale;
        config.image_width = classification ? 64 : 128;
        config.image_height = 64;
        config.num_classes = 2;
        config.normalize = normalize;
        config.mean[0] = 0.12345679f;
        config.mean[1] = 0.3456789f;
        config.mean[2] = 0.654321f;
        config.std[0] = 0.32198765f;
        config.std[1] = 1.2345679f;
        config.std[2] = 0.7777778f;
        std::cout << "Verifying " << config.model_spec() << " " << format_name.toStdString()
                  << " normalize=" << normalize << std::endl;
        {
            const std::shared_ptr<torch::nn::Module> network = classification
                ? std::static_pointer_cast<torch::nn::Module>(jocelin::cls_net::make_cls_model(config))
                : std::static_pointer_cast<torch::nn::Module>(jocelin::seg_net::make_sg_model(config));
            if (classification && scenario.index == 2) {
                torch::NoGradGuard guard;
                for (const auto& parameter : network->named_parameters(true)) {
                    torch::Tensor tensor = parameter.value();
                    if (tensor.dim() == 4) {
                        tensor.fill_(1.0f / static_cast<float>(tensor.size(1) * tensor.size(2) * tensor.size(3)));
                    } else if (tensor.dim() == 1) {
                        tensor.fill_(parameter.key().find(".weight") != std::string::npos ? 1.0f : 0.0f);
                    } else if (tensor.dim() == 2) {
                        tensor[0].fill_(0.001f);
                        tensor[1].fill_(-0.001f);
                    }
                }
            }
            torch::serialize::OutputArchive archive;
            network->save(archive);
            jocelin::checkpoint::write_training_metadata(archive, config, 0, {}, {});
            std::ofstream stream(std::filesystem::u8path(checkpoint.toStdString()), std::ios::binary);
            require(stream.is_open(), "cannot create checkpoint");
            archive.save_to(stream);
        }

        studio::ProjectModel model;
        model.training_run_id = "fixture";
        model.created_at = "2026-01-01T00:00:00Z";
        model.task = config.tool_type;
        model.model_index = config.model_index;
        model.model_scale = config.model_scale;
        model.image_width = config.image_width;
        model.image_height = config.image_height;
        model.asset_directory = model_directory.toStdString();
        studio::TaskWorkspaceService service(graph, node);
        service.add_class("One");
        if (classification) {
            service.add_class("Two");
        }
        model.classes = service.training_classes();
        jocelin::model::ModelWeight source;
        source.id = "libtorch_fp32";
        source.path = checkpoint.toStdString();
        source.created_at = model.created_at;
        model.weights.push_back(source);
        source.id = "alternate";
        source.role = jocelin::model::WeightRole::Inference;
        source.supported_device_types = {jocelin::config::DeviceType::Cpu};
        model.weights.push_back(source);
        if (scenario.project_actions) {
            studio::ProjectModel unsupported = model;
            unsupported.model_index = -1;
            studio::WeightConversionPopup card(unsupported, source);
            QPushButton* unavailable = card.findChild<QPushButton*>("weightConversionConfirm");
            require(unavailable && !unavailable->isEnabled(), "unsupported model offered ONNX conversion");
            QPushButton* unsupported_openvino = card.findChild<QPushButton*>("weightConversionOpenVino");
            require(unsupported_openvino, "OpenVINO conversion choice is missing");
            unsupported_openvino->click();
            require(!unavailable->isEnabled(), "unsupported model offered OpenVINO conversion");
        }
        const studio::ProjectModel added = service.add_model(model);
        const QString model_id = QString::fromStdString(added.id);
        project.mark_active_dirty();
        project.save_project();

        QWidget host;
        studio::NodeWorkspace workspace(&host);
        studio::ExecutionModule execution(project, workspace, &host);
        QString error_log;
        bool locked = false;
        execution.editing_changed = [&](bool enabled) { locked = !enabled; };
        execution.log = [&](const QString& text) {
            if (text.startsWith("Weight conversion failed:") || text.startsWith("Inference failed:")) {
                error_log = text;
            }
        };
        execution.status = [](const QString&, int) {};
        execution.show_log = [] {};
        execution.runtime_status = [](const QString&, const char*) {};
        QEventLoop completed;
        execution.changed = [&] { completed.quit(); };
        workspace.edit_node(&graph, node, {});
        if (scenario.project_actions || tensorrt) {
            host.resize(1280, 800);
            workspace.resize(1280, 800);
            host.show();
            workspace.show();
            workspace.show_inference();
            QApplication::processEvents();

            QWidget* training = workspace.findChild<QWidget*>("trainingProjectModelBrowser");
            QWidget* browser = workspace.findChild<QWidget*>("inferenceProjectModelBrowser");
            require(training && browser, "model browser missing");
            QTreeWidget* list = browser->findChild<QTreeWidget*>("projectModelBrowserList");
            require(list && list->topLevelItemCount() == 1, "model row is missing");
            QToolButton* convert = browser->findChild<QToolButton*>("projectModelConvertButton");
            model_grid::click(list, 0, 1, Qt::NoModifier, "alternate");
            require(convert && !convert->isEnabled(), "conversion available on a Cell");
            model_grid::click(list, 0, 0);
            require(convert->isEnabled(), "conversion unavailable on a Row");
            bool card_ok = false;
            QTimer::singleShot(0, [&] {
                QDialog* popup = qobject_cast<QDialog*>(QApplication::activePopupWidget());
                if (!popup) {
                    return;
                }
                QPushButton* onnx = popup->findChild<QPushButton*>("weightConversionOnnx");
                QPushButton* trt = popup->findChild<QPushButton*>("weightConversionTensorRt");
                QPushButton* ov = popup->findChild<QPushButton*>("weightConversionOpenVino");
                QPushButton* cpu = popup->findChild<QPushButton*>("weightConversionCpu");
                QPushButton* gpu = popup->findChild<QPushButton*>("weightConversionGpu");
                QPushButton* confirm = popup->findChild<QPushButton*>("weightConversionConfirm");
                QWidget* devices = popup->findChild<QWidget*>("weightConversionDevices");
                if (!onnx || !trt || !ov || !cpu || !gpu || !confirm || !devices) {
                    popup->reject();
                    return;
                }
                card_ok = tensorrt || (onnx->isChecked() && devices->isHidden() && confirm->isEnabled());
                trt->click();
                card_ok = card_ok && !devices->isHidden() && cpu->isHidden() && gpu->isChecked() &&
                    confirm->isEnabled() == tensorrt_available;
                if (tensorrt) {
                    if (card_ok && confirm->isEnabled()) {
                        confirm->click();
                    } else {
                        popup->reject();
                    }
                    return;
                }
                ov->click();
                card_ok = card_ok && !devices->isHidden() && cpu->isChecked() && !cpu->isEnabled() &&
                    gpu->isHidden() && confirm->isEnabled() == openvino_available;
                if (!openvino) {
                    onnx->click();
                    card_ok = card_ok && devices->isHidden() && confirm->isEnabled();
                }
                if (card_ok && confirm->isEnabled()) {
                    confirm->click();
                } else {
                    popup->reject();
                }
            });
            convert->click();
            require(card_ok && locked && execution.is_running(), "conversion card or startup lock failed");
        } else {
            execution.start_weight_conversion(node, model_id, "alternate", scenario.target);
            require(locked && execution.is_running(), "conversion did not start");
        }
        QTimer::singleShot(120000, &completed, &QEventLoop::quit);
        completed.exec();
        if (!error_log.isEmpty()) {
            throw std::runtime_error(error_log.toStdString());
        }
        require(!execution.is_running() && !locked, "conversion did not unlock");
        const studio::ProjectModel* current = service.find_model(model_id);
        const jocelin::model::ModelWeight* result = current
            ? jocelin::model::find_weight(*current, base_weight_id) : nullptr;
        require(result && result->normalization && result->normalization->normalize == normalize &&
                result->normalization->mean[0] == config.mean[0] && result->normalization->std[2] == config.std[2] &&
                result->parent_weight_id == "alternate" &&
                result->role == jocelin::model::WeightRole::Inference &&
                result->format == scenario.target && (scenario.target != WeightType::Onnx || result->onnx_opset == 18) &&
                jocelin::model::find_training_weight(*current) &&
                jocelin::model::find_training_weight(*current)->id == "libtorch_fp32" &&
                studio::ModelWeightAssets::missing(*result).isEmpty(),
                "conversion did not register the selected source as an inference branch");
        const jocelin::model::ModelWeight converted = *result;

        const jocelin::model::ModelWeight* training_weight = jocelin::model::find_training_weight(*current);
        const auto source_request = service.build_inference_request(jocelin::config::cpu_device(), *current,
            *training_weight, temporary.filePath("libtorch_inference").toStdString());
        const auto source_report = predict(source_request);

        const QString orphan_bin = QDir(model_directory).filePath("openvino_fp32_2.bin");
        if (scenario.project_actions) {
            QComboBox* device_type = workspace.findChild<QComboBox*>("inferenceDeviceType");
            QPushButton* infer = workspace.findChild<QPushButton*>("inferenceStartButton");
            QWidget* browser = workspace.findChild<QWidget*>("inferenceProjectModelBrowser");
            QTreeWidget* list = browser ? browser->findChild<QTreeWidget*>("projectModelBrowserList") : nullptr;
            require(device_type && infer && list && device_type->findData("cpu") >= 0, "CPU inference is unavailable");
            if (cuda_available) {
                const int gpu_index = device_type->findData("gpu");
                require(gpu_index >= 0, "CUDA is absent from the device choices");
                device_type->setCurrentIndex(gpu_index);
            }
            model_grid::click(list, 0, openvino ? 3 : 2);
            if (openvino) {
                require(device_type->currentData().toString() == "cpu" && device_type->findData("gpu") < 0 && infer->isEnabled(),
                        "OpenVINO did not select CPU and enable Infer after CUDA was selected");
            } else if (cuda_available) {
                require(device_type->currentData().toString() == "gpu" && infer->isEnabled(),
                        "ONNX did not retain the selected CUDA device");
            }
            require(infer->isEnabled(), "checked converted branch is not runnable");
            infer->click();
            require(locked && execution.is_running(), "checked converted branch did not start inference");
            completed.exec();
            require(!locked && !execution.is_running() && error_log.isEmpty(), "converted branch inference failed");
            const QString converted_id = QString::fromStdString(base_weight_id);
            const studio::InferenceResultSet* first_result = service.inference_result(model_id, converted_id);
            require(first_result && !first_result->samples.empty(), "converted branch did not save its result");
            const QString first_path = QDir(QString::fromStdString(first_result->result_directory)).filePath("result.json");
            const auto first_contents = studio::ProjectStorage::read(first_path);

            workspace.show_inference();
            require(list->selectionModel()->isSelected(list->model()->index(0, openvino ? 3 : 2)),
                    "finished inference lost the selected branch");
            model_grid::key(list, Qt::Key_Escape);
            if (cuda_available) {
                require(device_type->currentData().toString() == "gpu" && jocelin::config::is_gpu(service.task().device),
                        "running the converted branch changed the user's CUDA preference");
            }
            model_grid::click(list, 0, 1, Qt::NoModifier, "alternate");
            require(device_type->currentData().toString() == "cpu" && device_type->findData("gpu") < 0 && infer->isEnabled(),
                    "CPU-only LibTorch branch did not select CPU and enable Infer");
            infer->click();
            require(locked && execution.is_running(), "checked LibTorch branch did not start inference");
            completed.exec();
            require(!locked && !execution.is_running() && error_log.isEmpty() &&
                    service.inference_result(model_id, "alternate") &&
                    studio::ProjectStorage::read(first_path) == first_contents,
                    "LibTorch inference did not preserve the converted branch result");
            if (openvino) {
                studio::ProjectStorage::write_atomic(orphan_bin, "reserved BIN");
            }
            execution.start_weight_conversion(node, model_id, "libtorch_fp32", scenario.target);
            require(execution.is_running(), "second conversion did not start");
            completed.exec();
            require(!execution.is_running() && error_log.isEmpty(), "second conversion failed");
            current = service.find_model(model_id);
            require(jocelin::model::find_weight(*current, repeated_id) &&
                    studio::ModelWeightAssets::missing(converted).isEmpty(),
                    "repeated conversion overwrote an existing branch");
        }

        studio::ProjectManager reopened;
        require(reopened.open_project(project.project_file()).empty(), "converted project has missing assets");
        studio::TaskWorkspaceService restored(reopened.active_workflow().document.graph, node);
        const studio::ProjectModel* saved = restored.find_model(model_id);
        if (scenario.project_actions) {
            require(restored.inference_result(model_id, QString::fromStdString(base_weight_id)) &&
                    restored.inference_result(model_id, "alternate") &&
                    !restored.inference_result(model_id, "libtorch_fp32"),
                    "results from checked branches did not reopen independently");
        }
        const jocelin::model::ModelWeight* saved_weight = saved
            ? jocelin::model::find_weight(*saved, base_weight_id) : nullptr;
        require(saved_weight && saved_weight->parent_weight_id == "alternate" && (scenario.target != WeightType::Onnx || saved_weight->onnx_opset == 18) &&
                saved_weight->normalization && saved_weight->normalization->normalize == normalize &&
                saved_weight->normalization->mean == converted.normalization->mean &&
                saved_weight->normalization->std == converted.normalization->std,
                "converted branch did not survive project reopening");
        const auto infer_restored = [&](const jocelin::config::Device& device, const QString& folder) {
            const auto request = restored.build_inference_request(device, *saved, *saved_weight,
                temporary.filePath(folder).toStdString());
            jocelin::inference::Inference job(request.request);
            auto report = job.infer(request.samples);
            require(job.device() == device,
                    "converted inference did not use the selected device");
            return report;
        };
        if (tensorrt) {
            require(!saved_weight->target_architecture.empty() &&
                    QFileInfo(QString::fromStdString(saved_weight->path)).suffix() == "engine",
                    "TensorRT engine or architecture missing");
            const auto gpu_report = infer_restored(*gpu, "tensorrt_cuda");
            require_same_result(source_report, gpu_report);
            std::cout << "TensorRT conversion, reopen and CUDA inference passed for " << config.model_spec() << std::endl;
            continue;
        }
        const auto cpu_report = infer_restored(jocelin::config::cpu_device(), "converted_cpu");
        require_same_result(source_report, cpu_report);
        if (cuda_available && !openvino) {
            require_same_result(cpu_report, infer_restored(*gpu, "onnx_cuda"));
            std::cout << "CUDA inference passed for " << config.model_spec() << '\n';
        }
        if (!scenario.project_actions) {
            continue;
        }
        require(jocelin::model::find_weight(*saved, repeated_id), "second converted branch did not reopen");

        const QString bad_path = QDir(model_directory).filePath("invalid.pt");
        QFile bad_file(bad_path);
        require(bad_file.open(QIODevice::WriteOnly), "cannot create invalid checkpoint fixture");
        bad_file.write("invalid");
        bad_file.close();
        model.training_run_id = "invalid";
        model.weights.resize(1);
        model.weights.front().path = bad_path.toStdString();
        const studio::ProjectModel invalid = service.add_model(model);
        project.mark_active_dirty();
        project.save_project();
        execution.start_weight_conversion(node, QString::fromStdString(invalid.id), "libtorch_fp32", scenario.target);
        require(execution.is_running(), "invalid checkpoint did not reach the worker");
        completed.exec();
        const QString failed_output = QDir(model_directory).filePath(openvino ? "openvino_fp32_4.xml" : "onnx_fp32_3.onnx");
        const QStringList failed_assets = studio::ModelWeightAssets::files(scenario.target, failed_output);
        require(!execution.is_running() && !locked && !error_log.isEmpty() &&
                service.find_model(QString::fromStdString(invalid.id))->weights.size() == 1 &&
                std::none_of(failed_assets.begin(), failed_assets.end(), [](const QString& path) { return QFileInfo::exists(path); }),
                "failed conversion registered or left an output branch");
        if (openvino) {
            require(studio::ProjectStorage::read(orphan_bin) == "reserved BIN" && QFile::remove(orphan_bin),
                    "OpenVINO conversion overwrote the existing BIN");
        }
        for (QMessageBox* message : host.findChildren<QMessageBox*>()) {
            message->accept();
        }
        studio::ModelActions models(project, &host);
        models.log = [](const QString&) {};
        models.status = [](const QString&, int) {};
        models.models_changed = [] {};
        QString selected_path;
        QString dialog_error;
        QTimer file_dialogs;
        QObject::connect(&file_dialogs, &QTimer::timeout, [&] {
            QFileDialog* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (dialog) {
                dialog->findChild<QLineEdit*>("fileNameEdit")->setText(selected_path);
                QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
            } else if (QMessageBox* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                dialog_error = message->text();
                message->accept();
            }
        });
        const auto export_bundle = [&](studio::ModelActions& actions, const studio::ProjectModel& entry, const QString& directory) {
            require(QDir().mkpath(directory), "cannot create model export directory");
            selected_path = directory;
            dialog_error.clear();
            file_dialogs.start(5);
            studio::ModelWeightSelection selected_weights;
            for (const auto& weight : entry.weights) {
                selected_weights.emplace_back(model_id, QString::fromStdString(weight.id));
            }
            actions.export_model(node, selected_weights);
            file_dialogs.stop();
            const QStringList bundles = QDir(directory).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            require(dialog_error.isEmpty() && bundles.size() == 1, "model bundle export failed");
            return QDir(QDir(directory).filePath(bundles.front())).filePath("model.json");
        };
        selected_path = export_bundle(models, *service.find_model(model_id), temporary.filePath("exports"));
        file_dialogs.start(5);
        models.import_model(node);
        file_dialogs.stop();
        require(dialog_error.isEmpty(), "model bundle import failed");
        const studio::ProjectModel& imported = service.models().back();
        const jocelin::model::ModelWeight* imported_weight = jocelin::model::find_weight(imported, converted.id);
        require(imported_weight && imported_weight->normalization &&
                imported_weight->normalization->normalize == normalize &&
                imported_weight->normalization->mean == converted.normalization->mean &&
                imported_weight->normalization->std == converted.normalization->std,
                "model bundle lost converted weight normalization");
        const auto imported_request = service.build_inference_request(jocelin::config::cpu_device(), imported,
            *imported_weight, temporary.filePath("imported_inference").toStdString());
        const auto imported_report = predict(imported_request);
        require_same_result(source_report, imported_report);
        QFile bundle_file(selected_path);
        require(bundle_file.open(QIODevice::ReadOnly), "cannot read exported model bundle");
        const QJsonObject bundle = QJsonDocument::fromJson(bundle_file.readAll()).object();
        bundle_file.close();
        if (openvino) {
            const QDir bundle_directory(QFileInfo(selected_path).absolutePath());
            bool found = false;
            for (const QJsonValue& entry : bundle.value("weights").toArray()) {
                const QJsonObject weight = entry.toObject();
                if (weight.value("id").toString() == QString::fromStdString(base_weight_id)) {
                    const QString bin = QString::fromStdString(base_weight_id) + ".bin";
                    found = weight.value("associated_files").toArray() == QJsonArray{bin} &&
                        QFileInfo(bundle_directory.filePath(bin)).isFile();
                }
            }
            require(found, "model bundle did not publish the OpenVINO asset pair");
        }
        const size_t imported_count = service.models().size();
        for (int omission = 0; omission < 3; ++omission) {
            QJsonObject invalid_bundle = bundle;
            QJsonArray weights = invalid_bundle.value("weights").toArray();
            if (omission == 0) {
                invalid_bundle.remove("weights");
                invalid_bundle.insert("checkpoint", weights.first().toObject().value("file"));
            } else {
                for (int index = 0; index < weights.size(); ++index) {
                    QJsonObject weight = weights[index].toObject();
                    if (omission == 1) {
                        weight.remove("role");
                    } else if (weight.value("format").toString() == format_name) {
                        weight.remove("normalization");
                    }
                    weights[index] = weight;
                }
                invalid_bundle.insert("weights", weights);
            }
            studio::ProjectStorage::write_atomic(selected_path, QJsonDocument(invalid_bundle).toJson());
            dialog_error.clear();
            file_dialogs.start(5);
            models.import_model(node);
            file_dialogs.stop();
            require(!dialog_error.isEmpty() && service.models().size() == imported_count,
                    "model import accepted an obsolete or incomplete manifest");
        }
        studio::ProjectStorage::write_atomic(selected_path, QJsonDocument(bundle).toJson());
        // The converted branch must remain usable after both LibTorch sources are deleted.
        reopened.remove_models(node, {model_id}, "alternate");
        reopened.remove_models(node, {model_id}, "libtorch_fp32");
        require(!QFileInfo::exists(checkpoint), "source deletion retained the checkpoint");
        studio::ProjectManager independent;
        require(independent.open_project(reopened.project_file()).empty(), "independent converted branch did not reopen");
        studio::TaskWorkspaceService independent_service(independent.active_workflow().document.graph, node);
        const studio::ProjectModel* independent_model = independent_service.find_model(model_id);
        const jocelin::model::ModelWeight* independent_weight = independent_model
            ? jocelin::model::find_weight(*independent_model, converted.id) : nullptr;
        require(independent_weight, "independent converted branch is missing");
        const auto independent_request = independent_service.build_inference_request(jocelin::config::cpu_device(),
            *independent_model, *independent_weight, temporary.filePath("independent_inference").toStdString());
        const auto independent_report = predict(independent_request);
        require_same_result(source_report, independent_report);
        if (openvino) {
            const QStringList original_assets = studio::ModelWeightAssets::files(*independent_weight);
            require(original_assets.size() == 2, "independent IR pair is incomplete");
            const QString bin = original_assets.back();
            const QString held_bin = bin + ".held";
            require(QFile::rename(bin, held_bin), "cannot set up missing BIN fixture");
            studio::ProjectManager incomplete;
            const auto missing = incomplete.open_project(independent.project_file());
            require(missing.size() == 1 && missing.front().node_id == node &&
                    missing.front().model_id == model_id &&
                    missing.front().weight_ids == QStringList{QString::fromStdString(base_weight_id)} &&
                    missing.front().paths == QStringList{bin} && !missing.front().all_weights_missing,
                    "project did not diagnose the missing BIN on its owning branch");
            bool blocked = false;
            try {
                independent_service.build_inference_request(jocelin::config::cpu_device(), *independent_model,
                    *independent_weight, temporary.filePath("missing_bin_inference").toStdString());
            } catch (const std::runtime_error& error) {
                blocked = QString::fromUtf8(error.what()).contains(bin);
            }
            require(blocked && QFile::rename(held_bin, bin), "inference accepted a missing BIN or fixture restoration failed");

            studio::ProjectManager copied;
            require(copied.open_project(independent.project_file()).empty(), "source project could not reopen");
            copied.save_project_as("IR Copy", temporary.path());
            require(copied.open_project(copied.project_file()).empty(), "Save As lost the OpenVINO asset pair");
            studio::TaskWorkspaceService copy_service(copied.active_workflow().document.graph, node);
            const studio::ProjectModel* copy_model = copy_service.find_model(model_id);
            require(copy_model, "Save As lost the converted model");
            const jocelin::model::ModelWeight* copy_weight = jocelin::model::find_weight(*copy_model, base_weight_id);
            require(copy_weight && copy_weight->path != independent_weight->path &&
                    studio::ModelWeightAssets::missing(*copy_weight).isEmpty(), "Save As did not relocate the IR pair");
            const QStringList copy_assets = studio::ModelWeightAssets::files(*copy_weight);
            const auto copied_request = copy_service.build_inference_request(jocelin::config::cpu_device(),
                *copy_model, *copy_weight, temporary.filePath("save_as_inference").toStdString());
            const auto copied_report = predict(copied_request);
            require_same_result(source_report, copied_report);
            copied.remove_models(node, {model_id}, QString::fromStdString(base_weight_id));
            const studio::ProjectModel* remaining = copy_service.find_model(model_id);
            const jocelin::model::ModelWeight* retained = remaining ? jocelin::model::find_weight(*remaining, repeated_id) : nullptr;
            require(std::none_of(copy_assets.begin(), copy_assets.end(), [](const QString& path) { return QFileInfo::exists(path); }) &&
                    retained && studio::ModelWeightAssets::missing(*retained).isEmpty() && QFileInfo(bin).isFile(),
                    "deleting an IR branch did not remove exactly its own asset pair");

            studio::ModelActions independent_actions(independent, &host);
            independent_actions.status = [](const QString&, int) {};
            selected_path = export_bundle(independent_actions, *independent_model, temporary.filePath("independent_exports"));
            file_dialogs.start(5);
            independent_actions.import_model(node);
            file_dialogs.stop();
            require(dialog_error.isEmpty(), "Studio model package with only OpenVINO branches could not be imported");
            const studio::ProjectModel& imported_ir = independent_service.models().back();
            const jocelin::model::ModelWeight* imported_ir_weight = jocelin::model::find_weight(imported_ir, base_weight_id);
            require(imported_ir.id != model_id.toStdString() && imported_ir_weight &&
                    !jocelin::model::find_training_weight(imported_ir) &&
                    studio::ModelWeightAssets::missing(*imported_ir_weight).isEmpty(), "IR-only model package lost its assets");
            const auto imported_ir_request = independent_service.build_inference_request(jocelin::config::cpu_device(),
                imported_ir, *imported_ir_weight, temporary.filePath("imported_ir_inference").toStdString());
            const auto imported_ir_report = predict(imported_ir_request);
            require_same_result(source_report, imported_ir_report);
            continue;
        }
        const QString catalog_path = QDir(independent.node_models_directory(node)).filePath("model_list.json");
        QFile catalog_file(catalog_path);
        require(catalog_file.open(QIODevice::ReadOnly), "cannot read saved model catalog");
        QJsonObject catalog = QJsonDocument::fromJson(catalog_file.readAll()).object();
        catalog_file.close();
        QJsonArray catalog_models = catalog.value("models").toArray();
        for (int row = 0; row < catalog_models.size(); ++row) {
            QJsonObject model_object = catalog_models[row].toObject();
            QJsonArray weights = model_object.value("weights").toArray();
            for (int column = 0; column < weights.size(); ++column) {
                QJsonObject weight = weights[column].toObject();
                weight.remove("normalization");
                weights[column] = weight;
            }
            model_object.insert("weights", weights);
            catalog_models[row] = model_object;
        }
        catalog.insert("models", catalog_models);
        studio::ProjectStorage::write_atomic(catalog_path, QJsonDocument(catalog).toJson());
        bool incomplete_catalog_rejected = false;
        try {
            studio::ProjectManager incomplete;
            incomplete.open_project(independent.project_file());
        } catch (const std::runtime_error& error) {
            incomplete_catalog_rejected = std::string(error.what()).find("normalization") != std::string::npos;
        }
        require(incomplete_catalog_rejected, "project loading accepted ONNX weights without normalization");
    }
    std::cout << "Weight conversion contract passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
