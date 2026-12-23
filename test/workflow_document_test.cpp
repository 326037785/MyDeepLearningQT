#include "modules/workflow/storage/workflow_document.h"
#include "modules/project/storage/project_storage.h"
#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <metric/sg/sg_metric.h>
#include <metric/od/od_metric.h>

#include <cmath>
#include <stdexcept>
#include <limits>
#include <array>
#include <cstdint>
#include <vector>

int check_workflow_binding();
int check_workflow_scene(int argc, char** argv);

int main(int argc, char** argv) {
    if (argc == 2 && QString::fromLatin1(argv[1]) == "--scene") {
        return check_workflow_scene(argc, argv);
    }
    const int binding_error = check_workflow_binding();
    if (binding_error != 0) {
        return 150 + binding_error;
    }
    studio::WorkflowGraph empty;
    const auto empty_decoded = studio::parse_workflow(
        studio::serialize_workflow(empty, {}).json);
    if (!empty_decoded.graph.nodes().empty() ||
        !empty_decoded.graph.connections().empty())
        return 1;

    studio::WorkflowGraph detection_graph;
    const int od_source = detection_graph.add_node(studio::NodeKind::DatasetInput);
    const int od_node = detection_graph.add_task_node({"od"});
    studio::DatasetConfig& od_dataset = std::get<studio::DatasetConfig>(detection_graph.node(od_source).config);
    od_dataset.items = {{"dataset/input.png", {}, true, "od-input"}};
    detection_graph.connect(od_source, 0, od_node, 0);
    studio::TaskNodeConfig& detection = std::get<studio::TaskNodeConfig>(detection_graph.node(od_node).config);
    detection.dataset_binding.classes = {{"defect", "Defect", "#123456", true, false}};
    studio::TaskSampleBinding& od_sample = detection.dataset_binding.samples.front();
    od_sample.bbox_comps = {{0, {0, 15.5, 12.25, 13, 7}, std::nullopt}};
    od_sample.annotation_state = "annotated";
    const studio::SerializedWorkflow od_document = studio::serialize_workflow(
        detection_graph, {{od_source, {0, 0}}, {od_node, {300, 0}}});
    const studio::WorkflowDocument od_restored = studio::parse_workflow(od_document.json);
    const studio::TaskNodeConfig& od_config = std::get<studio::TaskNodeConfig>(od_restored.graph.node(od_node).config);
    if (od_config.task != "od" || od_config.model_index != 0 || od_config.model_scale != "n" ||
        od_config.training.image_width != 640 || od_config.training.image_height != 640 ||
        od_config.dataset_binding.source_node_id != od_source || od_config.dataset_binding.samples.size() != 1) {
        throw std::runtime_error("OD TaskNode did not round-trip with its Dataset binding");
    }
    const studio::TaskSampleBinding& od_restored_sample = od_config.dataset_binding.samples.front();
    if (od_restored_sample.bbox_comps.size() != 1 || od_restored_sample.annotation_state != "annotated") {
        throw std::runtime_error("OD annotation did not round-trip");
    }
    const jocelin::meta::BboxComp& od_box = od_restored_sample.bbox_comps.front();
    if (od_box.class_label != 0 || od_box.box.theta != 0 || od_box.box.cx() != 15.5 ||
        od_box.box.cy() != 12.25 || od_box.box.w() != 13 || od_box.box.h() != 7 || od_box.score) {
        throw std::runtime_error("OD annotation lost its class or source-image coordinates");
    }

    studio::WorkflowGraph graph;
    const int source_node_id = graph.add_node(studio::NodeKind::DatasetInput);
    const int node_id = graph.add_task_node({"cls"});
    auto& dataset_config =
        std::get<studio::DatasetConfig>(graph.node(source_node_id).config);
    dataset_config.directory = "dataset";
    dataset_config.items = {
        {"dataset/input.png", {}, true, "sample-input"},
        {"dataset/broken.png", "decode failed", false, "sample-broken"}};
    graph.connect(source_node_id, 0, node_id, 0);

    auto& task = std::get<studio::TaskNodeConfig>(graph.node(node_id).config);
    task.model_index = 0;
    task.model_scale = "n";
    task.device = {
        jocelin::config::DeviceType::Gpu, 1, "cuda:1"};
    task.training.batch_size = 12;
    task.training.augment.probability = 0.73f;
    task.training.augment.enable.scale = true;
    task.training.augment.enable.crop = true;
    task.training.augment.enable.translate = true;
    task.training.augment.enable.brightness = true;
    task.training.augment.enable.gamma = true;
    task.training.augment.gamma_ranges = {{0.4, 0.6}, {1.35, 1.6}};
    task.training.augment.blur_sigma = 2.5f;
    task.training.augment.scale_ranges = {{0.75, 1.25}, {1.5, 2.0}};
    task.training.augment.crop_ratio = 0.22f;
    task.training.augment.translate_ratio = 0.18f;
    task.training.augment.brightness_delta = 0.4f;
    task.training.output_directory = "models/run";
    task.inference_batch_size = 3;
    task.inference_output_directory = "results/run";
    task.inference_use_all_images = false;
    task.inference_images = {"dataset/input.png"};
    task.dataset_binding.classes = {
        {"background", "background", "#000000", true, true},
        {"class-road", "road", "#112233", true, false},
        {"class-car", "car", "#445566", false, true}};
    auto& sample = task.dataset_binding.samples.front();
    sample.image_rois = {QRect(2, 3, 17, 21)};
    sample.training_mask_path = "masks/exclusion.png";
    sample.split = "validation";
    sample.split_manual = true;
    sample.annotation_state = "annotated";
    sample.quality_issues = {"stale diagnostic"};
    task.dataset_binding.preprocessing.normalize = false;
    task.dataset_binding.split_settings = {65, 25, 10, 7, "stratified"};
    task.runtime.training_model_id = "model_1";

    studio::InferenceResultSet result_set;
    result_set.model_id = "model_1";
    result_set.weight_id = "libtorch_fp32";
    result_set.weight_format = "libtorch";
    result_set.result_directory = "results/model_1/libtorch";
    studio::ResultReference result;
    result.source_sample_id = "sample-input";
    jocelin::result::cls::ClsResult classification;
    classification.image_path = "dataset/input.png";
    classification.result_name = "input";
    classification.predicted_class = -1;
    classification.target_class = 0;
    classification.confidence = 0.91;
    classification.probabilities = {0.91, 0.09};
    classification.confidence_threshold = 0.95;
    classification.metadata_path = "results/model_1/libtorch/input.json";
    result.result = classification;
    result_set.samples.push_back(std::move(result));
    task.runtime.results.push_back(std::move(result_set));

    const std::map<int, QPointF> positions{
        {source_node_id, {10.5, 20.25}},
        {node_id, {330, 40}}};
    QTemporaryDir assets;
    const auto serialized = studio::serialize_workflow(graph, positions);
    const auto write_assets = [](const auto& serialized, const QString& root) {
        for (const auto& [path, data] : serialized.inference_assets) {
            const auto file = QDir(root).filePath(path);
            QDir().mkpath(QFileInfo(file).absolutePath());
            studio::ProjectStorage::write_atomic(file, data);
        }
    };
    write_assets(serialized, assets.path());
    const auto encoded = serialized.json;
    if (encoded.contains("quality_issues")) return 55;
    const auto decoded = studio::parse_workflow(encoded, assets.path());
    if (decoded.graph.nodes().size() != 2 ||
        decoded.graph.connections().size() != 1 ||
        decoded.positions.at(source_node_id) != QPointF(10.5, 20.25))
        return 2;

    const auto& decoded_dataset =
        std::get<studio::DatasetConfig>(decoded.graph.node(source_node_id).config);
    const auto& decoded_task =
        std::get<studio::TaskNodeConfig>(decoded.graph.node(node_id).config);
    const auto& decoded_sample = decoded_task.dataset_binding.samples.front();
    if (!decoded_sample.quality_issues.empty()) return 56;
    if (task.runtime.task_id.empty() || decoded_task.runtime.task_id == task.runtime.task_id) return 50;
    // Persistent Node ids survive gaps; runtime Task ids are recreated on load.
    studio::WorkflowGraph identity_graph;
    const int removed_node_id = identity_graph.add_node(studio::NodeKind::DatasetInput);
    const int original_node_id = identity_graph.add_task_node({"cls"});
    identity_graph.remove_node(removed_node_id);
    const auto task_id = std::get<studio::TaskNodeConfig>(identity_graph.node(original_node_id).config).runtime.task_id;
    const int other_node_id = identity_graph.add_task_node({"cls"});
    if (task_id == std::get<studio::TaskNodeConfig>(identity_graph.node(other_node_id).config).runtime.task_id) return 51;
    const int deleted_node_id = identity_graph.add_task_node({"cls"});
    identity_graph.remove_node(deleted_node_id);
    const auto identity_roundtrip = studio::parse_workflow(studio::serialize_workflow(
        identity_graph, {{original_node_id, {0, 0}}, {other_node_id, {100, 0}}}).json);
    if (identity_roundtrip.graph.nodes().begin()->first != original_node_id ||
        std::get<studio::TaskNodeConfig>(identity_roundtrip.graph.nodes().begin()->second.config).runtime.task_id == task_id)
        return 52;
    auto continued_graph = identity_roundtrip.graph;
    if (continued_graph.add_task_node({"cls"}) <= deleted_node_id) return 53;
    // Reordering serialized nodes must preserve persistent ids, ports, positions and bindings.
    auto reordered_document = QJsonDocument::fromJson(encoded).object();
    const auto serialized_nodes = reordered_document.value("nodes").toArray();
    reordered_document["nodes"] = QJsonArray{serialized_nodes[1], serialized_nodes[0]};
    const auto reordered = studio::parse_workflow(QJsonDocument(reordered_document).toJson(), assets.path());
    if (reordered.graph.node(node_id).node_id != node_id || reordered.graph.node(source_node_id).node_id != source_node_id ||
        reordered.graph.connections().front().from_node_id != source_node_id ||
        reordered.graph.connections().front().to_node_id != node_id ||
        reordered.positions.at(node_id) != positions.at(node_id) ||
        std::get<studio::TaskNodeConfig>(reordered.graph.node(node_id).config).dataset_binding.source_node_id != source_node_id)
        return 54;
    if (decoded_dataset.directory != "dataset" ||
        decoded_dataset.items.size() != 2 ||
        decoded_dataset.items[0].sample_id != "sample-input" ||
        decoded_dataset.items[1].valid ||
        decoded_dataset.items[1].error != "decode failed" ||
        decoded_task.task != "cls" || decoded_task.model_index != 0 ||
        decoded_task.model_scale != "n" ||
        decoded_task.device.type != jocelin::config::DeviceType::Gpu ||
        decoded_task.device.index != 1 || decoded_task.device.id != "cuda:1" ||
        decoded_task.training.batch_size != 12 ||
        std::abs(decoded_task.training.augment.probability - 0.73f) > 1e-6f ||
        !decoded_task.training.augment.enable.scale ||
        !decoded_task.training.augment.enable.crop ||
        !decoded_task.training.augment.enable.translate ||
        !decoded_task.training.augment.enable.brightness ||
        !decoded_task.training.augment.enable.gamma ||
        decoded_task.training.augment.gamma_ranges.size() != 1 ||
        decoded_task.training.augment.gamma_ranges.front().low != 0.4 ||
        decoded_task.training.augment.blur_sigma != 2.5f ||
        decoded_task.training.augment.scale_ranges.size() != 1 ||
        decoded_task.training.augment.scale_ranges.front().low != 0.75 ||
        std::abs(decoded_task.training.augment.crop_ratio - 0.22f) > 1e-6f ||
        std::abs(decoded_task.training.augment.translate_ratio - 0.18f) > 1e-6f ||
        std::abs(decoded_task.training.augment.brightness_delta - 0.4f) > 1e-6f ||
        decoded_task.inference_batch_size != 3 ||
        decoded_task.inference_use_all_images ||
        decoded_task.dataset_binding.classes.size() != 3 ||
        decoded_task.dataset_binding.bucket_capacity != 1 ||
        decoded_sample.image_paths != std::vector<std::string>{"dataset/input.png"} ||
        decoded_sample.split != "validation" || !decoded_sample.split_manual ||
        decoded_sample.image_roi(0) != QRect(2, 3, 17, 21) ||
        decoded_sample.training_mask_path != "masks/exclusion.png" ||
        decoded_task.dataset_binding.split_settings.train_percent != 65 ||
        decoded_task.dataset_binding.split_settings.seed != 7 ||
        decoded_task.dataset_binding.preprocessing.normalize ||
        decoded_task.runtime.training_model_id != "model_1" ||
        decoded_task.runtime.results.size() != 1 ||
        decoded_task.runtime.results.front().model_id != "model_1" ||
        decoded_task.runtime.results.front().samples.size() != 1 ||
        std::get<jocelin::result::cls::ClsResult>(decoded_task.runtime.results.front().samples.front().result).confidence_threshold != 0.95 ||
        std::get<jocelin::result::cls::ClsResult>(decoded_task.runtime.results.front().samples.front().result).predicted_class != -1 ||
        !std::get<jocelin::result::cls::ClsResult>(decoded_task.runtime.results.front().samples.front().result).target_class.has_value() ||
        *std::get<jocelin::result::cls::ClsResult>(decoded_task.runtime.results.front().samples.front().result).target_class != 0 ||
        std::get<jocelin::result::cls::ClsResult>(decoded_task.runtime.results.front().samples.front().result).probabilities != classification.probabilities ||
        std::get<jocelin::result::cls::ClsResult>(decoded_task.runtime.results.front().samples.front().result).interest)
        return 3;

    auto& sg_task = std::get<studio::TaskNodeConfig>(graph.node(node_id).config);
    sg_task.task = "sg";
    sg_task.model_index = 0;
    sg_task.model_scale = "s";
    jocelin::result::sg::SgResult segmentation;
    segmentation.image_path = "dataset/input.png";
    segmentation.image_width = 5;
    segmentation.image_height = 4;
    segmentation.min_component_area = 2;
    segmentation.aspect_ratio_range = {0.5, std::numeric_limits<double>::max()};
    segmentation.min_component_confidence = 0.8;
    segmentation.metrics = jocelin::metric::sg::evaluate_confusion_matrix({{10, 2}, {3, 20}});
    jocelin::result::sg::SgResult::Component accepted;
    accepted.region = jocelin::geo::Region({{1,1,3,1}});
    accepted.label = 1;
    accepted.area = 2;
    accepted.bbox = {1,1,2,3};
    accepted.aspect_ratio = 2.0;
    accepted.confidence = 0.9;
    accepted.area_pass = accepted.aspect_ratio_pass = accepted.confidence_pass = accepted.interest = true;
    auto rejected = accepted;
    rejected.region = jocelin::geo::Region({{3,0,1,1}});
    rejected.area = 1;
    rejected.bbox = {3,0,4,1};
    rejected.aspect_ratio = 1.0;
    rejected.area_pass = rejected.interest = false;
    segmentation.components = {accepted, rejected};
    segmentation.present_labels = {1};
    segmentation.predicted_area = 2;
    segmentation.mean_confidence = 0.9;
    segmentation.metrics.confusion_matrix = {{10, 2}, {3, 20}};
    sg_task.training.by_patch = true;
    sg_task.training.patch_size = {128, 256};
    sg_task.training.step_size = {64, 128};
    sg_task.runtime.results.front().samples.front().result = segmentation;
    QTemporaryDir sg_assets;
    const auto sg_serialized = studio::serialize_workflow(graph, positions);
    write_assets(sg_serialized, sg_assets.path());
    const auto sg_decoded = studio::parse_workflow(sg_serialized.json, sg_assets.path());
    const jocelin::config::AiConfig defaults;
    const jocelin::config::AiConfig& restored_filter =
        std::get<studio::TaskNodeConfig>(sg_decoded.graph.node(node_id).config).inference_config;
    if (restored_filter.max_region_area != defaults.max_region_area ||
        restored_filter.aspect_ratio_range.high != defaults.aspect_ratio_range.high) {
        return 57;
    }
    QJsonObject legacy = QJsonDocument::fromJson(sg_serialized.json).object();
    QJsonArray legacy_nodes = legacy.value("nodes").toArray();
    QJsonObject legacy_task = legacy_nodes.at(1).toObject();
    QJsonObject legacy_config = legacy_task.value("config").toObject();
    QJsonObject legacy_sg_filter = legacy_config.value("sg_filter").toObject();
    legacy_sg_filter.remove("morph_radius");
    legacy_config.remove("patch_repair");
    legacy_config["sg_filter"] = legacy_sg_filter;
    legacy_task["config"] = legacy_config;
    legacy_nodes[1] = legacy_task;
    legacy["nodes"] = legacy_nodes;
    const studio::WorkflowDocument legacy_radius_decoded =
        studio::parse_workflow(QJsonDocument(legacy).toJson(), sg_assets.path());
    const auto& legacy_settings =
        std::get<studio::TaskNodeConfig>(legacy_radius_decoded.graph.node(node_id).config);
    if (legacy_settings.inference_config.morph_radius != 1 ||
        legacy_settings.patch_repair != studio::PatchRepairMode::Light) {
        return 59;
    }
    for (int invalid_radius : {0, std::numeric_limits<int>::max()}) {
        legacy_sg_filter["morph_radius"] = invalid_radius;
        legacy_config["sg_filter"] = legacy_sg_filter;
        legacy_task["config"] = legacy_config;
        legacy_nodes[1] = legacy_task;
        legacy["nodes"] = legacy_nodes;
        bool radius_rejected = false;
        try {
            (void)studio::parse_workflow(QJsonDocument(legacy).toJson(), sg_assets.path());
        } catch (const std::runtime_error&) {
            radius_rejected = true;
        }
        if (!radius_rejected) {
            return 130;
        }
    }
    legacy_config.remove("sg_filter");
    legacy_task["config"] = legacy_config;
    legacy_nodes[1] = legacy_task;
    legacy["nodes"] = legacy_nodes;
    const studio::WorkflowDocument legacy_decoded =
        studio::parse_workflow(QJsonDocument(legacy).toJson(), sg_assets.path());
    const jocelin::config::AiConfig& legacy_filter =
        std::get<studio::TaskNodeConfig>(legacy_decoded.graph.node(node_id).config).inference_config;
    if (legacy_filter.confidence_threshold != defaults.confidence_threshold ||
        legacy_filter.min_component_confidence != defaults.min_component_confidence ||
        legacy_filter.min_region_area != defaults.min_region_area ||
        legacy_filter.max_region_area != defaults.max_region_area ||
        legacy_filter.aspect_ratio_range.low != defaults.aspect_ratio_range.low ||
        legacy_filter.aspect_ratio_range.high != defaults.aspect_ratio_range.high ||
        legacy_filter.morphological_refine != defaults.morphological_refine ||
        legacy_filter.morph_iterations != defaults.morph_iterations ||
        legacy_filter.morph_radius != 1) {
        return 58;
    }
    const auto expected_sg_metrics = jocelin::metric::sg::evaluate_confusion_matrix(
        {{10, 2}, {3, 20}});
    for (const auto& [path, data] : sg_serialized.inference_assets) {
        if (!path.endsWith("result.json")) {
            continue;
        }
        const auto result_json = QJsonDocument::fromJson(data).object();
        if (result_json.contains("aggregate_metrics")) {
            return 66;
        }
        const auto result_samples = result_json.value("samples").toArray();
        const auto result_payload = result_samples.at(0).toObject()
            .value("result").toObject();
        const auto metric_object = result_payload.value("metrics").toObject();
        if (metric_object.size() != 2 || !metric_object.contains("available") ||
            !metric_object.contains("confusion_matrix") ||
            metric_object.contains("precision") || metric_object.contains("recall") ||
            metric_object.contains("f1") || metric_object.contains("mean_iou")) {
            return 67;
        }
    }
    const auto& restored = std::get<jocelin::result::sg::SgResult>(
        std::get<studio::TaskNodeConfig>(sg_decoded.graph.node(node_id).config)
            .runtime.results.front().samples.front().result);
    if (restored.components.size() != 2 || restored.components[1].interest ||
        !restored.components[1].confidence_pass || restored.components[1].area_pass ||
        restored.components[0].region.vRun != accepted.region.vRun ||
        restored.max_component_area != std::numeric_limits<int64_t>::max() ||
        restored.aspect_ratio_range.high != std::numeric_limits<double>::max() || restored.min_component_confidence != 0.8 ||
        restored.metrics.mean_iou != expected_sg_metrics.mean_iou ||
        restored.metrics.precision != expected_sg_metrics.precision ||
        restored.metrics.recall != expected_sg_metrics.recall ||
        restored.metrics.f1 != expected_sg_metrics.f1 ||
        cv::norm(restored.render_interest_mask(), segmentation.render_interest_mask(), cv::NORM_INF) != 0)
        return 8;
    // Patch sizes keep the Core (height, width) order across save and reopen.
    const auto& restored_training =
        std::get<studio::TaskNodeConfig>(sg_decoded.graph.node(node_id).config).training;
    if (!restored_training.by_patch ||
        restored_training.patch_size != std::array<int, 2>{128, 256} ||
        restored_training.step_size != std::array<int, 2>{64, 128}) {
        return 61;
    }
    if (restored.metrics.confusion_matrix !=
        std::vector<std::vector<std::uint64_t>>{{10, 2}, {3, 20}}) {
        return 62;
    }

    // Projects saved before patch settings and before the pixel-count matrix
    // still open, with whole-image defaults and an empty matrix.
    QTemporaryDir retired_assets;
    for (const auto& [path, data] : sg_serialized.inference_assets) {
        const QString file = QDir(retired_assets.path()).filePath(path);
        QDir().mkpath(QFileInfo(file).absolutePath());
        QJsonObject result = QJsonDocument::fromJson(data).object();
        QJsonArray result_samples = result.value("samples").toArray();
        QJsonObject result_sample = result_samples.at(0).toObject();
        QJsonObject payload = result_sample.value("result").toObject();
        QJsonObject payload_metrics = payload.value("metrics").toObject();
        payload_metrics.remove("confusion_matrix");
        payload["metrics"] = payload_metrics;
        result_sample["result"] = payload;
        result_samples[0] = result_sample;
        result["samples"] = result_samples;
        studio::ProjectStorage::write_atomic(file, QJsonDocument(result).toJson(QJsonDocument::Indented));
    }
    QJsonObject retired = QJsonDocument::fromJson(sg_serialized.json).object();
    QJsonArray retired_nodes = retired.value("nodes").toArray();
    QJsonObject retired_task = retired_nodes.at(1).toObject();
    QJsonObject retired_config = retired_task.value("config").toObject();
    QJsonObject retired_training = retired_config.value("training").toObject();
    retired_training.remove("by_patch");
    retired_training.remove("patch_size");
    retired_training.remove("step_size");
    retired_config["training"] = retired_training;
    retired_task["config"] = retired_config;
    retired_nodes[1] = retired_task;
    retired["nodes"] = retired_nodes;
    const studio::WorkflowDocument retired_decoded =
        studio::parse_workflow(QJsonDocument(retired).toJson(), retired_assets.path());
    const auto& retired_task_config =
        std::get<studio::TaskNodeConfig>(retired_decoded.graph.node(node_id).config);
    if (retired_task_config.training.by_patch ||
        retired_task_config.training.patch_size != std::array<int, 2>{512, 512} ||
        retired_task_config.training.step_size != std::array<int, 2>{512, 512}) {
        return 63;
    }
    if (!std::get<jocelin::result::sg::SgResult>(
            retired_task_config.runtime.results.front().samples.front().result)
            .metrics.confusion_matrix.empty()) {
        return 64;
    }
    if (std::get<jocelin::result::sg::SgResult>(
            retired_task_config.runtime.results.front().samples.front().result)
            .metrics.available) {
        return 64;
    }

    const auto result_asset = [](const studio::SerializedWorkflow& document,
                                 QString* path_out = nullptr) {
        for (const auto& entry : document.inference_assets) {
            if (entry.first.endsWith("result.json")) {
                if (path_out) {
                    *path_out = entry.first;
                }
                return entry.second;
            }
        }
        return QByteArray{};
    };
    const auto write_result_asset = [](const studio::SerializedWorkflow& document,
                                       const QString& replaced_path,
                                       const QJsonObject& replacement,
                                       const QString& root) {
        for (const auto& entry : document.inference_assets) {
            const QString file = QDir(root).filePath(entry.first);
            QDir().mkpath(QFileInfo(file).absolutePath());
            if (entry.first == replaced_path) {
                studio::ProjectStorage::write_atomic(
                    file, QJsonDocument(replacement).toJson());
            } else {
                studio::ProjectStorage::write_atomic(file, entry.second);
            }
        }
    };

    // Legacy result-level aggregate_metrics is ignored; old CL records without
    // target_class still load and keep their prediction.
    QString cl_asset_path;
    const QByteArray cl_asset_data = result_asset(serialized, &cl_asset_path);
    if (cl_asset_path.isEmpty()) {
        return 140;
    }
    QTemporaryDir legacy_cl_assets;
    QJsonObject cl_result_json = QJsonDocument::fromJson(cl_asset_data).object();
    cl_result_json["aggregate_metrics"] = QJsonObject{
        {"available", true}, {"precision", 0.1}, {"recall", 0.1},
        {"f1", 0.1}, {"accuracy", 0.1}};
    QJsonArray cl_samples = cl_result_json.value("samples").toArray();
    QJsonObject cl_sample = cl_samples.at(0).toObject();
    QJsonObject cl_payload = cl_sample.value("result").toObject();
    cl_payload.remove("target_class");
    cl_sample["result"] = cl_payload;
    cl_samples[0] = cl_sample;
    cl_result_json["samples"] = cl_samples;
    write_result_asset(serialized, cl_asset_path, cl_result_json, legacy_cl_assets.path());
    const studio::WorkflowDocument legacy_cl_decoded = studio::parse_workflow(
        serialized.json, legacy_cl_assets.path());
    const auto& legacy_cl = std::get<jocelin::result::cls::ClsResult>(
        std::get<studio::TaskNodeConfig>(legacy_cl_decoded.graph.node(node_id).config)
            .runtime.results.front().samples.front().result);
    if (legacy_cl.target_class.has_value() || legacy_cl.predicted_class != -1) {
        return 141;
    }

    // Old SG result files may still carry derived fields; Core recomputes them
    // from the authoritative pixel matrix instead of trusting the old values.
    QString sg_asset_path;
    const QByteArray sg_asset_data = result_asset(sg_serialized, &sg_asset_path);
    if (sg_asset_path.isEmpty()) {
        return 142;
    }
    QTemporaryDir legacy_sg_assets;
    QJsonObject sg_result_json = QJsonDocument::fromJson(sg_asset_data).object();
    QJsonArray sg_samples = sg_result_json.value("samples").toArray();
    QJsonObject sg_sample = sg_samples.at(0).toObject();
    QJsonObject sg_payload = sg_sample.value("result").toObject();
    QJsonObject sg_metrics = sg_payload.value("metrics").toObject();
    sg_metrics["precision"] = 0.1;
    sg_metrics["recall"] = 0.2;
    sg_metrics["f1"] = 0.3;
    sg_metrics["mean_iou"] = 0.4;
    sg_payload["metrics"] = sg_metrics;
    sg_sample["result"] = sg_payload;
    sg_samples[0] = sg_sample;
    sg_result_json["samples"] = sg_samples;
    write_result_asset(sg_serialized, sg_asset_path, sg_result_json, legacy_sg_assets.path());
    const studio::WorkflowDocument legacy_sg_decoded = studio::parse_workflow(
        sg_serialized.json, legacy_sg_assets.path());
    const auto& legacy_sg = std::get<jocelin::result::sg::SgResult>(
        std::get<studio::TaskNodeConfig>(legacy_sg_decoded.graph.node(node_id).config)
            .runtime.results.front().samples.front().result);
    if (!legacy_sg.metrics.available ||
        legacy_sg.metrics.mean_iou != expected_sg_metrics.mean_iou ||
        legacy_sg.metrics.precision != expected_sg_metrics.precision ||
        legacy_sg.metrics.recall != expected_sg_metrics.recall ||
        legacy_sg.metrics.f1 != expected_sg_metrics.f1 ||
        legacy_sg.metrics.confusion_matrix != expected_sg_metrics.confusion_matrix) {
        return 143;
    }

    // OD single-image evaluation persists per-class base counts without
    // matching details; old OD records without evaluation still load.
    studio::WorkflowGraph od_result_graph;
    const int od_result_source = od_result_graph.add_node(studio::NodeKind::DatasetInput);
    const int od_result_node = od_result_graph.add_task_node({"od"});
    auto& od_result_dataset = std::get<studio::DatasetConfig>(
        od_result_graph.node(od_result_source).config);
    od_result_dataset.items = {{"dataset/input.png", {}, true, "od-input"}};
    od_result_graph.connect(od_result_source, 0, od_result_node, 0);
    auto& od_result_task = std::get<studio::TaskNodeConfig>(
        od_result_graph.node(od_result_node).config);
    studio::InferenceResultSet od_result_set;
    od_result_set.model_id = "model_1";
    od_result_set.weight_id = "libtorch_fp32";
    od_result_set.result_directory = "results/model_1/libtorch";
    studio::ResultReference od_reference;
    od_reference.source_sample_id = "od-input";
    od_reference.inference_time_ms = 12.5;
    jocelin::result::od::OdResult od_value;
    od_value.image_path = "dataset/input.png";
    od_value.source_size = {20, 10};
    od_value.max_detections = 5;
    od_value.confidence_threshold = 0.25f;
    od_value.detections.push_back({0, {0, 5, 5, 4, 4}, 0.9f});
    jocelin::metric::od::OdImageEvaluation od_evaluation;
    od_evaluation.per_class = {{1, 0, 0, 0.75}, {0, 1, 1, 0.0}};
    jocelin::metric::od::OdMatchingDetails od_matching;
    od_matching.matches.push_back({0, 0, 0.75});
    od_matching.unmatched_predictions = {1};
    od_matching.unmatched_targets = {2};
    od_evaluation.matching = od_matching;
    od_value.evaluation = od_evaluation;
    od_reference.result = od_value;
    od_result_set.samples.push_back(od_reference);
    od_result_task.runtime.results.push_back(od_result_set);
    const auto od_serialized = studio::serialize_workflow(
        od_result_graph, {{od_result_source, {0, 0}}, {od_result_node, {200, 0}}});
    QString od_asset_path;
    const QByteArray od_asset_data = result_asset(od_serialized, &od_asset_path);
    if (od_asset_path.isEmpty()) {
        return 144;
    }
    const QJsonObject od_result_json = QJsonDocument::fromJson(od_asset_data).object();
    if (od_result_json.contains("aggregate_metrics")) {
        return 145;
    }
    const auto od_payload = od_result_json.value("samples").toArray().at(0).toObject()
        .value("result").toObject();
    const auto od_evaluation_json = od_payload.value("evaluation").toObject();
    if (od_evaluation_json.size() != 1 || !od_evaluation_json.contains("per_class")) {
        return 146;
    }
    for (const auto& entry : od_evaluation_json.value("per_class").toArray()) {
        const auto counts = entry.toObject();
        if (counts.size() != 4 || !counts.contains("tp") || !counts.contains("fp") ||
            !counts.contains("fn") || !counts.contains("matched_iou_sum")) {
            return 147;
        }
    }
    QTemporaryDir od_assets;
    write_result_asset(od_serialized, od_asset_path, od_result_json, od_assets.path());
    const studio::WorkflowDocument od_decoded = studio::parse_workflow(
        od_serialized.json, od_assets.path());
    const auto& restored_od = std::get<jocelin::result::od::OdResult>(
        std::get<studio::TaskNodeConfig>(od_decoded.graph.node(od_result_node).config)
            .runtime.results.front().samples.front().result);
    if (!restored_od.evaluation.has_value() || restored_od.evaluation->matching.has_value() ||
        restored_od.evaluation->per_class.size() != 2 ||
        restored_od.evaluation->per_class[0].tp != 1 ||
        restored_od.evaluation->per_class[0].fp != 0 ||
        restored_od.evaluation->per_class[0].fn != 0 ||
        restored_od.evaluation->per_class[0].matched_iou_sum != 0.75 ||
        restored_od.evaluation->per_class[1].fp != 1 ||
        restored_od.evaluation->per_class[1].fn != 1) {
        return 148;
    }
    const auto& restored_od_reference = std::get<studio::TaskNodeConfig>(
        od_decoded.graph.node(od_result_node).config).runtime.results.front().samples.front();
    if (!restored_od_reference.inference_time_ms.has_value() ||
        *restored_od_reference.inference_time_ms != 12.5) {
        return 148;
    }
    QTemporaryDir legacy_od_assets;
    QJsonObject legacy_od_json = od_result_json;
    legacy_od_json["aggregate_metrics"] = QJsonObject{{"recall", 0.5}};
    QJsonArray legacy_od_samples = legacy_od_json.value("samples").toArray();
    QJsonObject legacy_od_sample = legacy_od_samples.at(0).toObject();
    QJsonObject legacy_od_payload = legacy_od_sample.value("result").toObject();
    legacy_od_payload.remove("evaluation");
    legacy_od_sample["result"] = legacy_od_payload;
    legacy_od_samples[0] = legacy_od_sample;
    legacy_od_json["samples"] = legacy_od_samples;
    write_result_asset(od_serialized, od_asset_path, legacy_od_json, legacy_od_assets.path());
    const studio::WorkflowDocument legacy_od_decoded = studio::parse_workflow(
        od_serialized.json, legacy_od_assets.path());
    const auto& legacy_od = std::get<jocelin::result::od::OdResult>(
        std::get<studio::TaskNodeConfig>(legacy_od_decoded.graph.node(od_result_node).config)
            .runtime.results.front().samples.front().result);
    if (legacy_od.evaluation.has_value()) {
        return 149;
    }

    const auto rejects = [&assets](const QJsonObject& value) {
        try {
            (void)studio::parse_workflow(QJsonDocument(value).toJson(), assets.path());
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };

    auto invalid_format = QJsonDocument::fromJson(encoded).object();
    invalid_format["format"] = "unknown";
    if (!rejects(invalid_format)) return 4;

    auto missing_field = QJsonDocument::fromJson(encoded).object();
    auto nodes = missing_field.value("nodes").toArray();
    auto task_node = nodes.at(1).toObject();
    auto task_config = task_node.value("config").toObject();
    task_config.remove("runtime");
    task_node["config"] = task_config;
    nodes[1] = task_node;
    missing_field["nodes"] = nodes;
    if (!rejects(missing_field)) return 5;

    auto unknown_field = QJsonDocument::fromJson(encoded).object();
    unknown_field["unexpected_field"] = true;
    if (!rejects(unknown_field)) return 6;

    QJsonObject old_spec_document = QJsonDocument::fromJson(encoded).object();
    QJsonArray old_spec_nodes = old_spec_document.value("nodes").toArray();
    QJsonObject old_spec_node = old_spec_nodes.at(1).toObject();
    QJsonObject old_spec = old_spec_node.value("config").toObject();
    old_spec["model_index"] = 2;
    old_spec_node["config"] = old_spec;
    old_spec_nodes[1] = old_spec_node;
    old_spec_document["nodes"] = old_spec_nodes;
    if (!rejects(old_spec_document)) {
        throw std::runtime_error("Workflow accepted the retired CLS Nano index");
    }

    auto invalid_augment = QJsonDocument::fromJson(encoded).object();
    auto invalid_nodes = invalid_augment.value("nodes").toArray();
    auto invalid_task_node = invalid_nodes.at(1).toObject();
    auto invalid_task_config = invalid_task_node.value("config").toObject();
    auto invalid_training = invalid_task_config.value("training").toObject();
    auto invalid_augmentation = invalid_training.value("augment").toObject();
    QJsonObject old_switches = invalid_augmentation.value("enable").toObject();
    old_switches.remove("gamma");
    invalid_augmentation["enable"] = old_switches;
    invalid_augmentation.remove("gamma_ranges");
    invalid_augmentation.remove("blur_sigma");
    invalid_training["augment"] = invalid_augmentation;
    invalid_task_config["training"] = invalid_training;
    invalid_task_node["config"] = invalid_task_config;
    invalid_nodes[1] = invalid_task_node;
    invalid_augment["nodes"] = invalid_nodes;
    const auto old_project = studio::parse_workflow(QJsonDocument(invalid_augment).toJson(), assets.path());
    const auto& old = std::get<studio::TaskNodeConfig>(old_project.graph.node(node_id).config).training.augment;
    if (old.enable.gamma || !old.enable.brightness || old.blur_sigma != 1.5f || old.scale_ranges.size() != 1) {
        return 78;
    }
    invalid_augmentation["brightness_delta"] = 1000.0;
    invalid_training["augment"] = invalid_augmentation;
    invalid_task_config["training"] = invalid_training;
    invalid_task_node["config"] = invalid_task_config;
    invalid_nodes[1] = invalid_task_node;
    invalid_augment["nodes"] = invalid_nodes;
    if (!rejects(invalid_augment)) return 7;
    return 0;
}
