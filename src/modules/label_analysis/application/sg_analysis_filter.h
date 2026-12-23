#pragma once
#include "modules/workflow/model/workflow.h"
#include <set>
#include <vector>

namespace studio {
enum class SgAnalysisScope { TrainVal, Train, Val, Test, TrainVsVal, TrainValVsTest };
enum class SgAnalysisGroup { TrainVal, Train, Val, Test };

struct SgAnalysisFilter {
    SgAnalysisScope scope = SgAnalysisScope::TrainVal;
    std::set<int> classes;
};

struct SgAnalysisCandidate {
    size_t sample_index;
    std::string sample_id;
    SgAnalysisGroup group;
    std::set<int> classes;
};

struct SgAnalysisSelection {
    SgAnalysisFilter filter;
    std::vector<SgAnalysisCandidate> samples;
    size_t count(SgAnalysisGroup group) const;
};

class SgAnalysisIndex {
public:
    explicit SgAnalysisIndex(const TaskDatasetBinding& binding);
    SgAnalysisSelection select(const SgAnalysisFilter& filter) const;
private:
    std::vector<SgAnalysisCandidate> annotated_;
};
}
