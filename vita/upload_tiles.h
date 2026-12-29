#pragma once
#include <cstddef>
#include <cstring>

namespace drive {
namespace tiles {
constexpr unsigned spread(unsigned x) {
    x=(x|(x<<8))&0x00ff00ff;
    x=(x|(x<<4))&0x0f0f0f0f;
    x=(x|(x<<2))&0x33333333;
    return (x|(x<<1))&0x55555555;
}

// An 8x8 group occupies one consecutive block in the swizzled image.
// Build it in L1, then issue one contiguous write to uncached CDRAM.
// Width and height are powers of two, in texels or compressed blocks.
// Indexed input is one byte per texel, but each GXM texel is still RGBA8.
// Expand at the existing tile gather so no full linear RGBA image is needed.
template<unsigned unit,bool indexed=false>
inline void upload(unsigned char* dst,const unsigned char* src,unsigned w,unsigned h,
                   const unsigned char* palette=nullptr){
    static_assert(unit==4||unit==8||unit==16);
    static_assert(!indexed||unit==4);
    constexpr unsigned step=indexed?1:unit;
    const auto pixel=[&](const unsigned char* p){
        if constexpr(indexed)return palette+unit*(*p);
        else return p;
    };
    const unsigned side=w<h?w:h;
    if(side<8){
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            const unsigned at=spread(y%side)+2*spread(x%side)+(x/side+y/side)*side*side;
            std::memcpy(dst+at*unit,pixel(src+(y*w+x)*step),unit);
        }
        return;
    }
    alignas(64) unsigned char block[64*unit];
    for(unsigned y=0;y<h;y+=8){
        const unsigned row=spread(y%side)+(y/side)*side*side;
        for(unsigned x=0;x<w;x+=8){
            const auto* from=src+(y*w+x)*step;
            for(unsigned j=0;j<8;++j){
                static constexpr unsigned offset[]={0,1,4,5,16,17,20,21};
                auto* b=block+offset[j]*unit;
                for(unsigned i=0;i<8;++i)
                    std::memcpy(b+2*offset[i]*unit,pixel(from+(j*w+i)*step),unit);
            }
            const unsigned at=row+2*spread(x%side)+(x/side)*side*side;
            std::memcpy(dst+at*unit,block,sizeof block);
        }
    }
}
} // namespace tiles
} // namespace drive
