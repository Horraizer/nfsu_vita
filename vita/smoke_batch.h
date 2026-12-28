#pragma once
#include "nfsu/mesh.h"
#include <algorithm>
#include <cstdint>

namespace nfsu {
// A per-view, bounded search in an already allocated quad stream.
// Only dense tire smoke and surface dust are approximated. Particle
// lifetimes, random draws and the input pools are never modified.
class VitaSmokeBatch {
    struct Puff {
        float x,y,z,diameter;
        MeshVertex* quad=nullptr;
        std::uint8_t count=1,layer=0;
    };
    Puff recent_[4][8]{};
    unsigned cursor_=0;
public:
    bool merge(unsigned actor,float x,float y,float z,float size,
               std::uint8_t alpha,MeshVertex* out,std::uint8_t layer=0) noexcept {
        if(actor>=4||!alpha||!(size>0))return false;
        auto& slots=recent_[actor];
        auto* next=&slots[++cursor_&7u];
        for(auto& puff:slots){
            if(!puff.quad){next=&puff;continue;}
            if(puff.layer!=layer)continue;
            if(puff.diameter<size*.78f||puff.diameter>size*1.28f)continue;
            const float dx=x-puff.x,dy=y-puff.y,dz=z-puff.z;
            if(dx*dx+dy*dy+dz*dz>.36f*size*puff.diameter)continue;
            // Approximate two overlapping alpha layers at half texture
            // coverage. All vertices of each quad have the same tint.
            const unsigned a=puff.quad->color[3],b=alpha;
            const auto value=std::uint8_t(std::min(255u,a+b-(a*b+255u)/510u));
            for(unsigned k=0;k<4;++k)puff.quad[k].color[3]=value;
            if(++puff.count==6)puff.quad=nullptr;
            return true;
        }
        *next={x,y,z,size,out,1,layer};
        return false;
    }
};
}
