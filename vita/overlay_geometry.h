#pragma once
#include "nfsu/track.h"
#include <cstring>
#include <stdexcept>

namespace drive {
inline bool overlay_gradient(const nfsu::TrackVertex* v){
    return std::memcmp(v[0].color,v[1].color,4)||
           std::memcmp(v[0].color,v[2].color,4)||
           std::memcmp(v[0].color,v[3].color,4);
}

// The scene's textured vertex program reads normalized RGBA at offset 20.
// Preserve the independent repeating route and its projective UVs. Other
// quads have W=1, hence screen-linear interpolation across each triangle.
template<class Vertex>
void overlay_quad(Vertex (&out)[4],const nfsu::TrackVertex* src,unsigned width,unsigned height,
                  bool route,unsigned atlas_width,unsigned atlas_height){
    for(unsigned i=0;i<4;++i){
        const auto& p=src[i];
        if(route&&!(p.pz>0))throw std::runtime_error("invalid map projection");
        const float w=route?1.f/p.pz:1.f;
        out[i]={(2*p.px/width-1)*w,(1-2*p.py/height)*w,w,
                route?(p.u*atlas_width-513)/256:p.u,route?(p.v*atlas_height-1)/256:p.v,{}};
        std::memcpy(out[i].color,p.color,4);
    }
}
} // namespace drive
