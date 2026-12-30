#pragma once

#include "modules/workflow/model/workflow.h"

#include <Result/sg/sg_result.h>
#include <QColor>
#include <QHash>
#include <QImage>

#include <algorithm>

namespace studio {

inline void hatch_prediction(QImage& overlay) {
    // Presentation-only hatching; preserve the foreground alpha and class hue.
    constexpr int hatch_spacing = 12;
    constexpr int hatch_width = 3;
    for (int y = 0; y < overlay.height(); ++y) {
        QRgb* pixels = reinterpret_cast<QRgb*>(overlay.scanLine(y));
        for (int x = (hatch_spacing - y % hatch_spacing) % hatch_spacing;
             x < overlay.width(); x += hatch_spacing) {
            for (int offset = 0; offset < hatch_width && x + offset < overlay.width(); ++offset) {
                const int column = x + offset;
                const QRgb pixel = pixels[column];
                if (qAlpha(pixel) == 0) {
                    continue;
                }
                pixels[column] = qRgba(qRed(pixel) + (255 - qRed(pixel)) / 2,
                                       qGreen(pixel) + (255 - qGreen(pixel)) / 2,
                                       qBlue(pixel) + (255 - qBlue(pixel)) / 2,
                                       qAlpha(pixel));
            }
        }
    }
}

inline QHash<int, QRgb> prediction_colors(
    const std::vector<jocelin::model::ModelClass>& model_classes,
    const std::vector<AnnotationClass>& task_classes) {
    QHash<int, QRgb> colors;
    for (int label = 0; label < static_cast<int>(model_classes.size()); ++label) {
        const auto& model_class = model_classes[label];
        const auto found = std::find_if(task_classes.begin(), task_classes.end(),
            [&model_class](const AnnotationClass& task_class) { return task_class.name == model_class.name; });
        if (found == task_classes.end()) {
            continue;
        }
        const QColor selected(QString::fromStdString(found->color));
        if (selected.isValid()) {
            colors.insert(label, selected.rgba());
        }
    }
    return colors;
}

inline QImage prediction_overlay_from_result(
    const jocelin::result::sg::SgResult& result,
    const std::vector<jocelin::model::ModelClass>& model_classes = {},
    const std::vector<AnnotationClass>& task_classes = {}, QRgb fallback_color = 0) {
    const cv::Mat color = result.render_interest_mask();
    QImage overlay(color.cols, color.rows, QImage::Format_ARGB32);
    for (int y = 0; y < color.rows; ++y) {
        const auto* input = color.ptr<cv::Vec3b>(y);
        auto* output = reinterpret_cast<QRgb*>(overlay.scanLine(y));
        for (int x = 0; x < color.cols; ++x) {
            const auto pixel = input[x];
            output[x] = pixel == cv::Vec3b(0, 0, 0) ? 0 : qRgb(pixel[2], pixel[1], pixel[0]);
        }
    }
    const auto colors = prediction_colors(model_classes, task_classes);
    for (const jocelin::result::sg::SgResult::Component& component : result.components) {
        if (!component.interest || (!fallback_color && !colors.contains(component.label))) {
            continue;
        }
        for (const jocelin::geo::Run& run : component.region.vRun) {
            if (run.row < 0 || run.row >= overlay.height()) {
                continue;
            }
            QRgb* pixels = reinterpret_cast<QRgb*>(overlay.scanLine(run.row));
            const int start = std::clamp(run.start, 0, overlay.width());
            const int end = std::clamp(run.end, 0, overlay.width());
            if (start < end) {
                std::fill(pixels + start, pixels + end, colors.value(component.label, fallback_color));
            }
        }
    }
    hatch_prediction(overlay);
    return overlay;
}

} // namespace studio
