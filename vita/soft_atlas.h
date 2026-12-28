#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace drive {
// Pack consecutive soft billboards at half screen scale.
// A slice carries its original command and index interval. Main rendering
// consumes the slices in order and draws gaps with the original depth test.
struct SoftAtlas {
    static constexpr int width=480,height=272;
    static constexpr unsigned capacity=24;
    struct Slice {
        std::size_t draw;
        unsigned begin,end;
        int x,y,w,h,u,v;
        float z;
    };
    struct Box {
        float x0,y0,x1,y1,depth;
    };
    Slice items[capacity]{};
    unsigned count=0,quads=0;
    int left=0,top=0,row=0;
    void reset(){count=quads=0;left=top=row=0;}
    template<class V>
    static bool project(const float* mat,const V* q,Box& box){
        float xy[4],d=0;
        for(unsigned k=0;k<2;++k){
            const auto& p=q[k*2];
            const auto axis=[&](int j){
                return p.px*mat[j]+p.pz*mat[4+j]+p.py*mat[8+j]+mat[12+j];
            };
            const float w=axis(3);
            if(!(w>.01f)||!std::isfinite(w))return false;
            const float inv=1.f/w;
            xy[2*k]=240.f+240.f*axis(0)*inv;
            xy[2*k+1]=136.f-136.f*axis(1)*inv;
            d=std::max(d,w);
        }
        if(!(xy[0]>-width&&xy[1]>-height&&xy[2]<width*2&&xy[3]<height*2&&
             xy[0]<xy[2]&&xy[1]<xy[3]))return false;
        box={xy[0],xy[1],xy[2],xy[3],d};return true;
    }
    // A burnout can interleave clouds on opposite sides of the screen.
    // Keep the order within each side. Only commute pairs separated by
    // an empty strip wider than the reconstruction footprint. Use screen
    // coordinates in a fresh target so off-edge quads cannot bleed into
    // another element of a packed atlas. Repair depth as for packed runs.
    static constexpr unsigned split_limit=384;
    template<class V>
    bool split_smoke(std::size_t draw,const float* mat,const V* vertices,
                     unsigned end,float near_z,float far_z,unsigned short* order){
        if(count||end<32||end>split_limit||!(near_z>0&&far_z>near_z))return false;
        struct Cloud {
            Box box{};
            unsigned n=0;
            float coverage=0;
        } sides[2];
        unsigned short right[split_limit];
        for(unsigned i=0;i<end;++i){
            Box b;
            if(!project(mat,vertices+4*i,b)||!(b.depth>near_z&&b.depth<far_z))return false;
            const bool far_side=b.x0>width*.5f+4.f;
            if(!far_side&&!(b.x1<width*.5f-4.f))return false;
            auto& s=sides[far_side];
            (far_side?right:order)[s.n]=static_cast<unsigned short>(i);
            if(!s.n++)s.box=b;
            else s.box={std::min(s.box.x0,b.x0),std::min(s.box.y0,b.y0),
                        std::max(s.box.x1,b.x1),std::max(s.box.y1,b.y1),
                        std::max(s.box.depth,b.depth)};
            const float w=std::min(b.x1,float(width))-std::max(b.x0,0.f);
            const float h=std::min(b.y1,float(height))-std::max(b.y0,0.f);
            s.coverage+=std::max(0.f,w)*std::max(0.f,h);
        }
        if(sides[0].coverage+sides[1].coverage<2*width*height)return false;
        Slice pair[2];
        unsigned begin=0;
        for(unsigned j=0;j<2;++j){
            const auto& s=sides[j];
            const auto& b=s.box;
            const int x=std::max(0,int(std::floor(b.x0))-1);
            const int y=std::max(0,int(std::floor(b.y0))-1);
            const int w=std::min(width,int(std::ceil(b.x1))+1)-x;
            const int h=std::min(height,int(std::ceil(b.y1))+1)-y;
            if(s.n<4||w<=0||h<=0||s.coverage<3.f*w*h)return false;
            const float z=std::min(1.f,(1.f-near_z/(b.depth+.01f))*
                (far_z/(far_z-near_z))+.000002f);
            pair[j]={draw,begin,begin+s.n,x,y,w,h,x,y,z};
            begin+=s.n;
        }
        std::copy_n(right,sides[1].n,order+sides[0].n);
        items[0]=pair[0];items[1]=pair[1];
        count=2;quads=end;left=width;row=height;
        return true;
    }
    template<class V>
    void plan(std::size_t draw,const float* mat,const V* vertices,
              unsigned first,unsigned end,float near_z,float far_z){
        if(!(near_z>0&&far_z>near_z))return;
        const auto area=[](const Box& b){
            const float w=std::min(b.x1,float(width))-std::max(b.x0,0.f);
            const float h=std::min(b.y1,float(height))-std::max(b.y0,0.f);
            return std::max(0.f,w)*std::max(0.f,h);
        };
        while(first+2<=end&&count<capacity){
            Box b;
            if(!project(mat,vertices+first*4,b)){++first;continue;}
            unsigned last=first+1;
            float depth_min=b.depth,coverage=area(b);
            while(last<end){
                Box t;
                if(!project(mat,vertices+last*4,t))break;
                const float lo=std::min(depth_min,t.depth),hi=std::max(b.depth,t.depth);
                // Use the far edge at composite. A nearer car or wall must
                // still cover this batch. Split large changes in depth.
                if(hi-lo>std::max(3.f,lo))break;
                Box merged{std::min(b.x0,t.x0),std::min(b.y0,t.y0),
                           std::max(b.x1,t.x1),std::max(b.y1,t.y1),hi};
                if(merged.x1-merged.x0>width-6||merged.y1-merged.y0>height-6)break;
                b=merged;depth_min=lo;coverage+=area(t);++last;
            }
            const int x=int(std::floor(b.x0))-1,y=int(std::floor(b.y0))-1;
            const int w=int(std::ceil(b.x1))+1-x,h=int(std::ceil(b.y1))+1-y;
            if(last-first>=3&&depth_min>near_z&&b.depth<far_z&&
               coverage>=8192.f&&coverage>=w*h*1.25f&&w<=width&&h<=height){
                int u=left,v=top;
                if(u+w>width){u=0;v+=row;}
                if(v+h<=height){
                    // Round the far bound away from the camera. Samples closer
                    // than this bound use the original quads via stencil.
                    const float z=std::min(1.f,(1.f-near_z/(b.depth+.01f))*
                        (far_z/(far_z-near_z))+.000002f);
                    items[count++]={draw,first,last,x,y,w,h,u,v,z};
                    if(!u)row=0;
                    top=v;row=std::max(row,h);left=u+w;quads+=last-first;
                }
            }
            first=last;
        }
    }
};
}
