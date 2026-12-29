#pragma once

#include <common/config/ai_config.h>
#include <common/config/augment.h>
#include <common/geometry/annular.h>
#include <common/geometry/run.h>
#include <common/config/runtime_route.h>
#include <common/meta/bbox_comp.h>
#include <common/model/model_list.h>
#include <inference/inference_service.h>
#include <Result/od/od_result.h>
#include <Result/sg/sg_result.h>

#include <QRect>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace studio {

enum class DataType { Dataset };
enum class PortDirection { Input, Output };
enum class NodeKind { DatasetInput, TaskConfig };

struct PortSpec {
    std::string name;
    DataType data_type = DataType::Dataset;
    PortDirection direction = PortDirection::Input;
    bool required = false;
    size_t max_connections = 1;
};

struct DatasetConfig {
    struct Item {
        std::string path;
        std::string error;
        bool valid = true;
        // Stable raw-asset sample identity. Items sharing this identity belong
        // to the same bucket; standard current imports create one item per id.
        std::string sample_id;
    };

    std::string directory;
    // Imported resources are the authoritative dataset inventory. The
    // directory is only the common source root when one exists.
    std::vector<Item> items;
    // Number of images packed into one sample (one metadata image_paths
    // entry). Plain sg/cls use 1; multi-image variants pack more.
    int bucket_capacity = 1;
};

struct AnnotationClass {
    // Stable semantic identity. It is never derived from vector position.
    std::string id;
    std::string name;
    std::string color;
    bool visible = true;
    bool locked = false;
};

struct TaskSampleBinding {
    std::string sample_id;
    std::vector<std::string> image_paths;
    bool selected = true;
    std::vector<jocelin::geo::Region> regions;
    // Optional task-agnostic training exclusion mask. Non-zero pixels are
    // hidden from the network input and excluded from dense supervision.
    std::string training_mask_path;
    int class_label = -1;
    std::string split = "unassigned";
    std::string annotation_state = "unannotated";
    // Runtime diagnostics derived from Dataset binding and task checks.
    std::vector<std::string> quality_issues;
    // Automatic assignments can be recalculated when split settings change.
    // Manual assignments are preserved until the user explicitly restores
    // this sample to automatic mode.
    bool split_manual = false;
    // OD annotations use horizontal boxes in source-image pixels.
    std::vector<jocelin::meta::BboxComp> bbox_comps;
    // Indexed by image_paths. A null rectangle uses the full image.
    std::vector<QRect> image_rois;
    // Indexed by image_paths. A non-valid annulus is unset.
    std::vector<jocelin::geo::Annulus> image_annuli;
    QRect image_roi(size_t index) const {
        return index < image_rois.size() ? image_rois[index] : QRect{};
    }
    jocelin::geo::Annulus image_annulus(size_t index) const {
        return index < image_annuli.size() ? image_annuli[index] : jocelin::geo::Annulus{};
    }
};

struct DatasetSplitSettings {
    int train_percent = 80;
    int validation_percent = 20;
    int test_percent = 0;
    std::uint32_t seed = 42;
    std::string strategy = "stratified";
};

struct TaskPreprocessingSettings {
    bool normalize = true;
    bool bgr_to_rgb = true;
};

struct TaskDatasetBinding {
    int source_node_id = 0;
    std::vector<TaskSampleBinding> samples;
    std::vector<AnnotationClass> classes;
    DatasetSplitSettings split_settings;
    TaskPreprocessingSettings preprocessing;
    // Last verified bucket configuration; source_node_id remains edge-derived.
    // Zero denotes a fresh binding, including an empty Dataset before first sync.
    int bucket_capacity = 0;
};

