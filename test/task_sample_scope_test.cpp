#include "modules/task/application/task_workspace_service.h"
#include "modules/task/application/task_dataset_binding.h"

#include <QCoreApplication>
#include <QImage>
#include <QTemporaryDir>

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void check_task(const std::string& kind, const QString& path, const QString& output) {
    studio::WorkflowGraph graph;
    const int source = graph.add_node(studio::NodeKind::DatasetInput);
    const int node = graph.add_task_node({kind});
    studio::DatasetConfig& dataset = std::get<studio::DatasetConfig>(graph.node(source).config);
    // Separate paths avoid the filename aliases accepted by inference scope selection.
    for (const std::string& split : {"train", "validation", "test", "unassigned"}) {
        dataset.items.push_back({(path + QString::fromStdString(split) + ".png").toStdString(), {}, true, split});
    }
    graph.connect(source, 0, node, 0);
    studio::TaskWorkspaceService service(graph, node);
    service.task().training.output_directory = output.toStdString();
    service.task().inference_output_directory = output.toStdString();
    const std::string class_id = service.add_class("object");
    for (const studio::TaskSampleBinding& sample : service.binding().samples) {
        service.set_sample_split(sample.sample_id, sample.sample_id);
        if (sample.sample_id == "unassigned") {
            continue;
        }
        if (kind == "cls") {
            service.set_class_for_sample(sample.sample_id, class_id);
        } else if (kind == "sg") {
            QImage mask(32, 24, QImage::Format_Grayscale8);
            mask.fill(studio::annotation_class_label(service.binding(), class_id));
            service.set_segmentation_mask(sample.sample_id, mask);
        } else {
            service.set_detection_boxes(sample.sample_id, {{0, {0, 12, 10, 8, 6}, std::nullopt}});
        }
    }
    service.refresh_quality();
    const jocelin::training::TrainingRequest training = service.build_training_request(jocelin::config::cpu_device());
    require(training.samples.samples.size() == 2 &&
        std::all_of(training.samples.begin(), training.samples.end(), [](const auto& sample) {
            return sample.sample_id == "train" || sample.sample_id == "validation";
        }), "test or unassigned data leaked into a Core training request");

    // Prediction is allowed for every split, including a sample with no supervision.
    jocelin::model::ModelEntry model;
    model.task = jocelin::config::tool_type_from_string(kind);
    model.model_index = service.task().model_index;
    model.model_scale = jocelin::config::model_scale_from_string(service.task().model_scale);
    model.image_width = 320;
    model.image_height = 320;
    model.classes = service.training_classes();
    jocelin::model::ModelWeight weight;
    weight.id = "test-weight";
    weight.path = "fixture.pt";
    model.weights.push_back(weight);
    service.binding().samples.back().image_rois = {QRect(2, 3, 14, 12)};
    const studio::InferenceInputs inference =
        service.build_inference_request(jocelin::config::cpu_device(), model, weight);
    require(inference.samples.image_paths.size() == 4,
        "test or default-test data became unavailable for inference");

    require(!inference.samples.targets.back().available &&
            inference.samples.targets.back().roi == cv::Rect(2, 3, 14, 12) &&
            !inference.samples.targets.front().roi, "per-image ROI lost on unannotated inference");

    service.set_sample_split("validation", "unassigned");
    const jocelin::training::TrainingRequest derived = service.build_training_request(jocelin::config::cpu_device());
    require(std::all_of(derived.samples.begin(), derived.samples.end(), [](const auto& sample) {
        return sample.sample_id == "train";
    }), "derived validation used test or unassigned data");
    // Keep a positive validation sample while testing an additional unlabeled input.
    service.set_sample_split("validation", "validation");
    service.set_sample_split("unassigned", "train");
    const auto mixed = service.build_training_request(jocelin::config::cpu_device());
    const auto target = std::find_if(mixed.samples.begin(), mixed.samples.end(),
        [](const auto& sample) { return sample.sample_id == "unassigned"; });
    require(service.binding().samples.back().annotation_state == "unannotated",
            "building a training request changed the annotation record");
    if (kind == "cls") {
        require(target == mixed.samples.end(), "classification included an image without a class label");
    } else {
        require(target != mixed.samples.end() && target->regions.empty() && target->bbox_comps.empty() &&
                target->annotation_state == jocelin::meta::AiMetaData::AnnotationState::Annotated,
                "SG or OD did not submit an empty target for an unlabeled input");
    }
}

} // namespace

int check_task_scope(int argc, char** argv) try {
    QCoreApplication application(argc, argv);
    QTemporaryDir temporary;
    require(temporary.isValid(), "cannot create scope fixture");
    QImage image(32, 24, QImage::Format_RGB888);
    image.fill(Qt::white);
    for (const QString& split : {"train", "validation", "test", "unassigned"}) {
        require(image.save(temporary.filePath(split + ".png")), "cannot save scope fixture");
    }
    for (const std::string& task : {"cls", "sg", "od"}) {
        check_task(task, temporary.path() + "/", temporary.path());
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
