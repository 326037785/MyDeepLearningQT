#pragma once

#include <QSet>
#include <QString>
#include <array>
#include <string>
#include <vector>

namespace studio {
struct TaskSampleBinding;
struct TaskDatasetBinding;

struct TaskSplitStats {
    int train = 0;
    int validation = 0;
    int derived_validation = 0;
    int shared_validation = 0;
    int test = 0;
    int unassigned = 0;
};

struct SplitEligibility {
    // Train, validation, test, in the same order as the allocation algorithm.
    std::array<bool, 3> allowed;
    QString reason;
    bool allows(const std::string& split) const;
    void require(const std::string& split) const;
};

class TaskSamplePolicy final {
public:
    explicit TaskSamplePolicy(const std::string& task);
    TaskSplitStats split_stats(const TaskDatasetBinding& binding) const;
    void refresh_target(const TaskDatasetBinding& binding, TaskSampleBinding& sample) const;
    std::vector<int> filterable_classes(std::size_t class_count) const;
    bool matches_class(const TaskSampleBinding& sample, const QSet<int>& labels) const;
    std::vector<int> sample_classes(const TaskSampleBinding& sample, std::size_t class_count) const;
    std::string split_stratum(const TaskSampleBinding& sample) const;
    SplitEligibility split_eligibility(const TaskSampleBinding& sample) const;

private:
    enum class Target { Image, Regions, Boxes, Unsupported };
    Target target_ = Target::Unsupported;
    bool anomaly_ = false;
    int image_label(const TaskSampleBinding& sample) const;

    template<class Visitor>
    bool visit_labels(const TaskSampleBinding& sample, Visitor visit) const;
};
} // namespace studio
