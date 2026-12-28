#pragma once
#include <cstdint>

namespace drive {
// Callers expose a neutral sample when a device cannot be read. Only an
// actual sample can release its buttons for the next rising edge.
struct InputEdges {
    std::uint64_t held=0;
    std::uint64_t update(std::uint64_t buttons,std::uint64_t valid){
        buttons&=valid;
        const auto down=buttons&~held;
        held=(held&~valid)|buttons;
        return down;
    }
};
} // namespace drive
