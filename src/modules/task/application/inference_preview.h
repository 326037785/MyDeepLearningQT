#pragma once

#include <common/meta/bbox_comp.h>
#include <QString>
#include <QSize>
#include <vector>

namespace studio {

// Created only after the sample writer has closed its files. No owned image buffers.
struct InferencePreview {
    QString image_path;
    QString mask_path;
    QString heatmap_path;
    int predicted_class = -1;
    QSize detection_size;
    std::vector<jocelin::meta::BboxComp> detections;
};

} // namespace studio