struct TrainingSettings {
    // Runtime hyperparameter owned by the Task node, not the Dataset node.
    int batch_size = 8;
    int epochs = 100;
    int save_interval = 1;
    float learning_rate = 0.001f;
    float weight_decay = 0.0001f;
    int image_width = 512;
    int image_height = 512;
    // SG patch mode. Sizes follow Core and are ordered (height, width).
    bool by_patch = false;
    std::array<int, 2> patch_size{512, 512};
    std::array<int, 2> step_size{512, 512};
    int workers = 4;
    std::string optimizer = "adam";
    std::string scheduler = "cosine";
    jocelin::config::Augment augment;
    std::string output_directory;
};

struct ResultReference {
    std::string source_sample_id;
    std::variant<jocelin::result::cls::ClsResult, jocelin::result::sg::SgResult, jocelin::result::od::OdResult,
                 jocelin::result::ad::AdResult> result;
    // Optional Qt scheduler observation: average per-image inference time in
    // milliseconds for the batch that produced this result record.
    std::optional<double> inference_time_ms = std::nullopt;
};

struct InferenceResultSet {
    std::string model_id;
    std::string weight_id;
    std::string weight_format = "libtorch";
    std::string result_directory;
    std::vector<ResultReference> samples;
    mutable std::optional<jocelin::inference::InferenceMetric> full_metrics;
};

struct TaskRuntimeState {
    TaskRuntimeState();
    std::string task_id;
    // Points at a row in the owning TaskNode's ModelList.
    // Training state, progress, and checkpoint ownership live on that row.
    std::string training_model_id;
    std::string inference_status = "idle";
    std::vector<InferenceResultSet> results;
};

enum class PatchRepairMode { Light, Medium, Strong };

struct TaskNodeConfig {
    std::string task;
    int model_index = 0;
    std::string model_scale;
    jocelin::config::Device device;
    TrainingSettings training;
    int inference_batch_size = 1;
    PatchRepairMode patch_repair = PatchRepairMode::Light; // SG inference preference for this node.
    std::string inference_output_directory;
    bool inference_use_all_images = true;
    std::vector<std::string> inference_images;
    jocelin::config::AiConfig inference_config;
    TaskDatasetBinding dataset_binding;
    jocelin::model::ModelList model_list;
    TaskRuntimeState runtime;
};

using NodeConfig = std::variant<DatasetConfig, TaskNodeConfig>;

struct Node {
    int node_id = 0;
    NodeKind kind = NodeKind::DatasetInput;
    NodeConfig config = DatasetConfig{};
};

struct Connection {
    int from_node_id = 0;
    size_t from_port = 0;
    int to_node_id = 0;
    size_t to_port = 0;

    bool operator==(const Connection& other) const {
        return from_node_id == other.from_node_id && from_port == other.from_port &&
               to_node_id == other.to_node_id && to_port == other.to_port;
    }
};

struct ValidationIssue {
    int node_id = 0;
    int port_index = -1;
    std::string message;
};

struct CreateTaskNodeRequest {
    std::string task;
};

class WorkflowGraph {
public:
    int add_node(NodeKind kind);
    int add_task_node(const CreateTaskNodeRequest& request);
    void restore_nodes(std::vector<Node> nodes, int next_node_id);
    int next_node_id() const { return next_node_id_; }
    void remove_node(int node_id);
    int annotation_predecessor(int source, int target) const;
    void connect(int from_node_id, size_t from_port, int to_node_id, size_t to_port,
                 bool inherit_annotations = false);
    void remove_connection(const Connection& connection);
    Node& node(int node_id);
    const Node& node(int node_id) const;
    const std::map<int, Node>& nodes() const { return nodes_; }
    const std::vector<Connection>& connections() const { return connections_; }
    std::vector<ValidationIssue> validate_for_execution() const;

    static std::string name(NodeKind kind);
    static std::string data_type_name(DataType type);
    static const std::vector<PortSpec>& input_ports(NodeKind kind);
    static const std::vector<PortSpec>& output_ports(NodeKind kind);

private:
    std::vector<int> topological_order() const;
    std::vector<ValidationIssue> validate_structure() const;

    int next_node_id_ = 1;
    std::map<int, Node> nodes_;
    std::vector<Connection> connections_;
};

} // namespace studio
