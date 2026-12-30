#pragma once

#include "modules/workflow/model/workflow.h"
#include <type_traits>

namespace studio {

// A live batch and a saved sample use the same Core record type.
template<class Record>
constexpr const char* result_task() {
    using namespace jocelin::result;
    if constexpr (std::is_same_v<Record, cls::ClsResult>) {
        return "cls";
    } else if constexpr (std::is_same_v<Record, sg::SgResult>) {
        return "sg";
    } else if constexpr (std::is_same_v<Record, ad::AdResult>) {
        return "ad";
    } else if constexpr (std::is_same_v<Record, od::OdResult>) {
        return "od";
    } else {
        static_assert(sizeof(Record) == 0, "Missing Task mapping for Core result");
    }
}

} // namespace studio
