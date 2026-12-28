#include "nfsu/race_contacts.h"
#include "vehicle_length.h"
#include "race_hull_trial.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace nfsu {
namespace {
using V=VehicleVec3;
V sub(V a,V b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
V mul(V a,double s){return {a.x*s,a.y*s,a.z*s};}
struct Shape {
    const RaceContactBox* hull;
    const ContactVector* polygon;
    unsigned count;
    V origin;
    ContactVector com;
    PlayerRigidMatrix axes;
    Shape(const VehicleState& s,const VehicleSpec& spec,const RaceContactBox& h):
        hull(&h),polygon(nullptr),count(h.points.empty()?8:unsigned(h.points.size())),
        origin(s.position),com(spec.handling.centre_of_mass),axes(race_contact_axes(s)) {}
    Shape(const contact_detail::TrialPose& pose,const VehicleSpec& spec,const RaceContactBox& h):
        hull(&h),polygon(nullptr),count(h.points.empty()?8:unsigned(h.points.size())),
        origin(pose.position),com(spec.handling.centre_of_mass),axes(pose.axes) {}
    Shape(const ContactVector* points,unsigned n):
        hull(nullptr),polygon(points),count(n),origin{},com{},axes{} {}
    ContactVector point(unsigned index)const {
        if(polygon)return polygon[index];
        ContactVector p;
        // 472E40 shifts selected shape vertices by the COM in binary32.
        if(hull->points.empty()) {
            p={float((index&1?hull->high.x:hull->low.x)-com[0]),
               float((index&2?hull->high.y:hull->low.y)-com[1]),
               float((index&4?hull->high.z:hull->low.z)-com[2])};
        } else {
            const auto& v=hull->points[index];
            p={v[0]-com[0],v[1]-com[1],v[2]-com[2]};
        }
        // 5ABDAF dispatches to 5EBCE3 on the reference PC. It adds the
        // translation to the Z term before combining it with X and Y.
        const auto component=[&](unsigned i,double translation) {
            const float xy=p[0]*axes[0][i]+p[1]*axes[1][i];
            const float zt=p[2]*axes[2][i]+float(translation);
            return xy+zt;
        };
        return {component(0,origin.x),component(1,origin.y),component(2,origin.z)};
    }
    unsigned support(V direction,unsigned start)const {
        if(polygon) {
            //473A90 scans in storage order, retaining the first strict maximum.
            //The unrolled first lane and scalar tail use X/Z/Y; other lanes
            //use Y/Z/X. These orders matter for nearly coplanar witnesses.
            const auto d=ContactVector{float(direction.x),float(direction.y),float(direction.z)};
            const unsigned grouped=count&~3U;
            unsigned best=0;float maximum=-9.160000137128778e36F;
            for(unsigned i=0;i<count;++i) {
                const auto& p=polygon[i];
                const float value=(i>=grouped||i%4==0)?
                    (p[0]*d[0]+p[2]*d[2])+p[1]*d[1]:
                    (p[1]*d[1]+p[2]*d[2])+p[0]*d[0];
                if(value>maximum||maximum==-9.160000137128778e36F){maximum=value;best=i;}
            }
            return best;
        }
        const auto product=[&](const ContactVector& axis) {
            // 472FA9 uses the same packed transform with zero translation.
            return (float(direction.x)*axis[0]+float(direction.y)*axis[1])
                +float(direction.z)*axis[2];
        };
        const ContactVector local{product(axes[0]),product(axes[1]),product(axes[2])};
        if(hull->points.empty()) return (local[0]>=0?1:0)|(local[1]>=0?2:0)|(local[2]>=0?4:0);
        const auto value=[&](unsigned i) {
            const auto& p=hull->points[i];
            //472E40 moves points before472F30 evaluates the support direction.
            const float x=p[0]-com[0],y=p[1]-com[1],z=p[2]-com[2];
            return (local[2]*z+local[1]*y)+local[0]*x;
        };
        if(!hull->neighbors.empty()) {
            //472F30 uses a FIFO list of better adjacent vertices and returns
            //the first local maximum. Equal support does not enqueue a vertex.
            // Only the first vertex can enqueue neighbors. Small hulls
            // never enqueue any. Avoid clearing a 256-entry queue per call.
            const auto local_maximum=[&](unsigned current) {
                const auto& edges=hull->neighbors[current];
                if(edges.empty())return false;
                const float v=value(current);
                for(unsigned adjacent:edges)if(value(adjacent)>v)return false;
                return true;
            };
            if(local_maximum(start))return start;
            if(count>16) {
                const float v=value(start);
                for(unsigned adjacent:hull->neighbors[start])
                    if(value(adjacent)>v&&local_maximum(adjacent))return adjacent;
            }
        }
        unsigned best=0;float maximum=value(0);
        for(unsigned i=1;i<hull->points.size();++i) {
            const float v=value(i);
            if(v>maximum){maximum=v;best=i;}
        }
        return best;
    }
};
struct Vertex {ContactVector point;unsigned id;};
struct Feature {std::array<Vertex,4> vertices{};unsigned count=0;};
bool append(Feature& f,const Shape& shape,V direction,unsigned& support) {
    const unsigned id=shape.support(direction,support);support=id;
    for(unsigned i=0;i<f.count;++i)if(f.vertices[i].id==id)return false;
    if(f.count==4)return false;
    f.vertices[f.count++]={shape.point(id),id};return true;
}
#include "race_hull_features.inc"

}
bool race_hull_support(const VehicleState& s,const VehicleSpec& spec,const RaceContactBox& h,
    const ContactVector& direction,unsigned start,unsigned& index,ContactVector& point) {
    const unsigned count=h.points.empty()?8:unsigned(h.points.size());
    if(count>256||start>=count)return false;
    if(!h.neighbors.empty()) {
        if(h.neighbors.size()!=count)return false;
        for(const auto& edges:h.neighbors)for(unsigned id:edges)if(id>=count)return false;
    }
    for(float x:direction)if(!std::isfinite(x))return false;
    const Shape shape(s,spec,h);
    index=shape.support({direction[0],direction[1],direction[2]},start);
    point=shape.point(index);
    return true;
}
static bool valid_hull(const RaceContactBox& h) {
    if(h.points.size()>256)return false;
    if(!h.neighbors.empty()) {
        if(h.neighbors.size()!=h.points.size())return false;
        for(const auto& edges:h.neighbors)for(unsigned id:edges)
            if(id>=h.points.size())return false;
    }
    return true;
}
static bool query_hulls(const Shape& a,const Shape& b,RaceHullQuery& result,RaceHullCache* cache) {
    unsigned support_a=0,support_b=0;
    RaceHullCache state=cache?*cache:RaceHullCache{};
    const ContactVector origin_a{{float(a.origin.x),float(a.origin.y),float(a.origin.z)}};
    const ContactVector origin_b{{float(b.origin.x),float(b.origin.y),float(b.origin.z)}};
    const auto unchanged=[](const ContactVector& a,const ContactVector& b) {
        for(unsigned k=0;k<3;++k)if(!(std::abs(a[k]-b[k])<=.001F))return false;
        return true;
    };
    if(state.cached&&unchanged(origin_a,state.origin_a)&&unchanged(origin_b,state.origin_b)) {
        result=state.query;return true;
    }
    Feature fa,fb;
    if(state.initialized) {
        if(state.count_a>4||state.count_b>4||!state.count_a||!state.count_b)return false;
        fa.count=state.count_a;fb.count=state.count_b;
        for(unsigned i=0;i<fa.count;++i){
            if(state.a[i]>=a.count)return false;
            fa.vertices[i]={a.point(state.a[i]),state.a[i]};
        }
        for(unsigned i=0;i<fb.count;++i){
            if(state.b[i]>=b.count)return false;
            fb.vertices[i]={b.point(state.b[i]),state.b[i]};
        }
        //472042 refreshes retained vertices through the same temporary passed
        //to the next support call.472FBC starts at its last vertex ID, not0.
        support_a=fa.vertices[fa.count-1].id;
        support_b=fb.vertices[fb.count-1].id;
    } else {
        const auto direction=sub(dv(b.point(0)),dv(a.point(0)));
        append(fa,a,direction,support_a);append(fb,b,mul(direction,-1),support_b);
    }
    V wa=dv(state.query.witness_a),wb=dv(state.query.witness_b),direction{};double squared=0;
    if(!closest(fa,fb,wa,wb,direction,squared))return false;
    // 472026 and472164 use squared distance, before the support loop.
    // This is the original query's contact tolerance, not a new hull inflation.
    const bool near=squared<=double(.001F);
    if(!near)state.initialized=true;
    for(;;) {
        if(near||squared==0)break;
        const auto old_fa=fa,old_fb=fb;const auto old_a=wa,old_b=wb;
        const double old_distance=squared;
        const bool added_a=append(fa,a,direction,support_a);
        const bool added_b=append(fb,b,mul(direction,-1),support_b);
        if(!added_a&&!added_b)break;
        if(!closest(fa,fb,wa,wb,direction,squared))return false;
        // 472321 restores the previous feature on non-improvement.
        if(!(squared<old_distance)){fa=old_fa;fb=old_fb;wa=old_a;wb=old_b;squared=old_distance;break;}
    }
    RaceHullQuery out;
    out.witness_a={float(wa.x),float(wa.y),float(wa.z)};
    out.witness_b={float(wb.x),float(wb.y),float(wb.z)};
    out.distance=near?0:vehicle_sqrt_f32(float(squared));
    state.count_a=fa.count;state.count_b=fb.count;
    for(unsigned i=0;i<fa.count;++i)state.a[i]=fa.vertices[i].id;
    for(unsigned i=0;i<fb.count;++i)state.b[i]=fb.vertices[i].id;
    if(!std::isfinite(out.distance))return false;
    state.cached=true;state.origin_a=origin_a;state.origin_b=origin_b;state.query=out;
    result=out;if(cache)*cache=state;return true;
}
bool query_race_hulls(const VehicleState& sa,const VehicleSpec& as,const RaceContactBox& ah,
    const VehicleState& sb,const VehicleSpec& bs,const RaceContactBox& bh,RaceHullQuery& result,RaceHullCache* cache) {
    if(!valid_hull(ah)||!valid_hull(bh))return false;
    return query_hulls(Shape(sa,as,ah),Shape(sb,bs,bh),result,cache);
}
bool contact_detail::trial_hulls(const TrialPose& a,const VehicleSpec& as,const RaceContactBox& ah,
    const TrialPose& b,const VehicleSpec& bs,const RaceContactBox& bh,RaceHullQuery& result,RaceHullCache& cache) {
    return query_hulls(Shape(a,as,ah),Shape(b,bs,bh),result,&cache);
}

template<bool trial,class Pose>
static bool query_polygon(const Pose& s,const VehicleSpec& spec,const RaceContactBox& h,
    const std::array<ContactVector,4>& corners,const ContactVector& normal,bool expanded,
    RaceHullQuery& result,RaceHullCache* cache) {
    if constexpr(!trial) {
        for(const auto& p:corners)for(float x:p)if(!std::isfinite(x))return false;
        for(float x:normal)if(!std::isfinite(x))return false;
    }
    bool triangle=true;
    for(unsigned k=0;k<3;++k)if(std::abs(corners[2][k]-corners[3][k])>.001F)triangle=false;
    const unsigned count=triangle?3:4;
    std::array<ContactVector,8> polygon;
    if(expanded)for(unsigned i=0;i<count;++i) {
        polygon[i]=corners[i];
        for(unsigned k=0;k<3;++k)polygon[count+i][k]=corners[i][k]-normal[k];
    }
    //4729AC invalidates the retained feature when the polygon's expansion
    //flag changes; a newly available back face cannot reuse an old simplex.
    if(cache&&cache->polygon_expanded!=expanded) {
        cache->initialized=false;cache->cached=false;cache->polygon_expanded=expanded;
    }
    if constexpr(!trial)if(!valid_hull(h))return false;
    const Shape face(expanded?polygon.data():corners.data(),expanded?count*2:count);
    return query_hulls(Shape(s,spec,h),face,result,cache);
}
bool query_race_track_polygon(const VehicleState& s,const VehicleSpec& spec,const RaceContactBox& h,
    const std::array<ContactVector,4>& corners,const ContactVector& normal,bool expanded,
    RaceHullQuery& result,RaceHullCache* cache) {
    return query_polygon<false>(s,spec,h,corners,normal,expanded,result,cache);
}
bool contact_detail::trial_polygon(const TrialPose& s,const VehicleSpec& spec,const RaceContactBox& h,
    const std::array<ContactVector,4>& corners,const ContactVector& normal,bool expanded,
    RaceHullQuery& result,RaceHullCache& cache) {
    return query_polygon<true>(s,spec,h,corners,normal,expanded,result,&cache);
}
}
