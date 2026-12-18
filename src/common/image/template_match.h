#pragma once

#include <QImage>

namespace studio {
QRect match_template(const QImage& target, const QImage& pattern);
}
