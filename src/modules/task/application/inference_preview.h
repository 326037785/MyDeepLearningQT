#pragma once

#include <common/meta/bbox_comp.h>
#include <QString>
#include <QSize>
#include <variant>
#include <vector>

namespace jocelin::result {
namespace cls { struct ClsResult; }
namespace sg { struct SgResult; }
namespace od { struct OdResult; }
namespace ad { struct AdResult; }
}

namespace studio {

struct ClsPreview {
    int predicted_class;
    QString heatmap_path;
};

struct SgPreview {
    QString mask_path;
};

struct OdPreview {
    QSize source_size;
    std::vector<jocelin::meta::BboxComp> detections;
};

struct AdPreview {
    bool ng;
    double score;
    QString mask_path;
    QString heatmap_path;
};

// Queued after the writer closes the files. Never borrow from the growing report.
struct InferencePreview {
    QString image_path;
    std::variant<ClsPreview, SgPreview, OdPreview, AdPreview> payload;
};

InferencePreview make_preview(const jocelin::result::cls::ClsResult& record);
InferencePreview make_preview(const jocelin::result::sg::SgResult& record);
InferencePreview make_preview(const jocelin::result::od::OdResult& record);
InferencePreview make_preview(const jocelin::result::ad::AdResult& record);

} // namespace studio
