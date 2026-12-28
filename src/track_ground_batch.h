#pragma once
#include "nfsu/track_ground.h"

namespace nfsu {
// Stack-local to one immutable set of strut or shadow taps. Cache only
// polygon geometry, never the height, winning surface or visit order.
struct TrackGroundBatch {
    const TrackContactWorld& world;
    TrackGroundCache& cache;
    bool query(const VehicleVec3&, TrackContact&);
    const std::array<float,4>& plane(std::size_t polygon);

    struct Slot { std::size_t index=std::size_t(-1); std::array<float,4> value; };
    std::array<Slot,4> slots{};
};
} // namespace nfsu
