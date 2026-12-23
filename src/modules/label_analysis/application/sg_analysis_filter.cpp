#include "modules/label_analysis/application/sg_analysis_filter.h"
#include <algorithm>
#include <iterator>

namespace studio {
size_t SgAnalysisSelection::count(SgAnalysisGroup group) const {
    return static_cast<size_t>(std::count_if(samples.begin(), samples.end(),
        [group](const SgAnalysisCandidate& sample) { return sample.group == group; }));
}

SgAnalysisIndex::SgAnalysisIndex(const TaskDatasetBinding& binding) {
    for (size_t i = 0; i < binding.samples.size(); ++i) {
        const TaskSampleBinding& sample = binding.samples[i];
        if (sample.annotation_state != "annotated") { continue; }
        SgAnalysisCandidate candidate{i, sample.sample_id, SgAnalysisGroup::Test, {}};
        if (sample.split == "train") { candidate.group = SgAnalysisGroup::Train; }
        else if (sample.split == "validation") { candidate.group = SgAnalysisGroup::Val; }
        else if (sample.split != "test" && sample.split != "unassigned") { continue; }
        for (const auto& region : sample.regions) {
            for (const auto& run : region.vRun) {
                if (run.label > 0 && static_cast<size_t>(run.label) < binding.classes.size()) {
                    candidate.classes.insert(run.label);
                }
            }
        }
        annotated_.push_back(std::move(candidate));
    }
}

SgAnalysisSelection SgAnalysisIndex::select(const SgAnalysisFilter& filter) const {
    SgAnalysisSelection result{filter, {}};
    for (const SgAnalysisCandidate& source : annotated_) {
        SgAnalysisGroup group = source.group;
        switch (filter.scope) {
        case SgAnalysisScope::TrainVal:
            if (group == SgAnalysisGroup::Test) { continue; }
            group = SgAnalysisGroup::TrainVal;
            break;
        case SgAnalysisScope::Train:
            if (group != SgAnalysisGroup::Train) { continue; }
            break;
        case SgAnalysisScope::Val:
            if (group != SgAnalysisGroup::Val) { continue; }
            break;
        case SgAnalysisScope::Test:
            if (group != SgAnalysisGroup::Test) { continue; }
            break;
        case SgAnalysisScope::TrainVsVal:
            if (group == SgAnalysisGroup::Test) { continue; }
            break;
        case SgAnalysisScope::TrainValVsTest:
            if (group != SgAnalysisGroup::Test) { group = SgAnalysisGroup::TrainVal; }
            break;
        }
        SgAnalysisCandidate candidate{source.sample_index, source.sample_id, group, {}};
        std::set_intersection(source.classes.begin(), source.classes.end(),
            filter.classes.begin(), filter.classes.end(),
            std::inserter(candidate.classes, candidate.classes.end()));
        if (!candidate.classes.empty()) { result.samples.push_back(std::move(candidate)); }
    }
    return result;
}
}
