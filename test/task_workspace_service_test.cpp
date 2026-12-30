#include "modules/task/application/task_workspace_service.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/workflow/storage/workflow_document.h"

#include <QCoreApplication>
#include <QImage>
#include <QTemporaryDir>
#include <algorithm>
#include <iostream>
#include <stdexcept>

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
    if (!temporary.isValid()) { return 1; }

    studio::WorkflowDocument document;
    const int source = document.graph.add_node(studio::NodeKind::DatasetInput);
    const int node = document.graph.add_task_node({"sg"});
    document.positions = {{source, {-220, 0}}, {node, {120, 0}}};
    auto& dataset = std::get<studio::DatasetConfig>(document.graph.node(source).config);
    dataset.directory = temporary.path().toStdString();
    QImage image(16, 12, QImage::Format_RGB888);
    image.fill(Qt::white);
    for (const QString& id : {"first", "second"}) {
        const QString path = temporary.filePath(id + ".png");
        if (!image.save(path)) { return 2; }
        dataset.items.push_back({path.toStdString(), {}, true, id.toStdString()});
    }
    document.graph.connect(source, 0, node, 0);
    studio::TaskWorkspaceService service(document.graph, node);
    service.synchronize();
    const std::string road = service.add_class("road");
    const std::string vehicle = service.add_class("vehicle");
    const auto& binding = service.binding();
    const auto& first = binding.samples.at(0);
    const auto& second = binding.samples.at(1);
    QImage mask(image.size(), QImage::Format_Grayscale8);
    mask.fill(1);
    service.set_segmentation_mask(first.sample_id, mask);
    mask.fill(2);
    service.set_segmentation_mask(second.sample_id, mask);
    service.move_class(road, 1);
    if (studio::annotation_class_label(binding, road) != 2 ||
        first.regions.at(0).vRun.at(0).label != 2 ||
        second.regions.at(0).vRun.at(0).label != 1) {
        throw std::runtime_error("class reorder changed annotation identity");
    }
    service.remove_class(road);
    if (!first.regions.empty() || first.annotation_state != "unannotated" ||
        second.regions.at(0).vRun.at(0).label != studio::annotation_class_label(binding, vehicle)) {
        throw std::runtime_error("class removal lost or reassigned a target");
    }

    service.set_sample_split(first.sample_id, "validation");
    service.assign_reproducible_split(70, 30, 0, 271828);
    if (first.split != "validation" || !first.split_manual) {
        throw std::runtime_error("automatic split overwrote a manual assignment");
    }

    mask.fill(0);
    service.set_segmentation_mask(second.sample_id, mask);
    service.set_segmentation_sample_empty(first.sample_id);
    const auto restored = studio::parse_workflow(
        studio::serialize_workflow(document.graph, document.positions).json);
    const auto& saved = std::get<studio::TaskNodeConfig>(restored.graph.node(node).config).dataset_binding;
    for (const auto& original : binding.samples) {
        const auto found = std::find_if(saved.samples.begin(), saved.samples.end(), [&](const auto& sample) {
            return sample.sample_id == original.sample_id;
        });
        const bool confirmed = original.sample_id == first.sample_id;
        if (found == saved.samples.end() || found->annotation_state != (confirmed ? "annotated" : "unannotated")) {
            throw std::runtime_error("round trip lost a sample or changed its background confirmation");
        }
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 90;
}
