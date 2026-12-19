#include "modules/task/application/task_workspace_service.h"

#include "modules/task/application/task_dataset_binding.h"
#include "modules/workflow/storage/workflow_document.h"
#include "modules/task/application/annotation/segmentation_annotation_state.h"
#include "modules/project/storage/project_storage.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <metric/cls/cls_metric.h>
#include <metric/od/od_metric.h>
#include <metric/sg/sg_metric.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <optional>
#include <set>

int check_task_scope(int argc, char** argv);
int check_annotation_components(int argc, char** argv);

int main(int argc, char** argv) try {
    if (argc == 2 && QString::fromLatin1(argv[1]) == "--scope") {
        return check_task_scope(argc, argv);
    }
    if (argc == 2 && QString::fromLatin1(argv[1]) == "--annotation") {
        return check_annotation_components(argc, argv);
    }
    QCoreApplication application(argc, argv);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    QDir root(temporary.path());
    root.mkpath("images");
    root.mkpath("masks");
    root.mkpath("models");
    root.mkpath("results");

    studio::WorkflowDocument document;
    const int source_node_id =
        document.graph.add_node(studio::NodeKind::DatasetInput);
    const int node_id = document.graph.add_task_node({"sg"});
    document.positions = {
        {source_node_id, {-220, 0}},
        {node_id, {120, 0}}};
    auto& dataset =
        std::get<studio::DatasetConfig>(document.graph.node(source_node_id).config);
    dataset.directory = temporary.path().toStdString();
    dataset.bucket_capacity = 2;

    std::vector<std::string> mask_paths;
    for (int sample = 0; sample < 10; ++sample) {
        const QString sample_id = QString("sample-%1").arg(sample);
        const QString mask_path =
            root.filePath(QString("masks/%1.png").arg(sample_id));
        QImage mask(16, 12, QImage::Format_Grayscale8);
        mask.fill(sample % 2 == 0 ? 1 : 2);
        if (!mask.save(mask_path)) return 2;
        mask_paths.push_back(mask_path.toStdString());
        for (int image_index = 0; image_index < 2; ++image_index) {
            const QString image_path = root.filePath(
                QString("images/%1-%2.png").arg(sample_id).arg(image_index));
            QImage image(16, 12, QImage::Format_RGB888);
            image.fill(image_index == 0 ? Qt::red : Qt::blue);
            if (!image.save(image_path)) return 3;
            studio::DatasetConfig::Item item;
            item.path = image_path.toStdString();
            item.sample_id = sample_id.toStdString();
            dataset.items.push_back(std::move(item));
        }
    }
    document.graph.connect(source_node_id, 0, node_id, 0);
    auto& task =
        std::get<studio::TaskNodeConfig>(document.graph.node(node_id).config);
    task.model_index = 0;
    task.model_scale = "s";
    task.training.output_directory = root.filePath("models").toStdString();
    task.training.augment.probability = 0.8f;
    task.training.augment.enable.rotate = true;
    task.training.augment.rotation_ranges = {{-15.0, 20.0}};
    task.inference_output_directory = root.filePath("results").toStdString();

    studio::TaskWorkspaceService service(document.graph, node_id);
    service.synchronize();
    if (service.binding().samples.size() != 10) return 4;
    for (const auto& sample : service.binding().samples)
        if (sample.image_paths.size() != 2) return 5;
    const std::string road_id = service.add_class("road");
    const std::string vehicle_id = service.add_class("vehicle");
    for (int index = 0; index < 10; ++index) {
        auto& sample =
            service.binding().samples[static_cast<size_t>(index)];
        studio::import_segmentation_annotation(service.binding().classes, sample,
            QString::fromStdString(mask_paths[static_cast<size_t>(index)]));
        sample.annotation_state = "annotated";
        sample.split =
            index < 7 ? "train" :
            index < 9 ? "validation" : "test";
    }
    if (service.binding().classes.size() != 3 || service.binding().classes[0].id != "background" ||
        studio::annotation_class_label(service.binding(), road_id) != 1 ||
        studio::annotation_class_label(service.binding(), vehicle_id) != 2) return 6;
    service.rename_class(road_id, "drivable");
    service.move_class(road_id, 1);
    const auto renamed = std::find_if(
        service.binding().classes.begin(), service.binding().classes.end(),
        [&road_id](const studio::AnnotationClass& value) {
            return value.id == road_id;
        });
    if (renamed == service.binding().classes.end() ||
        renamed->name != "drivable" || studio::annotation_class_label(service.binding(), road_id) != 2 ||
        service.binding().samples.front().regions.front().vRun.front().label != 2) return 7;
    const std::string person_id = service.add_class("person");
    const auto person = std::find_if(
        service.binding().classes.begin(), service.binding().classes.end(),
        [&person_id](const studio::AnnotationClass& value) {
            return value.id == person_id;
        });
    if (person == service.binding().classes.end() ||
        studio::annotation_class_label(service.binding(), person_id) != 3) return 8;

    service.assign_reproducible_split(60, 20, 20, 314159);
    std::vector<std::string> first_assignment;
    for (const auto& sample : service.binding().samples)
        first_assignment.push_back(sample.split);
    const auto first_stats = service.split_stats();
    if (first_stats.train != 6 || first_stats.validation != 2 ||
        first_stats.test != 2 || first_stats.unassigned != 0) return 9;
    std::map<std::string, std::array<int, 2>> strata_by_split;
    for (size_t index = 0; index < service.binding().samples.size(); ++index) {
        const int stratum = static_cast<int>(index % 2);
        ++strata_by_split[
            service.binding().samples[index].split][stratum];
    }
    if (strata_by_split["validation"][0] != 1 ||
        strata_by_split["validation"][1] != 1 ||
        strata_by_split["test"][0] != 1 ||
        strata_by_split["test"][1] != 1)
        return 23;
    service.assign_reproducible_split(60, 20, 20, 314159);
    for (size_t index = 0; index < service.binding().samples.size(); ++index)
        if (service.binding().samples[index].split != first_assignment[index])
            return 10;
    service.set_sample_split(service.binding().samples.front().sample_id, "validation");
    if (service.binding().samples.front().split != "validation" ||
        !service.binding().samples.front().split_manual) return 11;
    service.restore_automatic_split(
        service.binding().samples.front().sample_id);
    if (service.binding().samples.front().split_manual) return 15;
    service.set_sample_split(
        service.binding().samples.front().sample_id, "validation");
    service.assign_reproducible_split(70, 30, 0, 271828);
    if (service.binding().samples.front().split != "validation" ||
        !service.binding().samples.front().split_manual ||
        service.binding().split_settings.seed != 271828)
        return 22;

    // A stored Region can contain runs belonging to several classes.
    service.binding().samples[1].regions.front().vRun.emplace_back(0, 0, 1, 2);
    service.remove_class(road_id);
    if (service.binding().samples.front().annotation_state !=
            "unannotated" ||
        !service.binding().samples.front().regions.empty() ||
        !service.binding().samples.front().quality_issues.empty() ||
        service.binding().samples[1].annotation_state != "annotated" ||
        service.binding().samples[1].regions.front().vRun.size() != 12)
        return 12;
    for (size_t index = 1; index < service.binding().samples.size(); ++index)
        if (!service.binding().samples[index].quality_issues.empty())
            return 12;
    service.binding().preprocessing.normalize = false;
    const auto request = service.build_training_request(jocelin::config::cpu_device());
    // Removing a class leaves five unreviewed samples. The split still includes
    // them as background without changing the saved annotation state.
    std::set<std::string> expected_background;
    for (const auto& sample : service.binding().samples) {
        if (sample.annotation_state == "unannotated") {
            expected_background.insert(sample.sample_id);
        }
    }
    if (expected_background.size() != 5 || request.samples.samples.size() != 10) {
        throw std::runtime_error("SG training must include all ten assigned samples, five as background");
    }
    for (const auto& sample : request.samples.samples) {
        const bool background = expected_background.erase(sample.sample_id) != 0;
        if (sample.annotation_state != jocelin::meta::AiMetaData::AnnotationState::Annotated ||
            sample.regions.empty() != background) {
            throw std::runtime_error("incorrect SG training target for " + sample.sample_id);
        }
    }
    if (!expected_background.empty()) {
        throw std::runtime_error("SG training omitted an assigned background sample");
    }
    if (request.config.bucket_capacity != 2 || request.config.normalize ||
        request.config.batch_size != task.training.batch_size ||
        std::abs(request.config.augment.probability - 0.8f) > 1e-6f ||
        !request.config.augment.enable.rotate ||
        request.config.augment.rotation_ranges.front().high != 20.0 ||
        request.config.num_classes != 3)
        return 13;
    const QFileInfo default_file(QDir(QCoreApplication::applicationDirPath()),
                                 "pretrained_model/sg/sg_small_00_net.pt");
    const std::string expected_path = default_file.isFile() ? default_file.absoluteFilePath().toStdString() : std::string{};
    if (request.weight_source.mode != jocelin::config::WeightMode::DefaultPretrained ||
        request.weight_source.path != expected_path) {
        throw std::runtime_error("SG default weights must follow the selected model slot");
    }
    const auto inherited_request = service.build_training_request(
        jocelin::config::cpu_device(),
        {jocelin::config::WeightMode::Inheritance, "explicit-parent.pt"});
    if (inherited_request.weight_source.mode != jocelin::config::WeightMode::Inheritance ||
        inherited_request.weight_source.path != "explicit-parent.pt") {
        throw std::runtime_error("default weights replaced an explicit inheritance source");
    }
    const auto transfer_request = service.build_training_request(
        jocelin::config::cpu_device(),
        {jocelin::config::WeightMode::Transfer, "parent-model.pt"});
    if (transfer_request.weight_source.mode != jocelin::config::WeightMode::Transfer ||
        transfer_request.weight_source.path != "parent-model.pt")
        return 31;
    jocelin::model::ModelEntry inference_model;
    inference_model.task = jocelin::config::ToolType::Sg;
    inference_model.model_index = 0;
    inference_model.model_scale = jocelin::config::ModelScale::M;
    inference_model.image_width = 640;
    inference_model.image_height = 480;
    inference_model.classes = service.training_classes();
    jocelin::model::ModelWeight inference_weight;
    inference_weight.id = "libtorch_fp32";
    inference_weight.path = "same-task-medium.pt";
    inference_model.weights.push_back(inference_weight);
    task.inference_config.confidence_threshold = 0.625f;
    task.inference_config.min_component_confidence = 0.875;
    task.inference_config.min_region_area = 37;
    task.inference_config.max_region_area = 9007199254740993LL;
    task.inference_config.aspect_ratio_range = {0.125, 3.25};
    task.inference_config.morphological_refine = false;
    task.inference_config.morph_iterations = 7;
    const auto default_radius_request =
        service.build_inference_request(
            jocelin::config::cpu_device(), inference_model, inference_weight);
    if (default_radius_request.request.config.morph_radius != 1 ||
        default_radius_request.request.config.morph_kernel_size != 3) {
        return 130;
    }
    task.patch_repair = studio::PatchRepairMode::Medium;
    task.inference_config.morph_radius = 3;
    const auto inference_request =
        service.build_inference_request(
            jocelin::config::cpu_device(), inference_model, inference_weight);
    if (inference_request.request.config.model_index != 0 ||
        inference_request.request.config.model_scale != jocelin::config::ModelScale::M ||
        inference_request.request.config.image_width != 640 ||
        inference_request.request.config.image_height != 480 ||
        inference_request.request.config.num_classes != 3 ||
        inference_request.request.config.confidence_threshold != 0.625f ||
        inference_request.request.config.min_component_confidence != 0.875 ||
        inference_request.request.config.min_region_area != 37 ||
        inference_request.request.config.max_region_area != 9007199254740993LL ||
        inference_request.request.config.aspect_ratio_range.low != 0.125 ||
        inference_request.request.config.aspect_ratio_range.high != 3.25 ||
        inference_request.request.config.morphological_refine ||
        inference_request.request.config.morph_iterations != 7 ||
        inference_request.request.config.morph_radius != 3 ||
        inference_request.request.config.morph_kernel_size != 7 ||
        inference_request.request.weight_path != "same-task-medium.pt" ||
        inference_request.samples.image_paths.empty() ||
        std::count_if(inference_request.samples.targets.begin(), inference_request.samples.targets.end(),
            [](const jocelin::inference::InferenceTarget& target) { return target.available; }) != 10) {
        return 33;
    }

    const auto encoded = studio::serialize_workflow(document.graph, document.positions);
    for (const auto& [path, data] : encoded.region_assets) {
        const QString destination = QDir(temporary.path()).filePath(path);
        if (!QDir().mkpath(QFileInfo(destination).absolutePath())) return 72;
        studio::ProjectStorage::write_atomic(destination, data);
    }
    auto decoded = studio::parse_workflow(encoded.json, temporary.path());
    const auto& decoded_task = std::get<studio::TaskNodeConfig>(
        decoded.graph.node(node_id).config);
    if (decoded_task.dataset_binding.samples.size() != 10 ||
        decoded_task.dataset_binding.classes.size() != 3 ||
        decoded_task.dataset_binding.classes[0].id != "background" ||
        decoded_task.dataset_binding.classes[1].id != vehicle_id ||
        decoded_task.dataset_binding.classes[2].id != person_id ||
        !decoded_task.dataset_binding.samples.front().regions.empty() ||
        decoded_task.dataset_binding.samples.front().annotation_state != "unannotated" ||
        decoded_task.dataset_binding.split_settings.seed != 271828 ||
        !decoded_task.dataset_binding.samples.front().split_manual ||
        decoded_task.inference_config.confidence_threshold != 0.625f ||
        decoded_task.inference_config.min_component_confidence != 0.875 ||
        decoded_task.inference_config.min_region_area != 37 ||
        decoded_task.inference_config.max_region_area != 9007199254740993LL ||
        decoded_task.inference_config.aspect_ratio_range.low != 0.125 ||
        decoded_task.inference_config.aspect_ratio_range.high != 3.25 ||
        decoded_task.inference_config.morphological_refine ||
        decoded_task.inference_config.morph_iterations != 7 ||
        decoded_task.patch_repair != studio::PatchRepairMode::Medium ||
        decoded_task.inference_config.morph_radius != 3) {
        return 14;
    }
    studio::TaskWorkspaceService reopened_sg(decoded.graph, node_id);
    const auto reopened_inference = reopened_sg.build_inference_request(
        jocelin::config::cpu_device(), inference_model, inference_weight);
    if (reopened_inference.request.config.morph_radius != 3 ||
        reopened_inference.request.config.morph_kernel_size != 7) {
        return 131;
    }
    const auto reopened_training = reopened_sg.build_training_request(jocelin::config::cpu_device());
    if (reopened_training.config.num_classes != request.config.num_classes ||
        reopened_training.samples.samples.size() != request.samples.samples.size()) {
        return 73;
    }
    for (const auto& sample : reopened_training.samples.samples) {
        for (const auto& region : sample.regions) {
            for (const auto& run : region.vRun) {
                if (run.label != 1) {
                    return 74;
                }
            }
        }
    }
    const std::string replacement = reopened_sg.add_class("drivable");
    if (replacement == road_id || studio::annotation_class_label(reopened_sg.binding(), replacement) != 3) {
        return 75;
    }
    QImage new_target(16, 12, QImage::Format_Grayscale8);
    new_target.fill(3);
    reopened_sg.set_segmentation_mask("sample-0", new_target);
    if (reopened_sg.inference_class_space_matches(inference_model)) return 76;

    // A one-image dataset shares its sole train sample with an automatically
    // derived validation split rather than refusing to train.
    studio::WorkflowDocument single_document;
    const int single_source_node_id =
        single_document.graph.add_node(studio::NodeKind::DatasetInput);
    const int single_node_id = single_document.graph.add_task_node({"sg"});
    single_document.graph.connect(
        single_source_node_id, 0, single_node_id, 0);
    auto& single_dataset = std::get<studio::DatasetConfig>(
        single_document.graph.node(single_source_node_id).config);
    const QString single_image_path =
        root.filePath("images/single-background.png");
    const QString unrelated_source_mask =
        root.filePath("masks/single-background.png");
    QImage single_image(16, 12, QImage::Format_RGB888);
    single_image.fill(Qt::black);
    QImage source_mask(16, 12, QImage::Format_Grayscale8);
    source_mask.fill(1);
    if (!single_image.save(single_image_path) ||
        !source_mask.save(unrelated_source_mask)) return 19;
    single_dataset.directory = temporary.path().toStdString();
    single_dataset.items.push_back({
        single_image_path.toStdString(), {}, true, "single"});
    auto& single_task = std::get<studio::TaskNodeConfig>(
        single_document.graph.node(single_node_id).config);
    single_task.model_index = 0;
    single_task.model_scale = "s";
    single_task.training.output_directory =
        root.filePath("models").toStdString();
    studio::TaskWorkspaceService single_service(
        single_document.graph, single_node_id);
    single_service.synchronize();
    // A raw Dataset connection must never claim a sibling mask implicitly.
    // Annotation paths are established only by explicit annotation import or
    // by saving inside the Task annotation workspace.
    if (!single_service.binding().samples.front().regions.empty() ||
        single_service.binding().samples.front().annotation_state !=
            "unannotated")
        return 32;
    single_service.add_class("foreground");
    single_service.set_sample_split("single", "train");
    single_service.refresh_quality();
    // Explicit background reaches Core as an empty region target without a spatial file.
    single_service.set_segmentation_sample_empty("single");
    const auto single_stats = single_service.split_stats();
    if (single_stats.train != 1 ||
        single_stats.validation != 0 ||
        single_stats.derived_validation != 1 ||
        single_stats.shared_validation != 1)
        return 20;
    const auto single_request =
        single_service.build_training_request(jocelin::config::cpu_device());
    if (single_request.samples.samples.size() != 2 ||
        single_request.samples.samples[0].split != jocelin::meta::AiMetaData::Split::Train ||
        single_request.samples.samples[1].split != jocelin::meta::AiMetaData::Split::Validation ||
        single_request.samples.samples[0].annotation_state != jocelin::meta::AiMetaData::AnnotationState::Annotated ||
        single_request.samples.samples[0].image_paths.size() != 1 ||
        !single_request.samples.samples[0].regions.empty() ||
        single_request.samples.samples[0].sample_id !=
            single_request.samples.samples[1].sample_id)
        return 21;
    // Ordinary empty editor saves do not confirm pure background.
    const QString empty_mask = root.filePath("masks/empty.png");
    QImage empty_target(16, 12, QImage::Format_Grayscale8);
    empty_target.fill(0);
    if (!empty_target.save(empty_mask)) return 34;
    single_service.set_segmentation_mask("single", QImage(empty_mask));
    single_service.refresh_quality();
    if (single_service.binding().samples.front().annotation_state != "unannotated") return 35;
    single_service.set_segmentation_sample_empty("single");
    single_service.synchronize();
    if (single_service.binding().samples.front().annotation_state != "annotated" ||
        !single_service.binding().samples.front().regions.empty()) return 37;
    single_document.positions = {
        {single_source_node_id, {-220, 0}}, {single_node_id, {120, 0}}};
    const auto restored_empty = studio::parse_workflow(
        studio::serialize_workflow(single_document.graph, single_document.positions).json);
    const auto& restored_empty_task = std::get<studio::TaskNodeConfig>(
        restored_empty.graph.node(single_node_id).config);
    if (restored_empty_task.dataset_binding.samples.front().annotation_state != "annotated" ||
        !restored_empty_task.dataset_binding.samples.front().regions.empty()) return 38;
    const auto empty_request = single_service.build_training_request(jocelin::config::cpu_device());
    if (!empty_request.samples.samples.front().regions.empty() ||
        QImage(empty_mask) != empty_target) return 39;

    // Read-only storage still supplies a valid foreground target.
    const QString validity_mask = root.filePath("masks/validity.png");
    if (!source_mask.save(validity_mask)) return 50;
    const auto original_permissions = QFile::permissions(validity_mask);
    if (!QFile::setPermissions(validity_mask, original_permissions &
            ~(QFileDevice::WriteOwner | QFileDevice::WriteUser |
              QFileDevice::WriteGroup | QFileDevice::WriteOther))) return 51;
    const bool read_only = !QFileInfo(validity_mask).isWritable();
    single_service.set_segmentation_mask("single", QImage(validity_mask));
    single_service.refresh_quality();
    const auto read_only_sample = single_service.binding().samples.front();
    if (!QFile::setPermissions(validity_mask, original_permissions)) return 52;
    if (!read_only || read_only_sample.annotation_state != "annotated" ||
        !read_only_sample.quality_issues.empty()) return 53;

    // Unrelated diagnostics do not decide annotation validity.
    auto diagnosed_sample = read_only_sample;
    diagnosed_sample.quality_issues = {"source sample is missing from the Dataset"};
    studio::commit_segmentation_mask(single_service.binding().classes, diagnosed_sample, QImage(validity_mask));
    if (diagnosed_sample.annotation_state != "annotated" || diagnosed_sample.quality_issues.empty()) return 54;
    studio::import_segmentation_annotation(single_service.binding().classes, diagnosed_sample, validity_mask);
    if (diagnosed_sample.annotation_state != "annotated") return 55;

    // The imported target is independent of its source mask file.
    QFile::remove(validity_mask);
    single_service.refresh_quality();
    auto& canonical_target = single_service.binding().samples.front();
    if (canonical_target.annotation_state != "annotated") return 56;
    const auto valid_regions = canonical_target.regions;
    canonical_target.regions.front().vRun.front().end = 99;
    single_service.refresh_quality();
    if (canonical_target.annotation_state != "unannotated") return 57;
    canonical_target.regions = valid_regions;
    single_service.refresh_quality();
    if (canonical_target.annotation_state != "annotated") return 58;
    canonical_target.regions.front().vRun.front().label = 99;
    single_service.refresh_quality();
    if (canonical_target.annotation_state != "unannotated") return 59;
    canonical_target.regions = valid_regions;
    single_service.refresh_quality();
    if (canonical_target.annotation_state != "annotated") return 60;

    studio::WorkflowDocument cls_document;
    const int second_source_node_id = cls_document.graph.add_node(studio::NodeKind::DatasetInput);
    const int second_node_id = cls_document.graph.add_task_node({"cls"});
    auto& cls_dataset = std::get<studio::DatasetConfig>(cls_document.graph.node(second_source_node_id).config);
    cls_dataset.items.push_back({single_image_path.toStdString(), {}, true, "cls-sample"});
    cls_document.graph.connect(second_source_node_id, 0, second_node_id, 0);
    auto& cls_task = std::get<studio::TaskNodeConfig>(cls_document.graph.node(second_node_id).config);
    cls_task.model_index = 0;
    cls_task.model_scale = "s";
    cls_task.training.output_directory = root.filePath("models").toStdString();
    cls_task.inference_output_directory = root.filePath("results").toStdString();
    studio::TaskWorkspaceService cls_service(cls_document.graph, second_node_id);
    cls_service.synchronize();
    if (!cls_service.binding().classes.empty()) return 40;
    const std::string cat = "class-cat", dog = "class-dog";
    cls_service.binding().classes = {
        {dog, "dog", "#112233", true, false},
        {cat, "cat", "#445566", true, false}};
    cls_service.set_sample_split("cls-sample", "train");
    if (cls_service.binding().samples.front().annotation_state != "unannotated") return 41;
    auto cls_model = inference_model;
    cls_model.task = jocelin::config::ToolType::Cls;
    cls_model.model_index = 0;
    cls_model.model_scale = jocelin::config::ModelScale::S;
    cls_model.classes = {{"other-dog", "dog"}, {"other-cat", "cat"}};
    cls_model.creation_mode = jocelin::model::ModelCreationMode::Import;
    cls_model.imported_from_software_training = true;
    if (!cls_service.training_class_space_matches(cls_model)) return 77;
    std::reverse(cls_model.classes.begin(), cls_model.classes.end());
    if (cls_service.training_class_space_matches(cls_model) || !cls_service.inference_class_space_matches(cls_model)) return 78;
    auto resume_model = cls_model;
    resume_model.creation_mode = jocelin::model::ModelCreationMode::NewTraining;
    resume_model.classes = {{cat, "cat"}, {dog, "dog"}};
    for (const auto& id : {cat, dog}) {
        cls_service.set_class_for_sample("cls-sample", id);
        const auto training = cls_service.build_training_request(jocelin::config::cpu_device());
        const int label = id == cat ? 1 : 0;
        if (training.config.num_classes != 2 ||
            training.samples.samples.front().class_label != label ||
            training.samples.samples.front().annotation_state != jocelin::meta::AiMetaData::AnnotationState::Annotated)
            return 42;
        const auto inference = cls_service.build_inference_request(
            jocelin::config::cpu_device(), cls_model, inference_weight);
        if (!inference.samples.targets.front().available ||
            inference.samples.targets.front().class_label != (id == cat ? 0 : 1) ||
            inference.request.config.num_classes != 2) return 43;
        const auto resumed = cls_service.build_training_request(jocelin::config::cpu_device(),
            {jocelin::config::WeightMode::Resume, inference_weight.path}, &resume_model);
        if (resumed.config.num_classes != 2 ||
            resumed.samples.samples.front().class_label != (id == cat ? 0 : 1)) return 48;
    }
    for (const std::vector<jocelin::model::ModelClass>& incompatible : {
             std::vector<jocelin::model::ModelClass>{{"source-cat", "cat"}},
             std::vector<jocelin::model::ModelClass>{{"source-cat", "cat"}, {"source-dog", "dog"}, {"source-pig", "pig"}},
             std::vector<jocelin::model::ModelClass>{{"source-cat", "cat"}, {"source-pig", "pig"}}}) {
        auto incompatible_model = cls_model;
        incompatible_model.classes = incompatible;
        if (cls_service.inference_class_space_matches(incompatible_model) ||
            cls_service.training_class_space_matches(incompatible_model)) return 79;
        try {
            (void)cls_service.build_inference_request(jocelin::config::cpu_device(), incompatible_model, inference_weight);
            return 80;
        } catch (const std::runtime_error&) {
        }
    }
    cls_service.move_class(cat, -1);
    cls_service.rename_class(dog, "canine");
    const auto reordered = cls_service.build_training_request(jocelin::config::cpu_device());
    if (reordered.samples.samples.front().class_label != 1 ||
        cls_service.training_classes().back().name != "canine") return 44;
    cls_document.positions = {{second_source_node_id, {0, 0}}, {second_node_id, {100, 0}}};
    auto reopened_cls = studio::parse_workflow(studio::serialize_workflow(cls_document.graph, cls_document.positions).json);
    studio::TaskWorkspaceService reopened_service(reopened_cls.graph, second_node_id);
    if (reopened_service.build_training_request(jocelin::config::cpu_device()).samples.samples.front().class_label != 1)
        return 45;
    cls_service.binding().samples.front().class_label = 99;
    cls_service.refresh_quality();
    if (cls_service.binding().samples.front().annotation_state != "unannotated") return 46;
    cls_service.set_class_for_sample("cls-sample", dog);
    cls_service.remove_class(dog);
    if (cls_service.binding().samples.front().annotation_state != "unannotated" ||
        cls_service.binding().samples.front().class_label != -1) return 47;
    for (const std::string task_name : {"cls", "sg", "od"}) {
        const int node = cls_document.graph.add_task_node({task_name});
        studio::TaskWorkspaceService editor(cls_document.graph, node);
        const std::string cat_id = editor.add_class("cat");
        const std::string dog_id = editor.add_class("dog");
        editor.add_class("pig");
        const int first_label = task_name == "sg" ? 1 : 0;
        for (int index = 0; index < 3; ++index) {
            studio::TaskSampleBinding sample;
            sample.annotation_state = "annotated";
            const int label = first_label + index;
            if (task_name == "cls") {
                sample.class_label = label;
            } else if (task_name == "sg") {
                sample.regions.emplace_back(jocelin::geo::Region({{index, 1, 3, label}}));
            } else {
                sample.bbox_comps.push_back({label, {0, 10.0 + index, 10, 4, 4}});
            }
            editor.binding().samples.push_back(std::move(sample));
        }
        editor.move_class(cat_id, 1);
        editor.move_class(cat_id, 1);
        const auto& targets = editor.binding().samples;
        const auto label_of = [&task_name](const studio::TaskSampleBinding& sample) {
            if (task_name == "cls") return sample.class_label;
            if (task_name == "sg") return sample.regions.front().vRun.front().label;
            return sample.bbox_comps.front().class_label;
        };
        if (label_of(targets[0]) != first_label + 2 || label_of(targets[1]) != first_label ||
            label_of(targets[2]) != first_label + 1) return 81;
        editor.remove_class(dog_id);
        if (targets[1].annotation_state != "unannotated" || label_of(targets[0]) != first_label + 1 ||
            label_of(targets[2]) != first_label || (task_name == "od" && targets[2].bbox_comps.front().box.cx() != 12)) return 82;
    }

    // SG patch training admits only selected, annotated and healthy Train and
    // Validation source samples, keeps Test images out, and never copies a
    // sample into a derived validation split.
    studio::WorkflowDocument patch_document;
    const int patch_source_node_id =
        patch_document.graph.add_node(studio::NodeKind::DatasetInput);
    const int patch_node_id = patch_document.graph.add_task_node({"sg"});
    patch_document.graph.connect(patch_source_node_id, 0, patch_node_id, 0);
    auto& patch_dataset = std::get<studio::DatasetConfig>(
        patch_document.graph.node(patch_source_node_id).config);
    patch_dataset.directory = temporary.path().toStdString();
    for (int index = 0; index < 3; ++index) {
        const QString image_path = root.filePath(QString("images/patch-%1.png").arg(index));
        QImage image(16, 12, QImage::Format_RGB888);
        image.fill(Qt::green);
        if (!image.save(image_path)) {
            return 83;
        }
        patch_dataset.items.push_back(
            {image_path.toStdString(), {}, true, QString("patch-%1").arg(index).toStdString()});
    }
    auto& patch_task = std::get<studio::TaskNodeConfig>(
        patch_document.graph.node(patch_node_id).config);
    patch_task.model_index = 0;
    patch_task.model_scale = "s";
    patch_task.training.output_directory = root.filePath("models").toStdString();
    patch_task.inference_output_directory = root.filePath("results").toStdString();
    patch_task.training.by_patch = true;
    patch_task.training.patch_size = {128, 256};
    patch_task.training.step_size = {64, 128};
    patch_task.dataset_binding.split_settings.train_percent = 75;
    patch_task.dataset_binding.split_settings.validation_percent = 25;
    studio::TaskWorkspaceService patch_service(patch_document.graph, patch_node_id);
    patch_service.synchronize();
    patch_service.add_class("foreground");
    for (int index = 0; index < 3; ++index) {
        const std::string sample_id = QString("patch-%1").arg(index).toStdString();
        patch_service.set_segmentation_sample_empty(sample_id);
        patch_service.set_sample_split(sample_id,
            index == 0 ? "validation" : index == 1 ? "train" : "test");
    }
    const auto patch_request =
        patch_service.build_training_request(jocelin::config::cpu_device());
    if (patch_request.samples.samples.size() != 2 ||
        !patch_request.config.by_patch ||
        patch_request.config.patch_size != std::array<int, 2>{128, 256} ||
        patch_request.config.step_size != std::array<int, 2>{64, 128} ||
        std::abs(patch_request.config.patch_train_ratio - 0.75) > 1e-9) {
        return 84;
    }
    const auto patch_split = [&patch_request](const std::string& sample_id) {
        for (const auto& sample : patch_request.samples.samples) {
            if (sample.sample_id == sample_id) return sample.split;
        }
        throw std::runtime_error("patch request is missing " + sample_id);
    };
    if (patch_split("patch-0") != jocelin::meta::AiMetaData::Split::Validation ||
        patch_split("patch-1") != jocelin::meta::AiMetaData::Split::Train ||
        std::any_of(patch_request.samples.samples.begin(), patch_request.samples.samples.end(),
            [](const jocelin::meta::AiMetaData& sample) { return sample.sample_id == "patch-2"; })) {
        return 85;
    }
    // A single Validation source sample is enough for a patch run.
    patch_service.set_sample_split("patch-1", "test");
    const auto validation_only =
        patch_service.build_training_request(jocelin::config::cpu_device());
    if (validation_only.samples.samples.size() != 1 ||
        validation_only.samples.samples.front().sample_id != "patch-0") {
        return 86;
    }
    patch_service.set_sample_split("patch-1", "train");
    const auto rejects_patch = [&patch_service] {
        try {
            (void)patch_service.build_training_request(jocelin::config::cpu_device());
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    patch_task.training.patch_size = {95, 33};
    patch_task.training.step_size = {64, 32};
    const auto aligned_patch = patch_service.build_training_request(jocelin::config::cpu_device());
    if (aligned_patch.config.patch_size != std::array<int, 2>{96, 64} ||
        aligned_patch.config.step_size != std::array<int, 2>{64, 32} ||
        patch_task.training.patch_size != std::array<int, 2>{95, 33}) {
        return 87;
    }
    patch_task.training.patch_size = {128, 256};
    patch_task.training.step_size = {256, 128};
    if (!rejects_patch()) return 88;
    patch_task.training.step_size = {64, 128};
    patch_task.dataset_binding.split_settings.train_percent = 0;
    patch_task.dataset_binding.split_settings.validation_percent = 0;
    if (!rejects_patch()) return 89;
    patch_task.dataset_binding.split_settings.train_percent = 75;
    patch_task.dataset_binding.split_settings.validation_percent = 25;

    // A model carries the patch settings of its own run; inference and disk
    // Resume follow the model while a new job follows the Task.
    jocelin::model::ModelEntry patch_model;
    patch_model.id = "patch-model";
    patch_model.task = jocelin::config::ToolType::Sg;
    patch_model.model_index = 0;
    patch_model.model_scale = jocelin::config::ModelScale::S;
    patch_model.classes = patch_service.training_classes();
    patch_model.image_width = 512;
    patch_model.image_height = 512;
    const QString patch_model_directory = root.filePath("models/patch-model");
    if (!QDir().mkpath(patch_model_directory)) {
        return 90;
    }
    patch_model.asset_directory = patch_model_directory.toStdString();
    jocelin::model::ModelWeight patch_weight;
    patch_weight.id = "libtorch_fp32";
    patch_weight.path = root.filePath("models/patch-model/last.pt").toStdString();
    patch_model.weights.push_back(patch_weight);
    const auto whole_image_inference = patch_service.build_inference_request(
        jocelin::config::cpu_device(), patch_model, patch_weight);
    if (whole_image_inference.request.config.by_patch) return 91;
    QFile run_record(QDir(patch_model_directory).filePath("run.json"));
    if (!run_record.open(QIODevice::WriteOnly)) {
        return 92;
    }
    run_record.write(QJsonDocument(QJsonObject{
        {"format", "deep_learning_training_run"},
        {"by_patch", true},
        {"patch_size", QJsonArray{128, 256}},
        {"step_size", QJsonArray{64, 128}}}).toJson());
    run_record.close();
    patch_task.patch_repair = studio::PatchRepairMode::Strong;
    const auto patch_inference = patch_service.build_inference_request(
        jocelin::config::cpu_device(), patch_model, patch_weight);
    if (!patch_inference.request.config.by_patch ||
        patch_inference.request.config.patch_repair_width != std::array<int, 2>{32, 51} ||
        patch_inference.request.config.patch_size != std::array<int, 2>{128, 256} ||
        patch_inference.request.config.step_size != std::array<int, 2>{128, 256}) {
        return 93;
    }
    patch_task.training.by_patch = false;
    const auto resumed = patch_service.build_training_request(
        jocelin::config::cpu_device(),
        {jocelin::config::WeightMode::Resume, patch_weight.path}, &patch_model);
    if (!resumed.config.by_patch ||
        resumed.config.patch_size != std::array<int, 2>{128, 256} ||
        resumed.config.step_size != std::array<int, 2>{64, 128}) {
        return 94;
    }
    const auto new_job = patch_service.build_training_request(jocelin::config::cpu_device());
    if (new_job.config.by_patch) return 95;

    // Streamed Qt aggregation uses persisted per-image Core evaluation data.
    const auto make_metric_model = [](const std::string& task_name) {
        jocelin::model::ModelEntry model;
        model.id = "metric_model";
        model.name = "Metric model";
        model.task = jocelin::config::tool_type_from_string(task_name);
        model.model_index = 0;
        model.model_scale = jocelin::config::ModelScale::S;
        model.classes = {{"metric-zero", "zero"}, {"metric-one", "one"}};
        return model;
    };
    const auto make_cl_reference = [](const std::string& sample_id, int predicted,
                                      std::optional<int> target) {
        studio::ResultReference reference;
        reference.source_sample_id = sample_id;
        jocelin::result::cls::ClsResult value;
        value.image_path = "dataset/input.png";
        value.predicted_class = predicted;
        value.target_class = target;
        reference.result = std::move(value);
        return reference;
    };
    studio::WorkflowGraph cls_metric_graph;
    const int cls_metric_node = cls_metric_graph.add_task_node({"cls"});
    auto& cls_metric_task = std::get<studio::TaskNodeConfig>(
        cls_metric_graph.node(cls_metric_node).config);
    cls_metric_task.model_list.restore({make_metric_model("cls")}, 2);
    studio::TaskWorkspaceService cls_metric_service(cls_metric_graph, cls_metric_node);
    studio::InferenceResultSet cls_metric_set;
    cls_metric_set.model_id = "metric_model";
    cls_metric_set.weight_id = "metric_weight";
    cls_metric_set.samples.push_back(make_cl_reference("s1", 0, 0));
    cls_metric_set.samples.push_back(make_cl_reference("s2", 1, 1));
    cls_metric_set.samples.push_back(make_cl_reference("s3", 0, 1));
    cls_metric_set.samples.push_back(make_cl_reference("s4", 0, std::nullopt));
    const auto cls_metric_all = cls_metric_service.classification_metrics(cls_metric_set);
    if (!cls_metric_all.available || std::abs(cls_metric_all.accuracy - 2.0 / 3.0) > 1e-12 ||
        cls_metric_all.confusion_matrix.size() != 3 ||
        cls_metric_all.per_class_precision.size() != 2 ||
        std::abs(cls_metric_all.precision - 0.75) > 1e-12) {
        return 96;
    }
    const QSet<QString> cls_scope{"s1", "s2"};
    const auto cls_metric_scoped = cls_metric_service.classification_metrics(cls_metric_set, &cls_scope);
    const QSet<QString> cls_old_scope{"s4"};
    if (!cls_metric_scoped.available || cls_metric_scoped.accuracy != 1.0 ||
        cls_metric_service.classification_metrics(cls_metric_set, &cls_old_scope).available) {
        return 97;
    }

    studio::WorkflowGraph sg_metric_graph;
    const int sg_metric_node = sg_metric_graph.add_task_node({"sg"});
    auto& sg_metric_task = std::get<studio::TaskNodeConfig>(
        sg_metric_graph.node(sg_metric_node).config);
    sg_metric_task.model_list.restore({make_metric_model("sg")}, 2);
    studio::TaskWorkspaceService sg_metric_service(sg_metric_graph, sg_metric_node);
    const auto sg_first = jocelin::metric::sg::evaluate_confusion_matrix({{4, 1}, {1, 4}});
    const auto sg_second = jocelin::metric::sg::evaluate_confusion_matrix({{1, 0}, {0, 0}});
    studio::InferenceResultSet sg_metric_set;
    sg_metric_set.model_id = "metric_model";
    sg_metric_set.weight_id = "metric_weight";
    for (const auto& [sample_id, metrics] : std::vector<std::pair<std::string, jocelin::metric::sg::SgMetrics>>{
             {"sg1", sg_first}, {"sg2", sg_second},
             {"sg-old", jocelin::metric::sg::SgMetrics{}}}) {
        studio::ResultReference reference;
        reference.source_sample_id = sample_id;
        jocelin::result::sg::SgResult value;
        value.image_path = "dataset/input.png";
        value.metrics = metrics;
        reference.result = std::move(value);
        sg_metric_set.samples.push_back(std::move(reference));
    }
    const auto sg_metric_all = sg_metric_service.segmentation_metrics(sg_metric_set);
    const auto sg_expected = jocelin::metric::sg::evaluate_confusion_matrix({{5, 1}, {1, 4}});
    const QSet<QString> sg_scope{"sg2"};
    const QSet<QString> sg_old_scope{"sg-old"};
    if (!sg_metric_all.available || sg_metric_all.confusion_matrix != sg_expected.confusion_matrix ||
        sg_metric_all.mean_iou != sg_expected.mean_iou ||
        !sg_metric_service.segmentation_metrics(sg_metric_set, &sg_scope).available ||
        sg_metric_service.segmentation_metrics(sg_metric_set, &sg_old_scope).available) {
        return 98;
    }

    studio::WorkflowGraph od_metric_graph;
    const int od_metric_node = od_metric_graph.add_task_node({"od"});
    auto& od_metric_task = std::get<studio::TaskNodeConfig>(
        od_metric_graph.node(od_metric_node).config);
    od_metric_task.model_list.restore({make_metric_model("od")}, 2);
    studio::TaskWorkspaceService od_metric_service(od_metric_graph, od_metric_node);
    studio::InferenceResultSet od_metric_set;
    od_metric_set.model_id = "metric_model";
    od_metric_set.weight_id = "metric_weight";
    const auto add_od_metric = [&od_metric_set](const std::string& sample_id,
                                                std::optional<jocelin::metric::od::OdImageEvaluation> evaluation) {
        studio::ResultReference reference;
        reference.source_sample_id = sample_id;
        jocelin::result::od::OdResult value;
        value.image_path = "dataset/input.png";
        value.evaluation = std::move(evaluation);
        reference.result = std::move(value);
        od_metric_set.samples.push_back(std::move(reference));
    };
    jocelin::metric::od::OdImageEvaluation positive;
    positive.per_class = {{1, 0, 0, 0.8}, {0, 1, 1, 0.0}};
    jocelin::metric::od::OdImageEvaluation negative;
    negative.per_class = {{0, 2, 0, 0.0}, {0, 0, 0, 0.0}};
    add_od_metric("od1", positive);
    add_od_metric("od2", negative);
    add_od_metric("od-old", std::nullopt);
    const auto od_metric_all = od_metric_service.detection_metrics(od_metric_set);
    const auto od_overall = od_metric_all.overall();
    const QSet<QString> od_scope{"od1"};
    const QSet<QString> od_old_scope{"od-old"};
    if (!od_metric_all.available() || od_metric_all.sample_count != 2 ||
        od_overall.tp != 1 || od_overall.fp != 3 || od_overall.fn != 1 ||
        od_metric_all.negative_image_count != 1 || od_metric_all.negative_false_positives != 2 ||
        !od_overall.precision().has_value() || *od_overall.precision() != 0.25 ||
        !od_overall.recall().has_value() || *od_overall.recall() != 0.5 ||
        !od_overall.mean_matched_iou().has_value() || *od_overall.mean_matched_iou() != 0.8 ||
        !od_metric_all.false_positives_per_negative_image().has_value() ||
        *od_metric_all.false_positives_per_negative_image() != 2.0 ||
        od_metric_service.detection_metrics(od_metric_set, &od_scope).sample_count != 1 ||
        od_metric_service.detection_metrics(od_metric_set, &od_old_scope).available()) {
        return 99;
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 90;
}
