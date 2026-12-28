#pragma once
#include "nfsu/vehicle.h"
#include <cmath>
#include <limits>

namespace nfsu {
// Use VSQRT.F32 only when both sides of the original computation
// are binary32. A power of four rescales the Newton iterations exactly,
// so both exponent parities and all 23 mantissa bits suffice to check
// every positive normal input. Keep exceptional values on the old path.
inline float vehicle_sqrt_f32(float squared) noexcept {
#ifdef __vita__
    if (squared >= std::numeric_limits<float>::min() && std::isfinite(squared))
        return __builtin_sqrtf(squared);
#endif
    return static_cast<float>(vehicle_sqrt(squared));
}
} // namespace nfsu
