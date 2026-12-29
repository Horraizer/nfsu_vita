#pragma once
#include "nfsu/gpu_upload.h"
#include "upload_tiles.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace drive {
// All dimensions below are texels for RGBA and blocks for BC1/BC2.
// Keep the CPU chain intact. Only the prefix sampled by GXM is resident.
struct TexturePlan {
    unsigned width, height, unit, levels;
    bool linear;
    std::size_t bytes;
    const unsigned char* indexed=nullptr;

    std::size_t span() const noexcept { return (bytes+63u)&~std::size_t(63); }
    void copy(unsigned char* dst,const unsigned char* src) const {
        if(indexed){
            // RenderTexture stores a single BGRA palette before the index chain.
            unsigned char rgba[256*4];
            for(unsigned i=0;i<sizeof rgba;i+=4){
                rgba[i]=indexed[i+2];rgba[i+1]=indexed[i+1];
                rgba[i+2]=indexed[i];rgba[i+3]=indexed[i+3];
            }
            const auto* indices=indexed+sizeof rgba;
            if(linear){
                for(std::size_t i=0;i<bytes/4;++i)
                    std::memcpy(dst+4*i,rgba+4*indices[i],4);
                return;
            }
            unsigned w=width,h=height;
            for(unsigned i=0;i<levels;++i){
                tiles::upload<4,true>(dst,indices,w,h,rgba);
                const auto pixels=std::size_t(w)*h;
                indices+=pixels;dst+=4*pixels;
                w/=2;h/=2;
            }
            return;
        }
        if(linear){std::memcpy(dst,src,bytes);return;}
        unsigned w=width,h=height;
        for(unsigned i=0;i<levels;++i){
            if(unit==4)tiles::upload<4>(dst,src,w,h);
            else if(unit==8)tiles::upload<8>(dst,src,w,h);
            else tiles::upload<16>(dst,src,w,h);
            const auto n=std::size_t(w)*h*unit;
            dst+=n;src+=n;
            w/=2;h/=2;
        }
    }
};
// The original Vita runtime predates compact track textures. With the
// shared indexed upload API, use its full-chain validation before planning
// the shorter resident prefix. A compact source never aliases r.data.
template<class Resource>
inline auto indexed_pixels(const Resource& r,int) -> decltype(r.indexed_source->blocks.data()){
    if(!r.indexed_source)return nullptr;
    if(!has_upload_source(r))throw std::runtime_error("indexed texture layout "+r.name);
    return r.indexed_source->blocks.data();
}
inline const unsigned char* indexed_pixels(const nfsu::UploadResource&,long){return nullptr;}

template<class Resource>
inline TexturePlan plan_texture(const Resource& r,bool road){
    using Format=nfsu::TextureUploadFormat;
    const auto& s=r.texture;
    const bool rgba=s.format==Format::rgba8,bc1=s.format==Format::dxt1;
    const auto* indexed=indexed_pixels(r,0);
    const auto invalid=[&]{return std::runtime_error("texture layout "+r.name);};
    if((!rgba&&!bc1&&s.format!=Format::dxt3)||!s.width||!s.height||!s.mip_count||
       (!r.data&&!indexed)||r.bytes<s.bytes)throw invalid();
    const unsigned unit=rgba?4u:bc1?8u:16u;
    unsigned w=rgba?s.width:1u+(s.width-1)/4,h=rgba?s.height:1u+(s.height-1)/4;
    const bool linear=(w&(w-1))||(h&(h-1));
    // The 512x576 particle sheet is linear, aligned and clamped.
    if(linear&&(!rgba||w%8))throw invalid();
    TexturePlan plan{w,h,unit,0,linear,0,indexed};
    const unsigned min_side=rgba?8u:2u;
    const auto limit=std::min<std::uint64_t>(s.bytes,std::numeric_limits<std::size_t>::max()-63);
    do {
        if(std::uint64_t(w)*h>(limit-plan.bytes)/unit)throw invalid();
        plan.bytes+=std::size_t(w)*h*unit;
        ++plan.levels;
        w/=2;h/=2;
    } while(road&&!linear&&plan.levels<s.mip_count&&plan.levels<5&&w>=min_side&&h>=min_side);
    return plan;
}
} // namespace drive
