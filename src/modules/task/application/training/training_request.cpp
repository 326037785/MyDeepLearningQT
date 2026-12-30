#include "modules/task/application/task_workspace_service.h"
#include "modules/task/application/training/training_fields.h"
#include "modules/task/application/catalog/model_spec_catalog.h"
#include "modules/task/application/annotation/classification_annotation_state.h"
#include "modules/task/application/task_dataset_binding.h"
#include "modules/task/application/task_sample_policy.h"
#include "modules/task/application/sample_mapping.h"

#include <segmentation/sg_preprocessor.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <stdexcept>

namespace studio {
namespace {

jocelin::meta::SampleSet prepare_training_samples(
    const TaskNodeConfig& config, const TaskDatasetBinding& binding, const DatasetConfig& dataset,
    bool patch_mode, const std::optional<std::vector<int>>& resume_labels) {
    const auto& task = config.task;
    const auto tool_type = jocelin::config::tool_type_from_string(task);
    const bool detection = tool_type == jocelin::config::ToolType::Od;
    jocelin::meta::SampleSet samples;
    samples.dataset_root = dataset.directory;
    samples.dataset_name =
        QFileInfo(QString::fromStdString(dataset.directory)).fileName().toStdString();
    if (samples.dataset_name.empty()) { samples.dataset_name = "qt-project-dataset"; }
    const TaskSamplePolicy sample_policy(task);
    bool has_train = false;
    std::vector<std::string> malformed;
    for (const auto& sample_binding : binding.samples) {
        if (!sample_binding.selected) { continue; }
        auto verified = sample_binding;
        if (tool_type == jocelin::config::ToolType::Cls) {
            refresh_classification_annotation(binding.classes, verified);
        }
        if (tool_type == jocelin::config::ToolType::Cls &&
            verified.annotation_state != "annotated") {
            continue;
        }
        const std::string split = normalized_split(sample_binding.split);
        if (split != "train" && split != "validation") {
            continue;
        }
        if (tool_type == jocelin::config::ToolType::Ad && sample_binding.annotation_state != "annotated") {
            throw std::invalid_argument(QObject::tr("Sample %1 (%2) is not annotated. AD training and validation require confirmed OK samples.")
                .arg(QString::fromStdString(sample_binding.sample_id),
                     sample_binding.image_paths.empty() ? QString{} : QString::fromStdString(sample_binding.image_paths.front()))
                .toStdString());
        }
        sample_policy.split_eligibility(sample_binding).require(split);
        if (!sample_binding.quality_issues.empty()) {
            malformed.push_back(sample_binding.sample_id);
            continue;
        }
        jocelin::meta::AiMetaData sample;
        sample.dataset_id = samples.dataset_name;
        sample.sample_id = sample_binding.sample_id;
        if (split == "validation") {
            sample.split = jocelin::meta::AiMetaData::Split::Validation;
        } else {
            sample.split = jocelin::meta::AiMetaData::Split::Train;
        }
        sample.image_paths = sample_binding.image_paths;
        // Core uses the first input as the sample's spatial reference.
        const QRect roi = sample_binding.image_roi(0);
        if (roi.isValid()) {
            const QSize size = roi_image_size(sample.image_paths.front());
            if (!QRect(QPoint(), size).contains(roi) || size.isEmpty()) {
                throw std::runtime_error("Invalid ROI for " + sample.sample_id);
            }
            std::vector<jocelin::geo::Run> runs;
            for (int y = roi.y(); y < roi.y() + roi.height(); ++y) {
                runs.emplace_back(y, roi.x(), roi.x() + roi.width(), 1);
            }
            sample.roi.emplace_back(std::move(runs));
            const double x = roi.x(), y = roi.y();
            const double right = x + roi.width(), bottom = y + roi.height();
            sample.roi_points.push_back({x, y, right, y, right, bottom, x, bottom});
        }
        sample.annotation_state = jocelin::meta::AiMetaData::AnnotationState::Annotated;
        if (!detection && task != "ad") {
            auto exclusion = training_mask_region(sample_binding.training_mask_path);
            if (!exclusion.empty()) {
                sample.mask.push_back(std::move(exclusion));
            }
        }
        has_train = has_train || split == "train";
        if (tool_type == jocelin::config::ToolType::Sg) {
            sample.regions = sample_binding.regions;
        } else if (tool_type == jocelin::config::ToolType::Cls ||
                   tool_type == jocelin::config::ToolType::Ad) {
            sample.class_label = sample_binding.class_label;
        } else if (detection) {
            sample.bbox_comps = sample_binding.bbox_comps;
        }
        if (resume_labels) {
            remap_labels(sample.class_label, sample.regions, sample.bbox_comps, *resume_labels);
        }
        samples.samples.push_back(std::move(sample));
    }
    if (!malformed.empty()) {
        throw std::runtime_error(
            "selected split contains a malformed sample; first: " +
            malformed.front());
    }
    if (samples.empty()) { throw std::runtime_error("selected Task data produced no trainable samples"); }
    if (!patch_mode && !has_train) { throw std::runtime_error("assign at least one selected sample to the train split"); }

    const bool has_explicit_validation = std::any_of(
        samples.samples.begin(), samples.samples.end(),
        [](const jocelin::meta::AiMetaData& sample) {
            return sample.split == jocelin::meta::AiMetaData::Split::Validation;
        });
    // Core splits the patch windows itself, so no sample is copied into validation.
    if (!patch_mode && !has_explicit_validation) {
        std::map<std::string, std::vector<size_t>> validation_strata;
        for (size_t index = 0; index < samples.samples.size(); ++index) {
            if (samples.samples[index].split != jocelin::meta::AiMetaData::Split::Train) { continue; }
            const auto found = std::find_if(
                binding.samples.begin(), binding.samples.end(),
                [&](const TaskSampleBinding& candidate) {
                    return candidate.sample_id ==
                        samples.samples[index].sample_id;
                });
            const std::string stratum = found == binding.samples.end()
                ? "unknown"
                : sample_policy.split_stratum(*found);
            validation_strata[stratum].push_back(index);
        }
        for (auto& [name, indices] : validation_strata) {
            std::seed_seq stratum_seed{
                binding.split_settings.seed,
                static_cast<std::uint32_t>(
                    std::hash<std::string>{}(name)),
                static_cast<std::uint32_t>(indices.size())};
            std::mt19937 generator(stratum_seed);
            std::shuffle(indices.begin(), indices.end(), generator);
        }
        std::vector<size_t> train_indices;
        for (size_t offset = 0;; ++offset) {
            bool appended = false;
            for (const auto& [name, indices] : validation_strata) {
                if (offset >= indices.size()) { continue; }
                train_indices.push_back(indices[offset]);
                appended = true;
            }
            if (!appended) { break; }
        }
        std::mt19937 validation_generator(
            binding.split_settings.seed);
        if (!train_indices.empty()) {
            std::rotate(
                train_indices.begin(),
                train_indices.begin() +
                    validation_generator() % train_indices.size(),
                train_indices.end());
        }
        const size_t derived_count = train_indices.size() == 1
            ? 1
            : std::max<size_t>(
                1, static_cast<size_t>(
                    std::lround(train_indices.size() * 0.20)));
        if (detection && !train_indices.empty()) {
            const auto has_boxes = [&samples](size_t index) { return !samples.samples[index].bbox_comps.empty(); };
            const auto validation_end = train_indices.begin() + std::min(derived_count, train_indices.size());
            if (std::none_of(train_indices.begin(), validation_end, has_boxes)) {
                const auto positive = std::find_if(validation_end, train_indices.end(), has_boxes);
                if (positive != train_indices.end()) {
                    std::iter_swap(train_indices.begin(), positive);
                }
            }
        }
        for (size_t offset = 0;
             offset < std::min(derived_count, train_indices.size());
             ++offset) {
            if (task == "ad") {
                if (train_indices.size() < 2) { throw std::runtime_error("AD requires separate OK training and validation images"); }
                samples.samples[train_indices[offset]].split = jocelin::meta::AiMetaData::Split::Validation;
                continue;
            }
            auto validation =
                samples.samples[train_indices[offset]];
            validation.split = jocelin::meta::AiMetaData::Split::Validation;
            validation.extra.emplace_back(
                "split_origin", "derived-validation");
            samples.samples.push_back(std::move(validation));
        }
    }
    if (detection && std::none_of(samples.begin(), samples.end(), [](const auto& sample) {
            return sample.split == jocelin::meta::AiMetaData::Split::Validation && !sample.bbox_comps.empty();
        })) {
        throw std::runtime_error("assign at least one sample with detection boxes to validation");
    }

    return samples;
}

} // namespace

jocelin::training::TrainingRequest TaskWorkspaceService::build_training_request(
    const jocelin::config::Device& device,
    jocelin::config::WeightSource weight_source,
    const jocelin::model::ModelEntry* resume_model,
    const std::vector<jocelin::model::ModelClass>* current_classes, const TaskNodeConfig* settings) const
{
    const auto& config = settings ? *settings : task();
    const auto tool_type = jocelin::config::tool_type_from_string(config.task);
    const bool detection = tool_type == jocelin::config::ToolType::Od;
    const auto model_scale = jocelin::config::model_scale_from_string(config.model_scale);
    if (!supports_model_spec(config.task, config.model_scale, config.model_index)) {
        throw std::runtime_error("model spec is not registered for the selected task");
    }
    if (config.training.output_directory.empty()) {
        throw std::runtime_error("configure a training output directory");
    }

    const auto local_classes = current_classes ? std::vector<jocelin::model::ModelClass>{} : training_classes();
    const auto& classes = current_classes ? *current_classes : local_classes;
    if (classes.size() <= (tool_type == jocelin::config::ToolType::Sg ? 1u : 0u)) {
        throw std::runtime_error("add at least one annotation class before training");
    }
    if (detection && source_dataset().bucket_capacity != 1) {
        throw std::runtime_error("OD training requires one image per sample");
    }
    const auto resume_labels = resume_model ? class_permutation(classes, resume_model->classes, true) : std::nullopt;
    if (resume_model && !resume_labels) {
        throw std::runtime_error("resume model class space does not match the current Task");
    }

    // A resumed run keeps the patch settings its weights were trained with;
    // a new run uses the current Task settings.
    ModelPatchSettings patch;
    if (resume_model) {
        patch = model_patch_settings(*resume_model);
    } else {
        patch.by_patch = config.training.by_patch;
        patch.patch_size = config.training.patch_size;
        patch.step_size = config.training.step_size;
    }
    using F = TrainingField;
    const auto& fields = training_fields(config);
    const bool patch_mode = fields.count(F::PatchSize) && fields.count(F::StepSize) && patch.by_patch;
    int patch_percent_total = 0;
    if (patch_mode) {
        for (int index = 0; index < 2; ++index) {
            if (!resume_model) {
                patch.patch_size[index] =
                    jocelin::seg_net::SgPreprocessor::canonicalize_dimension(patch.patch_size[index]);
            }
            if (patch.step_size[index] <= 0 || patch.step_size[index] > patch.patch_size[index]) {
                throw std::runtime_error(
                    "SG patch stride requires 0 < stride <= patch size in each dimension");
            }
        }
        patch_percent_total =
            binding().split_settings.train_percent + binding().split_settings.validation_percent;
        if (patch_percent_total <= 0) {
            throw std::runtime_error(
                "SG patch training requires a positive train or validation split percentage");
        }
    }

    jocelin::meta::SampleSet samples = prepare_training_samples(
        config, binding(), source_dataset(), patch_mode, resume_labels);

    jocelin::config::AiConfig backend;
    backend.tool_type = tool_type;
    backend.model_index = config.model_index;
    backend.model_scale = model_scale;
    backend.batch_size = config.training.batch_size;
    backend.bucket_capacity = std::max(1, source_dataset().bucket_capacity);
    backend.num_classes = static_cast<int>(classes.size());
    backend.num_epochs = training_epochs(config);
    if (config.task == "ad") {
        backend.ad_score = config.inference_config.ad_score;
    }
    if (fields.count(F::LearningRate)) {
        backend.learning_rate = config.training.learning_rate;
    }
    if (fields.count(F::WeightDecay)) {
        backend.weight_decay = config.training.weight_decay;
    }
    if (fields.count(F::ImageSize) || fields.count(F::SquareSize)) {
        backend.image_width = config.training.image_width;
        backend.image_height = config.training.image_height;
    }
    if (fields.count(F::Workers)) {
        backend.num_workers = config.training.workers;
    }
    backend.val_batch_size = 0;
    backend.val_num_workers = -1;
    backend.train_drop_last = false;
    if (fields.count(F::Optimizer)) {
        backend.optimizer_type = config.training.optimizer;
        backend.momentum = 0.9f;
        backend.adam_beta1 = 0.9f;
        backend.adam_beta2 = 0.999f;
    }
    if (fields.count(F::Scheduler)) {
        backend.scheduler_type = config.training.scheduler;
        backend.scheduler_step_size = 30;
        backend.scheduler_gamma = 0.1f;
        backend.scheduler_t_max = config.training.epochs;
    }
    backend.save_interval = config.training.save_interval;
    backend.model_save_dir = config.training.output_directory;
    backend.weight_type = jocelin::config::WeightType::LibTorch;
    backend.device = device;
    if (fields.count(F::Augment)) {
        backend.augment = config.training.augment;
    }
    backend.normalize = !detection && binding().preprocessing.normalize;
    backend.bgr_to_rgb = true;
    if (patch_mode) {
        backend.by_patch = true;
        backend.patch_size = patch.patch_size;
        backend.step_size = patch.step_size;
        backend.patch_train_ratio =
            static_cast<double>(binding().split_settings.train_percent) / patch_percent_total;
    }

    jocelin::training::TrainingRequest request;
    request.config = backend;
    request.samples = std::move(samples);
    if (weight_source.mode == jocelin::config::WeightMode::DefaultPretrained && weight_source.path.empty()) {
        const QString task_name = config.task == "cls" ? QStringLiteral("cl") : QString::fromStdString(config.task);
        QString capacity;
        switch (backend.model_scale) {
        case jocelin::config::ModelScale::N: capacity = "nano"; break;
        case jocelin::config::ModelScale::S: capacity = "small"; break;
        case jocelin::config::ModelScale::M: capacity = "medium"; break;
        case jocelin::config::ModelScale::L: capacity = "large"; break;
        case jocelin::config::ModelScale::X: capacity = "xlarge"; break;
        }
        const QString relative = QStringLiteral("pretrained_model/%1/%1_%2_%3_net.pt")
            .arg(task_name, capacity).arg(backend.model_index, 2, 10, QChar('0'));
        const QFileInfo file(QDir(QCoreApplication::applicationDirPath()), relative);
        if (file.isFile()) {
            weight_source.path = file.absoluteFilePath().toStdString();
        }
    }
    request.weight_source = std::move(weight_source);
    return request;
}

} // namespace studio
