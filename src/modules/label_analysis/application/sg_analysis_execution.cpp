#include "modules/label_analysis/application/sg_analysis_execution.h"
#include <common/processor/mat_processing.h>
#include <opencv2/imgcodecs.hpp>
#include <exception>
#include <stdexcept>
#include <utility>

namespace studio {
SgAnalysisOutcome execute_sg_analysis(
    const std::vector<SgAnalysisTask>& tasks,
    const std::function<void(size_t, size_t)>& on_progress) {
    SgAnalysisOutcome outcome;
    for (const SgAnalysisTask& task : tasks) {
        try {
            if (!task.single_image) {
                throw std::invalid_argument("SG analysis requires exactly one source image per annotated sample");
            }
            if (task.image_path.empty()) {
                throw std::invalid_argument("Source image path is empty");
            }
            const cv::Mat image = jocelin::processor::read_image_file(
                task.image_path, cv::IMREAD_COLOR);
            if (image.empty()) {
                throw std::runtime_error("Cannot read source image: " + task.image_path);
            }
            std::vector<jocelin::geo::Run> selected_runs;
            for (const jocelin::geo::Region& region : task.annotations) {
                for (const jocelin::geo::Run& run : region.vRun) {
                    if (run.label > 0 && task.classes.count(run.label) != 0) {
                        selected_runs.push_back(run);
                    }
                }
            }
            const jocelin::geo::Region selected(std::move(selected_runs));
            std::vector<jocelin::analysis::sg::RegionFeatures> features =
                jocelin::analysis::sg::extract_region_features(image, selected, task.classes);
            for (jocelin::analysis::sg::RegionFeatures& feature : features) {
                SgAnalysisRegionRecord record;
                record.sample_index = task.sample_index;
                record.image_index = task.image_index;
                record.sample_id = task.sample_id;
                record.group = task.group;
                record.features = std::move(feature);
                outcome.regions.push_back(std::move(record));
            }
            ++outcome.successful_samples;
        } catch (const std::exception& error) {
            outcome.errors.push_back(task.sample_id + ": " + error.what());
        }
        ++outcome.completed_samples;
        if (on_progress) {
            on_progress(outcome.completed_samples, tasks.size());
        }
    }
    return outcome;
}
}
