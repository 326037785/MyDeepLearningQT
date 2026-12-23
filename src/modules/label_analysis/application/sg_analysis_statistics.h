#pragma once
#include "modules/label_analysis/application/sg_analysis_execution.h"
#include <common/statistics/statistics.h>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace studio {
// A scalar is defined only when its underlying RegionFeatures measurement is valid.
// Histograms and axial orientation are intentionally not flattened into scalars.
enum class SgScalarFeature {
    Area, Perimeter, Elongation, Circularity, Solidity, GrayMean, GrayStd,
    GrayEntropy, BMean, GMean, RMean, LabL, LabA, LabB,
    GlcmContrast0, GlcmHomogeneity0, GlcmEnergy0, GlcmCorrelation0
};
struct SgFeatureChoice {
    SgScalarFeature id;
    const char* name;
};
const std::vector<SgFeatureChoice>& sg_feature_choices();
std::optional<double> sg_feature_value(const jocelin::analysis::sg::RegionFeatures& region,
                                       SgScalarFeature id);
std::vector<SgAnalysisGroup> sg_scope_groups(SgAnalysisScope scope);

struct SgClassStatistics {
    SgAnalysisGroup group;
    int class_id = 0;
    size_t samples = 0;
    size_t regions = 0;
    size_t valid = 0;
    double total_area = 0.0;
    size_t orientation_valid = 0, lbp_valid = 0, glcm_valid = 0;
    std::optional<jocelin::statistics::Summary> summary;
};
std::vector<SgClassStatistics> sg_class_statistics(
    const SgAnalysisOutcome& result, const std::vector<SgAnalysisGroup>& groups,
    const std::set<int>& classes, SgScalarFeature feature);

struct SgClassSeparation {
    SgAnalysisGroup group;
    int class_a = 0, class_b = 0;
    size_t count_a = 0, count_b = 0;
    std::optional<double> fisher;
    std::optional<double> mean_distance;
};
std::vector<SgClassSeparation> sg_class_separations(
    const SgAnalysisOutcome& result, const std::vector<SgAnalysisGroup>& groups,
    const std::set<int>& classes, SgScalarFeature feature);

struct SgDistributionRow {
    SgAnalysisGroup group;
    size_t count = 0;
    std::optional<jocelin::statistics::Summary> summary;
    std::optional<jocelin::statistics::Histogram> histogram;
};
struct SgDistribution {
    std::vector<SgDistributionRow> groups;
    std::optional<double> wasserstein;
    std::optional<double> js_divergence;
};
SgDistribution sg_feature_distribution(
    const SgAnalysisOutcome& result, const std::vector<SgAnalysisGroup>& groups,
    int class_id, SgScalarFeature feature, size_t bins);

enum class SgOutlierMethod { Iqr, Mad, Knn };
struct SgOutlierRecord {
    size_t region_index = 0; // index into SgAnalysisOutcome::regions
    double value = 0.0;
    double score = 0.0;
};
std::vector<SgOutlierRecord> sg_rank_outliers(
    const SgAnalysisOutcome& result, const std::vector<SgAnalysisGroup>& groups,
    int class_id, SgScalarFeature feature, SgOutlierMethod method);
}
