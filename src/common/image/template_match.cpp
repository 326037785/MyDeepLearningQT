#include "template_match.h"

#include <opencv2/imgproc.hpp>
#include <algorithm>

namespace studio {

QRect match_template(const QImage& target, const QImage& pattern) {
    if (target.isNull() || pattern.isNull()) { return {}; }
    // Keep both images on the same pixel scale during the search.
    const double ratio = std::min(1.0, 640.0 / std::max(target.width(), target.height()));
    QImage gray = target.scaled((target.size() * ratio).expandedTo(QSize(1, 1)),
        Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
    QImage patch = pattern.convertToFormat(QImage::Format_Grayscale8);
    cv::Mat image(gray.height(), gray.width(), CV_8UC1, gray.bits(), gray.bytesPerLine());
    cv::Mat source(patch.height(), patch.width(), CV_8UC1, patch.bits(), patch.bytesPerLine());
    cv::Mat resized, scores;
    QRect best;
    double best_error = 2.0;
    constexpr double scales[] = {1.0, 0.9, 1.1, 0.8, 1.2, 0.75, 1.25, 0.5, 1.5, 2.0};
    for (double sx : scales) {
        for (double sy : scales) {
            const QSize size(qRound(pattern.width() * sx), qRound(pattern.height() * sy));
            if (size.width() > target.width() || size.height() > target.height()) { continue; }
            const QSize small = (size * ratio).expandedTo(QSize(1, 1));
            cv::resize(source, resized, cv::Size(small.width(), small.height()), 0, 0, cv::INTER_AREA);
            cv::matchTemplate(image, resized, scores, cv::TM_SQDIFF_NORMED);
            double error;
            cv::Point pos;
            cv::minMaxLoc(scores, &error, nullptr, &pos);
            if (error < best_error) {
                best_error = error;
                best = QRect(QPoint(std::min(qRound(pos.x / ratio), target.width() - size.width()),
                                    std::min(qRound(pos.y / ratio), target.height() - size.height())), size);
            }
        }
    }
    return best;
}
} // namespace studio
