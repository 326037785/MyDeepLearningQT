#include "modules/label_analysis/application/sg_analysis_statistics.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace studio {
namespace {
using GroupKey = std::pair<SgAnalysisGroup, int>;
using Records = std::vector<size_t>;
using Groups = std::map<GroupKey, Records>;
Groups index_regions(const SgAnalysisOutcome& result) {
    Groups grouped;
    for (size_t i=0; i<result.regions.size(); ++i) {
        const SgAnalysisRegionRecord& record=result.regions[i];
        grouped[{record.group,record.features.class_id}].push_back(i);
    }
    return grouped;
}
std::vector<double> values_for(const SgAnalysisOutcome& result,const Records& indices,
                                SgScalarFeature feature) {
    std::vector<double> values;
    values.reserve(indices.size());
    for (size_t index:indices) {
        const std::optional<double> value=sg_feature_value(result.regions[index].features,feature);
        if (value.has_value()) { values.push_back(*value); }
    }
    return values;
}
std::vector<double> selected_values(const SgAnalysisOutcome& result,const Groups& grouped,
                                    SgAnalysisGroup group,int class_id,SgScalarFeature feature) {
    const Groups::const_iterator it=grouped.find({group,class_id});
    if (it==grouped.end()) { return {}; }
    return values_for(result,it->second,feature);
}
}
const std::vector<SgFeatureChoice>& sg_feature_choices() {
    static const std::vector<SgFeatureChoice> choices = {
        {SgScalarFeature::Area,"Area (px)"},
        {SgScalarFeature::Perimeter,"Perimeter (px)"},
        {SgScalarFeature::Elongation,"Elongation"},
        {SgScalarFeature::Circularity,"Circularity (pixel edges)"},
        {SgScalarFeature::Solidity,"Solidity"},
        {SgScalarFeature::GrayMean,"Gray mean"},
        {SgScalarFeature::GrayStd,"Gray std"},
        {SgScalarFeature::GrayEntropy,"Gray entropy"},
        {SgScalarFeature::BMean,"B mean"},
        {SgScalarFeature::GMean,"G mean"},
        {SgScalarFeature::RMean,"R mean"},
        {SgScalarFeature::LabL,"Lab L mean"},
        {SgScalarFeature::LabA,"Lab a mean"},
        {SgScalarFeature::LabB,"Lab b mean"},
        {SgScalarFeature::GlcmContrast0,"GLCM contrast 0 deg"},
        {SgScalarFeature::GlcmHomogeneity0,"GLCM homogeneity 0 deg"},
        {SgScalarFeature::GlcmEnergy0,"GLCM energy 0 deg"},
        {SgScalarFeature::GlcmCorrelation0,"GLCM correlation 0 deg"}
    };
    return choices;
}
std::optional<double> sg_feature_value(const jocelin::analysis::sg::RegionFeatures& r,
                                       SgScalarFeature feature) {
    double value=0.0;
    switch(feature) {
    case SgScalarFeature::Area: value=r.area; break;
    case SgScalarFeature::Perimeter: value=r.perimeter; break;
    case SgScalarFeature::Elongation: value=r.elongation; break;
    case SgScalarFeature::Circularity: value=r.circularity; break;
    case SgScalarFeature::Solidity: value=r.solidity; break;
    case SgScalarFeature::GrayMean: value=r.gray_mean; break;
    case SgScalarFeature::GrayStd: value=std::sqrt(r.gray_variance); break;
    case SgScalarFeature::GrayEntropy: value=r.gray_entropy; break;
    case SgScalarFeature::BMean: value=r.bgr_mean[0]; break;
    case SgScalarFeature::GMean: value=r.bgr_mean[1]; break;
    case SgScalarFeature::RMean: value=r.bgr_mean[2]; break;
    case SgScalarFeature::LabL: value=r.lab_mean[0]; break;
    case SgScalarFeature::LabA: value=r.lab_mean[1]; break;
    case SgScalarFeature::LabB: value=r.lab_mean[2]; break;
    case SgScalarFeature::GlcmContrast0:
        if (r.glcm[0].pairs==0) { return std::nullopt; }
        value=r.glcm[0].contrast; break;
    case SgScalarFeature::GlcmHomogeneity0:
        if (r.glcm[0].pairs==0) { return std::nullopt; }
        value=r.glcm[0].homogeneity; break;
    case SgScalarFeature::GlcmEnergy0:
        if (r.glcm[0].pairs==0) { return std::nullopt; }
        value=r.glcm[0].energy; break;
    case SgScalarFeature::GlcmCorrelation0:
        if (!r.glcm[0].correlation_valid) { return std::nullopt; }
        value=r.glcm[0].correlation; break;
    }
    if (!std::isfinite(value)) { return std::nullopt; }
    return value;
}
std::vector<SgAnalysisGroup> sg_scope_groups(SgAnalysisScope scope) {
    switch(scope) {
    case SgAnalysisScope::TrainVal: return {SgAnalysisGroup::TrainVal};
    case SgAnalysisScope::Train: return {SgAnalysisGroup::Train};
    case SgAnalysisScope::Val: return {SgAnalysisGroup::Val};
    case SgAnalysisScope::Test: return {SgAnalysisGroup::Test};
    case SgAnalysisScope::TrainVsVal: return {SgAnalysisGroup::Train,SgAnalysisGroup::Val};
    case SgAnalysisScope::TrainValVsTest: return {SgAnalysisGroup::TrainVal,SgAnalysisGroup::Test};
    }
    return {};
}
std::vector<SgClassStatistics> sg_class_statistics(
    const SgAnalysisOutcome& result,const std::vector<SgAnalysisGroup>& groups,
    const std::set<int>& classes,SgScalarFeature feature) {
    const Groups grouped=index_regions(result);
    std::vector<SgClassStatistics> out;
    for (SgAnalysisGroup group:groups) {
        for (int class_id:classes) {
            SgClassStatistics row;
            row.group=group; row.class_id=class_id;
            const Groups::const_iterator it=grouped.find({group,class_id});
            if (it!=grouped.end()) {
                std::set<size_t> sample_indices;
                std::vector<double> values;
                for (size_t index:it->second) {
                    const SgAnalysisRegionRecord& record=result.regions[index];
                    sample_indices.insert(record.sample_index);
                    ++row.regions;
                    row.total_area+=record.features.area;
                    if (record.features.orientation_valid) { ++row.orientation_valid; }
                    if (record.features.lbp_centers>0) { ++row.lbp_valid; }
                    for (const jocelin::processor::GLCMDirection& direction:record.features.glcm) {
                        if (direction.pairs>0) { ++row.glcm_valid; break; }
                    }
                    const std::optional<double> v=sg_feature_value(record.features,feature);
                    if (v.has_value()) { values.push_back(*v); }
                }
                row.samples=sample_indices.size();
                row.valid=values.size();
                if (!values.empty()) { row.summary=jocelin::statistics::describe(values); }
            }
            out.push_back(std::move(row));
        }
    }
    return out;
}
std::vector<SgClassSeparation> sg_class_separations(
    const SgAnalysisOutcome& result,const std::vector<SgAnalysisGroup>& groups,
    const std::set<int>& classes,SgScalarFeature feature) {
    const Groups grouped=index_regions(result);
    std::vector<SgClassSeparation> out;
    for (SgAnalysisGroup group:groups) {
        for (std::set<int>::const_iterator a=classes.begin();a!=classes.end();++a) {
            std::set<int>::const_iterator b=a;
            ++b;
            for (;b!=classes.end();++b) {
                SgClassSeparation row;
                row.group=group;row.class_a=*a;row.class_b=*b;
                const std::vector<double> x=selected_values(result,grouped,group,*a,feature);
                const std::vector<double> y=selected_values(result,grouped,group,*b,feature);
                row.count_a=x.size();row.count_b=y.size();
                if(!x.empty() && !y.empty()) {
                    row.mean_distance=std::abs(jocelin::statistics::describe(x).mean-
                                               jocelin::statistics::describe(y).mean);
                    row.fisher=jocelin::statistics::fisher_ratio(x,y);
                }
                out.push_back(row);
            }
        }
    }
    return out;
}
SgDistribution sg_feature_distribution(
    const SgAnalysisOutcome& result,const std::vector<SgAnalysisGroup>& groups,
    int class_id,SgScalarFeature feature,size_t bins) {
    if(bins==0) { throw std::invalid_argument("At least one histogram bin is required"); }
    const Groups grouped=index_regions(result);
    SgDistribution out;
    std::vector<std::vector<double>> values;
    double low=0,high=0;
    bool have_bounds=false;
    for(SgAnalysisGroup group:groups) {
        std::vector<double> group_values=selected_values(result,grouped,group,class_id,feature);
        SgDistributionRow row;
        row.group=group;row.count=group_values.size();
        if(!group_values.empty()) {
            row.summary=jocelin::statistics::describe(group_values);
            const double group_min=row.summary->minimum, group_max=row.summary->maximum;
            if(!have_bounds) { low=group_min;high=group_max;have_bounds=true; }
            else { low=std::min(low,group_min);high=std::max(high,group_max); }
        }
        values.push_back(std::move(group_values));
        out.groups.push_back(std::move(row));
    }
    if(have_bounds) {
        if(low==high) { low-=0.5; high+=0.5; }
        for(size_t i=0;i<values.size();++i) {
            if(!values[i].empty()) {
                out.groups[i].histogram=jocelin::statistics::histogram(values[i],bins,low,high);
            }
        }
    }
    if(values.size()==2 && !values[0].empty() && !values[1].empty()) {
        out.wasserstein=jocelin::statistics::wasserstein1(values[0],values[1]);
        out.js_divergence=jocelin::statistics::jensen_shannon(
            out.groups[0].histogram->frequencies,out.groups[1].histogram->frequencies);
    }
    return out;
}
std::vector<SgOutlierRecord> sg_rank_outliers(
    const SgAnalysisOutcome& result,const std::vector<SgAnalysisGroup>& groups,
    int class_id,SgScalarFeature feature,SgOutlierMethod method) {
    const Groups grouped=index_regions(result);
    std::vector<SgOutlierRecord> output;
    for(SgAnalysisGroup group:groups) {
        const Groups::const_iterator it=grouped.find({group,class_id});
        if(it==grouped.end()) { continue; }
        std::vector<SgOutlierRecord> valid;
        std::vector<double> values;
        for(size_t index:it->second) {
            const std::optional<double> v=sg_feature_value(result.regions[index].features,feature);
            if(v.has_value()) {
                valid.push_back({index,*v,0.0});
                values.push_back(*v);
            }
        }
        if(values.size()<2) { continue; }
        if(method==SgOutlierMethod::Iqr) {
            const jocelin::statistics::IqrFence bounds=jocelin::statistics::iqr_fence(values);
            const double scale=jocelin::statistics::describe(values).iqr;
            for(SgOutlierRecord& row:valid) {
                const double excess=std::max({0.0,bounds.lower-row.value,row.value-bounds.upper});
                row.score=scale>0?excess/scale:excess;
            }
        } else if(method==SgOutlierMethod::Mad) {
            const std::optional<std::vector<double>> scores=jocelin::statistics::mad_scores(values);
            if(!scores.has_value()) { continue; }
            for(size_t i=0;i<valid.size();++i) { valid[i].score=(*scores)[i]; }
        } else {
            jocelin::statistics::Observations rows;
            rows.reserve(values.size());
            for(double value:values) { rows.push_back({value}); }
            const std::vector<double> scores=jocelin::statistics::knn_mean_distance(
                rows,std::min<size_t>(5,rows.size()-1));
            for(size_t i=0;i<valid.size();++i) { valid[i].score=scores[i]; }
        }
        output.insert(output.end(),valid.begin(),valid.end());
    }
    std::sort(output.begin(),output.end(),[](const SgOutlierRecord& a,const SgOutlierRecord& b) {
        if(a.score!=b.score) { return a.score>b.score; }
        return a.region_index<b.region_index;
    });
    return output;
}
}
