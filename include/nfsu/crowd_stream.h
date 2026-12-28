#pragma once
#include "nfsu/mesh.h"

namespace nfsu {
struct CrowdStreamVertex {
    MeshVertex vertex;
    std::array<float,3> weight;
    std::array<unsigned,3> bone;
#ifdef NFSU_CROWD_PALETTE
    unsigned char local[3]{};
#endif
};
#ifdef NFSU_CROWD_PALETTE
struct CrowdSkinStream {
    const CrowdStreamVertex* vertices;
    const std::array<float,16>* matrices;
    std::size_t bone_count;
    const MeshMaterial* materials;
    std::size_t material_count;
};
#endif

// Optional backend for unlit dynamic geometry. Inputs were validated by
// skin_mesh at load and cannot change size during playback.
void update_crowd_positions(const CrowdStreamVertex* vertices,std::size_t count,
                            const std::array<float,16>* bones,MeshVertex* output) noexcept;
}
