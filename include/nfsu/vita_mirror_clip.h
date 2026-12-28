#pragma once
#include "nfsu/track_reflections.h"
#include <cmath>
#include <cstdint>

namespace nfsu::vita_detail {
// A transformed mirror box has eight vertices c +/- a +/- b +/- d.
// Each register holds one coordinate of (c, a, b, d). A plane's
// maximum signed distance determines its bit in the original AND mask.
// Preserve the original double projection on ambiguous boundaries.
class MirrorClip {
    using Four = float __attribute__((vector_size(16)));
    struct Axis {
        Four x, y, z;
        Axis()=default;
        explicit Axis(const Vec3& v)
            :x{float(v.x),float(v.x),float(v.x),float(v.x)},
             y{float(v.y),float(v.y),float(v.y),float(v.y)},
             z{float(v.z),float(v.z),float(v.z),float(v.z)} {}
    };
    Four ex_,ey_,ez_;
    Axis right_,up_,forward_;
    float near_,far_,fx_,fy_;
    bool valid_;
    static bool bounded(const Vec3& p,double limit) {
        return std::abs(p.x)<=limit && std::abs(p.y)<=limit && std::abs(p.z)<=limit;
    }
    static float support(Four v) {
        return v[0]+std::abs(v[1])+std::abs(v[2])+std::abs(v[3]);
    }
public:
    struct Box {
        Four x{},y{},z{};
        bool valid=false;
        Box()=default;
        Box(const TrackReflectionCorners& c) {
            for(const auto& p:c)if(!bounded(p,8192))return;
            const auto row=[&](double Vec3::*member) {
                const double a=c[0].*member;
                return Four{float((a+c[7].*member)*.5),float((c[1].*member-a)*.5),
                            float((c[2].*member-a)*.5),float((c[4].*member-a)*.5)};
            };
            x=row(&Vec3::x);y=row(&Vec3::y);z=row(&Vec3::z);
            // Check the packed representation at upload and after a prop moves.
            // This also catches cancellation in badly conditioned transforms.
            for(unsigned i=0;i<8;++i) {
                const auto value=[&](Four r) {
                    return double(r[0])+(i&1?double(r[1]):-double(r[1]))+
                           (i&2?double(r[2]):-double(r[2]))+(i&4?double(r[3]):-double(r[3]));
                };
                if(!bounded({value(x)-c[i].x,value(y)-c[i].y,value(z)-c[i].z},.004))return;
            }
            valid=true;
        }
    };
    explicit MirrorClip(const CameraFrame& c) {
        valid_=bounded(c.eye,8192)&&bounded(c.right,1.01)&&bounded(c.up,1.01)&&
               bounded(c.forward,1.01)&&c.near_plane>=0&&c.near_plane<c.far_plane&&
               c.far_plane<=32768&&c.focal_x>0&&c.focal_x<=8&&c.focal_y>0&&c.focal_y<=8;
        if(!valid_)return;
        ex_=Four{float(c.eye.x),0,0,0};ey_=Four{float(c.eye.y),0,0,0};ez_=Four{float(c.eye.z),0,0,0};
        right_=Axis(c.right);up_=Axis(c.up);forward_=Axis(c.forward);
        near_=float(c.near_plane);far_=float(c.far_plane);fx_=float(c.focal_x);fy_=float(c.focal_y);
    }
    enum Result { outside,inside,uncertain };
    Result test(const Box& b) const {
        if(!valid_||!b.valid)return uncertain;
        const Four x=b.x-ex_,y=b.y-ey_,z=b.z-ez_;
        const auto dot=[&](const Axis& a) {return x*a.x+y*a.y+z*a.z;};
        const Four w=dot(forward_);
        // For any corner: sum of absolute coordinate terms (including eye)
        // < 3 * 16385 * 1.01 per axis. Even 24 float roundings at 2^-24
        // plus the packing residual stay below .1. Scale for x/y planes.
        constexpr float guard=.1f;
        const float front=support(w)-near_,back=support(-w)+far_;
        if(front<-guard||back<-guard)return outside;
        const Four h=dot(right_)*fx_;
        const float sx=guard*(1+fx_),left=support(w+h),right=support(w-h);
        if(left<-sx||right<-sx)return outside;
        const Four v=dot(up_)*fy_;
        const float sy=guard*(1+fy_),low=support(w+v),high=support(w-v);
        if(low<-sy||high<-sy)return outside;
        return front>guard&&back>guard&&left>sx&&right>sx&&low>sy&&high>sy ? inside : uncertain;
    }
};
} // namespace nfsu::vita_detail
