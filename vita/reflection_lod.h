#pragma once
#include "beam_bounds.h"
#include <array>
#include <algorithm>
#include <vector>
namespace drive {
// A separate index list for the 128x128 cube and 160x90 road target.
// Use a source vertex per cell, so each surviving vertex keeps its UV
// and color. Restrict the displacement on long pieces of road. One
// direct-mapped entry per bin: collisions can only reduce the savings.
struct MirrorMesh {
    unsigned first=0,count=0;
    template<class V> void build(const BeamBounds& b,const V* vertices,
            const unsigned short* ix,unsigned n,std::vector<unsigned short>& out){
        if(!b.valid||n<18||n%3||n>65535||out.size()+n>1024*1024)return;
        const float span=std::max({b.high[0]-b.low[0],b.high[1]-b.low[1],b.high[2]-b.low[2]});
        const float scale=1.f/std::min(2.f,std::max(.05f,span/10.f));
        if(!(span*scale<1023.f))return;
        struct Token {unsigned key,vertex;};
        std::array<Token,256> cells{};
        auto snap=[&](unsigned short i)->unsigned short {
            const auto& v=vertices[i];
            const unsigned x=unsigned((v.px-b.low[0])*scale);
            const unsigned y=unsigned((v.pz-b.low[1])*scale);
            const unsigned z=unsigned((v.py-b.low[2])*scale);
            const unsigned key=1+(x|(y<<10)|(z<<20));
            auto& t=cells[(key*2654435761u)>>24];
            // Never evict a representative. A colliding cell must
            // consistently keep the original indices of all its faces.
            if(!t.key)t={key,i};
            if(t.key!=key)return i;
            return static_cast<unsigned short>(t.vertex);
        };
        const unsigned start=out.size();
        for(unsigned j=0;j<n;j+=3){
            const auto a=snap(ix[j]),b1=snap(ix[j+1]),c=snap(ix[j+2]);
            if(a==b1||b1==c||c==a)continue;
            out.push_back(a);out.push_back(b1);out.push_back(c);
        }
        const unsigned used=out.size()-start;
        if(!used||used*5>n*4){out.resize(start);return;}
        first=start;count=used;
    }
};
}
