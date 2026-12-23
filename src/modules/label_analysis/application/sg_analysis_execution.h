#pragma once

#include "modules/label_analysis/application/sg_analysis_filter.h"
#include <analysis/sg/region_features.h>
#include <common/geometry/run.h>
#include <cstddef>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace studio {
// One immutable SG input snapshot per selected sample. SG annotations belong
// to the source image (image_index 0), not to every image in a bucket.
struct SgAnalysisTask {
    size_t sample_index = 0;
    size_t image_index = 0;
    std::string sample_id;
    SgAnalysisGroup group = SgAnalysisGroup::Test;
    std::string image_path;
    std::vector<jocelin::geo::Region> annotations;
    std::set<int> classes;
    bool single_image = true;
};

struct SgAnalysisRegionRecord {
    size_t sample_index = 0;
    size_t image_index = 0;
    std::string sample_id;
    SgAnalysisGroup group = SgAnalysisGroup::Test;
    jocelin::analysis::sg::RegionFeatures features;
};

struct SgAnalysisOutcome {
    std::vector<SgAnalysisRegionRecord> regions;
    std::vector<std::string> errors;
    size_t completed_samples = 0;
    size_t successful_samples = 0;
};

SgAnalysisOutcome execute_sg_analysis(
    const std::vector<SgAnalysisTask>& tasks,
    const std::function<void(size_t, size_t)>& on_progress);
}
