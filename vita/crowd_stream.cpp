#include "nfsu/crowd_stream.h"
#include <arm_neon.h>

namespace nfsu {
void update_crowd_positions(const CrowdStreamVertex* vertices,std::size_t count,
                            const std::array<float,16>* bones,MeshVertex* output) noexcept {
    // The streamed crowd uses the unlit world program. UV and color
    // are constant, and GXM binds no normal stream for these draws.
    // Initial skin_mesh validated every nonzero bone and populated the
    // stable upload buffer. Only animate its positions on later frames.
    for(std::size_t i=0;i<count;++i) {
        const auto& v=vertices[i];
        float32x4_t pos=vdupq_n_f32(0.f);
        for(unsigned k=0;k<3;++k) {
            const float weight=v.weight[k];
            if(weight==0)continue;
            const float* b=bones[v.bone[k]].data();
            auto p=vmulq_n_f32(vld1q_f32(b),v.vertex.px);
            p=vmlaq_n_f32(p,vld1q_f32(b+4),v.vertex.pz);
            p=vmlaq_n_f32(p,vld1q_f32(b+8),v.vertex.py);
            pos=vmlaq_n_f32(pos,vaddq_f32(p,vld1q_f32(b+12)),weight);
        }
        auto& dst=output[i];
        dst.px=vgetq_lane_f32(pos,0);
        dst.pz=vgetq_lane_f32(pos,1);
        dst.py=vgetq_lane_f32(pos,2);
    }
}
}
