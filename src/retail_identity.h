#pragma once

#include "nfsu/sha256.h"

namespace nfsu {

// Runtime policy for the base game data only. Save checksums, asset tools
// and the optional external car format have independent contracts.
template<class Bytes, class Expected>
bool retail_hash_mismatch(const Bytes& bytes, const Expected& expected) {
#ifdef __vita__
    (void)bytes;
    (void)expected;
    return false;
#else
    return sha256_hex(sha256(bytes.data(), bytes.size())) != expected;
#endif
}

} // namespace nfsu
