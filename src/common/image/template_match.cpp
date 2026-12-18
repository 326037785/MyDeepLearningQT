#include "template_match.h"

#include <opencv2/imgproc.hpp>
#include <algorithm>

namespace studio {

TemplateMatcher::TemplateMatcher(const QImage& pattern)
    : pattern_(pattern.convertToFormat(QImage::Format_Grayscale8)) {}

TemplateMatch TemplateMatcher::match(const QImage& target) {
    if (target.isNull() || pattern_.isNull()) { return {}; }

    // Bound the batch cache when target resolutions vary widely.
    if (templates_.size() > 128) { templates_.clear(); }

    // Limit the reference ROI to 96 pixels and the search image to 640.
    const double ratio = std::min({1.0, 96.0 / std::max(pattern_.width(), pattern_.height()),
                                  640.0 / std::max(target.width(), target.height())});
    const QSize search_size = (target.size() * ratio).expandedTo(QSize(1, 1));
    QImage gray = target.convertToFormat(QImage::Format_Grayscale8);
    cv::Mat image(gray.height(), gray.width(), CV_8UC1, gray.bits(), gray.bytesPerLine());
    if (search_size != target.size()) {
        cv::resize(image, image, cv::Size(search_size.width(), search_size.height()), 0, 0, cv::INTER_AREA);
    }
    cv::Mat source(pattern_.height(), pattern_.width(), CV_8UC1, pattern_.bits(), pattern_.bytesPerLine());
    cv::Mat scores;
    QRect best;
    double best_error = 2.0;
    double best_x = 1.0;
    double best_y = 1.0;
    const auto evaluate = [&](double sx, double sy) {
        const QSize size(qRound(pattern_.width() * sx), qRound(pattern_.height() * sy));
        if (size.width() > target.width() || size.height() > target.height()) { return; }
        const QSize small = (size * ratio).expandedTo(QSize(1, 1));
        cv::Mat& resized = templates_[{small.width(), small.height()}];
        if (resized.empty()) {
            cv::resize(source, resized, cv::Size(small.width(), small.height()), 0, 0, cv::INTER_AREA);
        }
        cv::matchTemplate(image, resized, scores, cv::TM_SQDIFF_NORMED);
        double error;
        cv::Point pos;
        cv::minMaxLoc(scores, &error, nullptr, &pos);
        if (error < best_error) {
            best_error = error;
            best_x = sx;
            best_y = sy;
            best = QRect(QPoint(std::min(qRound(pos.x / ratio), target.width() - size.width()),
                                std::min(qRound(pos.y / ratio), target.height() - size.height())), size);
        }
    };

    // Search translation at native scale first, then refine around the best scale pair.
    constexpr double coarse[] = {1.0, 0.75, 1.25, 0.5, 1.5, 2.0};
    for (double sx : coarse) {
        for (double sy : coarse) {
            evaluate(sx, sy);
            if (best_error == 0.0) { return {best, best_error}; }
        }
    }
    if (best.isEmpty()) { return {}; }
    const double center_x = best_x;
    const double center_y = best_y;
    for (double dx : {0.0, -0.1, 0.1}) {
        for (double dy : {0.0, -0.1, 0.1}) {
            const double sx = center_x + (center_x == 0.75 || center_x == 1.25 ? dx / 2 : dx);
            const double sy = center_y + (center_y == 0.75 || center_y == 1.25 ? dy / 2 : dy);
            if ((dx != 0 || dy != 0) && sx >= 0.5 && sx <= 2.0 && sy >= 0.5 && sy <= 2.0) {
                evaluate(sx, sy);
            }
        }
    }
    return {best, best_error};
}
} // namespace studio
