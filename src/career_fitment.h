#pragma once
#include "nfsu/car_parts.h"
#include "nfsu/texture.h"
#include <string>

namespace nfsu {
// 4C7790/4C7A35 excludes CarTypeInfo 0, 1 and 5. Keep find_part()
// permissive for loading and transferring already equipped records.
inline bool garage_spoiler_fits(const std::string& car,const CarPartRecord& part) {
    return part.slot!=11||part.hash_0c!=bin_hash("NOHATCHBACK")||
           (car!="GOLF"&&car!="FOCUS"&&car!="PEUGOT");
}
}
