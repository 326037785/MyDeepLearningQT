#pragma once

#include <QImage>
#include <map>
#include <utility>
#include <opencv2/core/mat.hpp>

namespace studio {

struct TemplateMatch {
    QRect rect;
    double normalized_error = 1.0;
};

class TemplateMatcher {
public:
    explicit TemplateMatcher(const QImage& pattern);
    TemplateMatch match(const QImage& target);

private:
    QImage pattern_;
    std::map<std::pair<int, int>, cv::Mat> templates_;
};

} // namespace studio
