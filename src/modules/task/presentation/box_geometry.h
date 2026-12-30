#pragma once

#include <common/meta/bbox_comp.h>
#include <QRectF>

namespace studio {

inline QRectF detection_box_rect(const jocelin::meta::BboxComp& detection) {
    const auto& box = detection.box;
    return {box.cx() - box.w() / 2, box.cy() - box.h() / 2, box.w(), box.h()};
}

} // namespace studio
