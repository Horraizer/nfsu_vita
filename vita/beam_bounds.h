#pragma once
#include <algorithm>
#include <cmath>
#include <limits>

namespace drive {
// Local-space extent of every vertex in a track buffer, including all
// base-vertex ranges. The depth coordinate is affine over each triangle.
struct BeamBounds {
    float low[3]{},high[3]{};
    bool valid=false;
    void add(float x,float y,float z,bool first) {
        const float v[]={x,y,z};
        if(first)valid=true;
        for(int i=0;i<3;++i) {
            if(!std::isfinite(v[i]))valid=false;
            low[i]=first?v[i]:std::min(low[i],v[i]);
            high[i]=first?v[i]:std::max(high[i],v[i]);
        }
    }
    bool outside(const float* beam) const {
        if(!valid)return false;
        float lo=beam[15],hi=lo,scale=std::fabs(lo);
        for(int i=0;i<3;++i){
            const float a=beam[4*i+3]*low[i],b=beam[4*i+3]*high[i];
            lo+=std::min(a,b);hi+=std::max(a,b);
            scale+=std::max(std::fabs(a),std::fabs(b));
        }
        // roadv.cg exports beam.w as head.z. roadf.cg has a zero mask at
        // 31.5 + .32*z <= 32 or >= 63. Allow extra range on both sides
        // for GPU interpolation and canceling large world coordinates.
        const float pad=scale*(32*std::numeric_limits<float>::epsilon());
        return std::isfinite(scale)&&(hi+pad<0.f||lo-pad>102.f);
    }
};
}
