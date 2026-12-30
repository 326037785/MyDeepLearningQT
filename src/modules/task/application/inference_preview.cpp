#include "modules/task/application/inference_preview.h"

#include <Result/ad/ad_result.h>
#include <Result/cls/cls_result.h>
#include <Result/od/od_result.h>
#include <Result/sg/sg_result.h>

namespace studio {

InferencePreview make_preview(const jocelin::result::cls::ClsResult& record) {
    return {QString::fromStdString(record.image_path),
            ClsPreview{record.predicted_class, QString::fromStdString(record.heatmap_path)}};
}

InferencePreview make_preview(const jocelin::result::sg::SgResult& record) {
    return {QString::fromStdString(record.image_path), SgPreview{QString::fromStdString(record.mask_path)}};
}

InferencePreview make_preview(const jocelin::result::od::OdResult& record) {
    return {QString::fromStdString(record.image_path),
            OdPreview{QSize(record.source_size.width, record.source_size.height), record.detections}};
}

InferencePreview make_preview(const jocelin::result::ad::AdResult& record) {
    return {QString::fromStdString(record.image_path),
            AdPreview{record.ng, record.anomaly_score, QString::fromStdString(record.mask_path),
                      QString::fromStdString(record.heatmap_path)}};
}

} // namespace studio
