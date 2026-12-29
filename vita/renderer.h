#pragma once
#include "texture_plan.h"
#include "upload_split.h"
#include "drawing_pass.h"
#include "overlay_geometry.h"
#include "nfsu/race_gpu_scene.h"
#include "nfsu/race_hud.h"
#include "nfsu/speed_blur.h"
#include "nfsu/frontend.h"
#include "nfsu/race_limits.h"
#include <psp2/kernel/sysmem.h>
#include <vita2d.h>
#include <algorithm>
#include <arm_neon.h>
#include <optional>
#include <memory>
#include <new>
#include <cstring>
#include <stdexcept>

#ifdef DRIVE_FENCES
#include <psp2/kernel/processmgr.h>
#include <cstdio>
#endif
#include "effects.h"
extern "C" SceGxmDepthStencilSurface* drive_display_depth(void);
#include "beam_bounds.h"
#ifdef DRIVE_WORLD_BATCHES
#include "reflection_lod.h"
#endif
#include "gxm_trace.h"
#ifdef DRIVE_PREP
#include "track_prep.h"
#endif
#include "soft_atlas.h"
#include "nfsu/crowd_stream.h"
#include "nfsu/race_particle_shader.h"
#include "nfsu/race_particles.h"
#include <cmath>
#include <type_traits>

namespace drive {
#ifdef DRIVE_PAIR
void capture_aux_work();
#endif
using namespace nfsu;
class Renderer {
    using MatrixSlot=unsigned char;
#ifdef DRIVE_PAIR
    bool full_shaders_=false,old_commands_=false;
    // The isolated benchmark has a single active submission worker.
    inline static bool baseline_=false;
#else
    static constexpr bool baseline_=false;
    static constexpr bool full_shaders_=false,old_commands_=false;
#endif
    struct Vertex {float x,y,z,u,v;unsigned char color[4];};
    static_assert(sizeof(Vertex)==24);
    struct Normal {float x,y,z;};
    struct BindVertex {float x,y,z,u,v,weight[3],joint[3];};
#ifdef NFSU_CROWD_PALETTE
    struct Influence {
        unsigned bone;
        float center[3],radius[3];
    };
    // All faces sharing a skinned buffer get one test per view.
    struct ActorBounds {
        std::vector<Influence> active;
        void build(const nfsu::CrowdSkinStream& sk,size_t count) {
            active.clear();
            std::vector<BeamBounds> raw(sk.bone_count);
            for(size_t k=0;k<count;k++){
                const auto& v=sk.vertices[k];
                const auto& p=v.vertex;
                if(!std::isfinite(p.px)||!std::isfinite(p.py)||!std::isfinite(p.pz))return;
                float sum=0;
                for(unsigned j=0;j<3;j++){
                    const auto w=v.weight[j];
                    if(w==0)continue;
                    if(!(w>0)||v.bone[j]>=raw.size())return;
                    sum+=w;
                    auto& box=raw[v.bone[j]];
                    box.add(p.px,p.pz,p.py,!box.valid);
                }
                if(!(std::abs(sum-1.f)<.001f))return;
            }
            for(unsigned i=0;i<raw.size();i++)if(raw[i].valid){
                Influence v{i,{},{}};
                for(unsigned j=0;j<3;j++){
                    const auto lo=raw[i].low[j],hi=raw[i].high[j];
                    v.center[j]=(lo+hi)*.5f;
                    v.radius[j]=(hi-lo)*.5f;
                }
                active.push_back(v);
            }
        }
        BeamBounds project(const nfsu::CrowdSkinStream& sk)const{
            BeamBounds q;
            if(active.empty())return q;
            auto lo=vdupq_n_f32(1.e20f),hi=vdupq_n_f32(-1.e20f);
            for(const auto& b:active){
                if(b.bone>=sk.bone_count)return q;
                const auto& mat=sk.matrices[b.bone];
                auto center=vld1q_f32(mat.data()+12);
                auto span=vdupq_n_f32(0.f);
                for(unsigned i=0;i<3;i++){
                    const auto row=vld1q_f32(mat.data()+4*i);
                    center=vmlaq_n_f32(center,row,b.center[i]);
                    span=vmlaq_n_f32(span,vabsq_f32(row),b.radius[i]);
                }
                lo=vminq_f32(lo,vsubq_f32(center,span));
                hi=vmaxq_f32(hi,vaddq_f32(center,span));
            }
            // Enclose all transformed influence boxes before rejecting
            // the whole actor. The skin shader uses nonnegative weights.
            // Unsupported weights kept active empty during load.
            // Include the parser weight tolerance and transform rounding.
            const auto slack=vmlaq_n_f32(vdupq_n_f32(.05f),
                vmaxq_f32(vabsq_f32(lo),vabsq_f32(hi)),.0011f);
            float l[4],h[4];
            vst1q_f32(l,vsubq_f32(lo,slack));vst1q_f32(h,vaddq_f32(hi,slack));
            q.add(l[0],l[1],l[2],true);q.add(h[0],h[1],h[2],false);
            return q;
        }
    };
    std::vector<ActorBounds> actor_bounds_;
#endif
    struct Resource {
        void* gpu=nullptr;
        SceGxmTexture image{};
        size_t frame=kNoHandle;
        size_t stream_stride=0;
        unsigned copied=0;
        const UploadResource* stream=nullptr;
        Normal* normals=nullptr;
#ifdef DRIVE_BATCH
        const unsigned short* local_indices=nullptr;
        unsigned slot=0,start=0;
        unsigned short alias_step=0,aliases=0;
#endif
        bool track=false,solid_alpha=true,road_levels=false;
        BeamBounds beam;
    };
    std::vector<Resource> data_;
    struct ExtraBank {
        SceUID uid=-1;
        unsigned char* mapped=nullptr;
        ~ExtraBank(){
            if(mapped)sceGxmUnmapMemory(mapped);
            if(uid>=0)sceKernelFreeMemBlock(uid);
        }
    };
    std::vector<std::unique_ptr<ExtraBank>> browser_banks_;
    unsigned char* next_upload_=nullptr;
    size_t upload_end_=0;

#ifdef DRIVE_WORLD_BATCHES
    std::vector<size_t> streams_;
#endif
    // A single building can span many material groups. The shared track
    // culler sees the entire instance. Use just the referenced vertices
    // for the narrower environment cube faces.
    struct GroupBox {
        BeamBounds box;
        size_t vb=kNoHandle,ib=kNoHandle;
        unsigned first=0,base=0,count=0;
#ifdef DRIVE_GROUND
        float normal[3]{};
        float area2=0;
#endif
#ifdef DRIVE_WORLD_BATCHES
        MirrorMesh mirror;
#endif
    };
#ifdef DRIVE_WORLD_BATCHES
    std::vector<unsigned short> mirror_indices_;
    unsigned simplified_=0;
#endif
    std::unique_ptr<GroupBox[]> groups_bounds_;
    size_t group_count_=0;
    // Main-view visibility belongs to the shared scene selection.
    // Prepared and inline draws must both honor the same submitted set.

    // A showroom vertex buffer covers many unrelated materials and five
    // tunnel placements. Bound the indexed slices once, in local space.
    struct RoomSlice {
        size_t vb=0,ib=0,first=0,base=0,count=0;
        BeamBounds box;
        bool matches(const RecordedDraw& h)const{
            return box.valid&&vb==h.vertex_resource&&ib==h.index_resource&&
                first==h.first_index&&base==h.first_vertex&&count==h.index_count;
        }
    };
    std::unique_ptr<RoomSlice[]> room_;
    size_t room_count_=0;
    void prepare_room(const RecordedCommands& c){
        room_.reset();room_count_=0;
        if(c.borrowed()||!(c.frame.options[2]&8u)||!c.draw_count())return;
        room_.reset(new(std::nothrow) RoomSlice[c.draw_count()]);
        if(!room_)return;
        room_count_=c.draw_count();
        const auto& r=c.resource_table().resources;
        for(size_t i=0;i<room_count_;++i){
            const auto& h=c.draw_view(i).definition;
            if(h.frontend_sprite_view||!h.index_count||h.vertex_resource>=r.size()||h.index_resource>=r.size())continue;
            const auto& vb=r[h.vertex_resource];
            const auto& ib=r[h.index_resource];
            if(vb.streamed_vertices||vb.element_bytes!=sizeof(MeshVertex)||!vb.data||
               ib.kind!=UploadResourceKind::index_buffer||ib.element_bytes!=sizeof(unsigned short)||!ib.data||
               h.first_index>ib.elements||h.index_count>ib.elements-h.first_index||h.first_vertex>=vb.elements)continue;
            const auto* v=reinterpret_cast<const MeshVertex*>(vb.data)+h.first_vertex;
            const auto* ix=reinterpret_cast<const unsigned short*>(ib.data)+h.first_index;
            auto& e=room_[i];
            e.vb=h.vertex_resource;e.ib=h.index_resource;e.first=h.first_index;e.base=h.first_vertex;e.count=h.index_count;
            for(size_t j=0;j<e.count;++j){
                if(ix[j]>=vb.elements-e.base){e.box.valid=false;break;}
                const auto& a=v[ix[j]];
                e.box.add(a.px,a.pz,a.py,j==0);
            }
        }
    }
    void prepare_groups(const RecordedCommands& c){
        if(!c.borrowed()||!c.race_environment)return;
        constexpr size_t limit=8192;
        const size_t n=c.static_track_definition_count();
        size_t count=0;
        for(size_t i=0;i<n;++i){
            const auto id=c.static_track_definition(i).group;
            if(id<limit)count=std::max(count,id+1);
        }
        if(!count)return;
        groups_bounds_.reset(new(std::nothrow) GroupBox[count]);
        if(!groups_bounds_)return;
        group_count_=count;
        const auto& r=c.resource_table().resources;
        for(size_t i=0;i<n;++i){
            const auto& h=c.static_track_definition(i);
            if(h.group>=count||!h.index_count||h.vertex_resource>=r.size()||h.index_resource>=r.size())continue;
            const auto& vb=r[h.vertex_resource];
            const auto& ib=r[h.index_resource];
            if(!data_[h.vertex_resource].track||vb.streamed_vertices||!vb.data||
               ib.kind!=UploadResourceKind::index_buffer||ib.element_bytes!=sizeof(unsigned short)||!ib.data||
               h.first_index>ib.elements||h.index_count>ib.elements-h.first_index||h.first_vertex>=vb.elements)continue;
            const auto* v=reinterpret_cast<const TrackVertex*>(vb.data)+h.first_vertex;
            const auto* ix=reinterpret_cast<const unsigned short*>(ib.data)+h.first_index;
            GroupBox entry;
            for(unsigned j=0;j<h.index_count;++j){
                if(ix[j]>=vb.elements-h.first_vertex){entry.box.valid=false;break;}
                const auto& a=v[ix[j]];
                entry.box.add(a.px,a.pz,a.py,j==0);
#ifdef DRIVE_GROUND
                // Cache the dominant triangle plane once. In world space
                // the third component is height, even on tilted ramps.
                if(j%3==2){
                    const auto& b=v[ix[j-1]];const auto& c=v[ix[j-2]];
                    const float ux=b.px-a.px,uy=b.pz-a.pz,uz=b.py-a.py;
                    const float vx=c.px-a.px,vy=c.pz-a.pz,vz=c.py-a.py;
                    const float x=uy*vz-uz*vy,y=uz*vx-ux*vz,z=ux*vy-uy*vx;
                    const float q=x*x+y*y+z*z;
                    if(q>entry.area2){
                        entry.normal[0]=x;entry.normal[1]=y;entry.normal[2]=z;
                        entry.area2=q;
                    }
                }
#endif
            }
            entry.vb=h.vertex_resource;entry.ib=h.index_resource;
            entry.first=h.first_index;entry.base=h.first_vertex;entry.count=h.index_count;
#ifdef DRIVE_WORLD_BATCHES
            if(pool_&&entry.box.valid&&!h.pipeline.blend&&h.pipeline.depth_write&&
               h.pipeline.alpha_test==shader_manifest::CompareOp::always&&h.material.alpha[3]==0)
                entry.mirror.build(entry.box,v,ix,h.index_count,mirror_indices_);
#endif
            groups_bounds_[h.group]=entry;
        }
    }
    const BeamBounds& extent(const RecordedDraw& h,const Resource& vb)const{
        if(!baseline_&&h.group<group_count_){
            const auto& e=groups_bounds_[h.group];
            if(e.vb==h.vertex_resource&&e.ib==h.index_resource&&e.first==h.first_index&&
               e.base==h.first_vertex&&e.count==h.index_count&&e.box.valid)return e.box;
        }
        return vb.beam;
    }
#ifdef DRIVE_PREP
    TrackPrep prep_;
    // Private to the producer. Entries are indexed by instance but
    // accepted only on a placement identity match within this frame.
    const TrackPrep::Entry* projections_[1024];
#ifdef DRIVE_BENCH
    unsigned prepared_=0;
#endif
#endif
    SceUID uid_=-1,texture_uid_=-1;
    unsigned char* texture_base_=nullptr;
    size_t texture_bytes_=0,first_external_=kNoHandle;
    unsigned char* base_=nullptr;
    SceGxmTexture white_{};
    unsigned page_=0, serial_=0;
    size_t bytes_=0;
    unsigned quads_=0;
#ifdef DRIVE_BENCH
    unsigned hidden_=0,merged_=0,reflected_=0;
#endif
    static constexpr size_t overlay_bytes=6*kFrontendUiMaxQuads*sizeof(vita2d_texture_vertex);
    static constexpr size_t shadow_slots=1+kRaceRivalCapacity+kRaceTrafficCapacity;
    static constexpr size_t shadow_stride=16*sizeof(Vertex);
    static constexpr size_t shadow_base=2048+3*overlay_bytes;
    static constexpr size_t soft_base=shadow_base+3*shadow_slots*shadow_stride;
    static constexpr size_t reserved=soft_base+3*SoftAtlas::capacity*4*sizeof(Vertex);
    static size_t align(size_t v,size_t a) {return (v+a-1)&~(a-1);}
    static void check(int code,const char* name){
        if(code<0)throw std::runtime_error(std::string(name)+" "+std::to_string(code));
    }
    static size_t size(const UploadResource& r,bool road=false) {
#ifdef NFSU_CROWD_PALETTE
        if(r.skin){
#ifdef DRIVE_COMPARE
            return r.elements*(sizeof(BindVertex)+sizeof(Vertex));
#else
            return r.elements*sizeof(BindVertex);
#endif
        }
#endif
        switch(r.kind){
        case UploadResourceKind::index_buffer: return r.bytes;
        case UploadResourceKind::vertex_buffer:
            return r.elements*(sizeof(Vertex)+(!r.streamed_vertices&&r.element_bytes==sizeof(MeshVertex)?sizeof(Normal):0));
        case UploadResourceKind::texture: return plan_texture(r,road).bytes;
        }
        return 0;
    }
    // Vertices, indices, dynamic streams and render targets stay in CDRAM.
    // Move a suffix of immutable textures only when the single block fails.
    // Commit both allocations together so a failure can retry without batches.
    template<class Resources>
    bool split_textures(const Resources& resources,size_t total){
        constexpr size_t mib=1024*1024,page=mib/4;
        SceKernelFreeMemorySizeInfo free{};free.size=sizeof(free);
        if(sceKernelGetFreeMemorySize(&free)<0||free.size_cdram<=int(6*mib))return false;
        // Leave room for the subsequent auxiliary surfaces and system use.
        const size_t budget=(free.size_cdram-5*mib)/page*page;
        const size_t available=free.size_phycont>int(2*mib)?(free.size_phycont-2*mib)/mib*mib:0;
        return split_upload(resources.size(),total,budget,available,[&](size_t i)->size_t{
            const auto& r=resources[i];
            return r.kind==UploadResourceKind::texture&&!r.streamed_vertices?plan_texture(r,data_[i].road_levels).span():0;
        },[&](size_t first,size_t primary,size_t secondary,bool physical){
            const auto scene=sceKernelAllocMemBlock("Drive",
                SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,primary,nullptr);
            if(scene<0)return false;
            const auto tex=sceKernelAllocMemBlock("DriveTex",physical?
                SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW:SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
                secondary,nullptr);
            void* addr=nullptr;
            if(tex<0||sceKernelGetMemBlockBase(tex,&addr)<0||
               sceGxmMapMemory(addr,secondary,SCE_GXM_MEMORY_ATTRIB_READ)<0){
                if(tex>=0)sceKernelFreeMemBlock(tex);
                sceKernelFreeMemBlock(scene);
                return false;
            }
            uid_=scene;bytes_=primary;
            texture_uid_=tex;texture_base_=static_cast<unsigned char*>(addr);
            texture_bytes_=secondary;first_external_=first;
            return true;
        });
    }
    static void texture(Resource& dst,const UploadResource& r) {
        const auto& s=r.texture;
        const bool rgba=s.format==TextureUploadFormat::rgba8;
        const bool bc1=s.format==TextureUploadFormat::dxt1;
        const auto format=rgba?SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR:
            bc1?SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR:SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR;
        const auto plan=plan_texture(r,dst.road_levels);
        plan.copy(static_cast<unsigned char*>(dst.gpu),r.data);
        if(plan.linear){
            check(sceGxmTextureInitLinear(&dst.image,dst.gpu,format,s.width,s.height,1),"linear texture");
            sceGxmTextureSetMinFilter(&dst.image,SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetMagFilter(&dst.image,SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetUAddrMode(&dst.image,SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&dst.image,SCE_GXM_TEXTURE_ADDR_CLAMP);
            return;
        }
        const auto levels=plan.levels;
        check(sceGxmTextureInitSwizzled(&dst.image,dst.gpu,format,s.width,s.height,levels),"texture");
        if(levels>1){
            check(sceGxmTextureSetMipFilter(&dst.image,SCE_GXM_TEXTURE_MIP_FILTER_ENABLED),"road mip filter");
            // The default bias softens long markings on oblique pavement.
            // Use the sharpest of the three device-tested mip settings.
            constexpr unsigned road_bias=19;
            check(sceGxmTextureSetLodBias(&dst.image,road_bias),"road lod");
        }
        sceGxmTextureSetMinFilter(&dst.image,SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetMagFilter(&dst.image,SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetUAddrMode(&dst.image,SCE_GXM_TEXTURE_ADDR_REPEAT);
        sceGxmTextureSetVAddrMode(&dst.image,SCE_GXM_TEXTURE_ADDR_REPEAT);
    }
    template<class V>
    static void vertices(Resource& dst,const UploadResource& r) {
        const auto* from=reinterpret_cast<const V*>(r.data);
        auto* to=static_cast<Vertex*>(dst.gpu);
        dst.track=std::is_same_v<V,TrackVertex>;
        if constexpr(std::is_same_v<V,MeshVertex>)
            if(!dst.normals)dst.normals=reinterpret_cast<Normal*>(to+r.elements);
        for(size_t i=0;i<r.elements;i++){
            const auto& t=from[i];
            // Finish the channel conversion before writing to GPU memory.
            // Reading a just-written color back stalls the uncached upload.
            Vertex out{t.px,t.pz,t.py,t.u,t.v,{}};
            std::memcpy(out.color,t.color,4);
            if constexpr(std::is_same_v<V,MeshVertex>)dst.normals[i]={t.nx,t.nz,t.ny};
            else {
                dst.solid_alpha&=t.color[3]==255;
                std::swap(out.color[0],out.color[2]);
            }
            to[i]=out;
            dst.beam.add(t.px,t.pz,t.py,i==0);
        }
    }
    template<class Frame>
    void matrix(const Frame& f,const DrawInstanceUniform& p,float* out)const {
        // The headlight projector only defines XY and W. Its unused Z
        // was dividing 0 by 0, including in the baseline path.
        const float n=f.projection[2];
        const float a=std::is_same_v<Frame,DrawHeadlightUniform>?0.f:f.projection[3]/(f.projection[3]-n);
        if(!baseline_){
            // Four independent rows. Only row 3 contains a translation.
            // Keep dot product order and single precision throughout.
            const auto r=vld4q_f32(p.rows);
            auto x=r.val[0],y=r.val[2],z=vnegq_f32(r.val[1]);
            const auto sub_last=[](float32x4_t v,float k){
                return vsubq_f32(v,vsetq_lane_f32(k,vdupq_n_f32(0),3));
            };
            x=sub_last(x,f.eye[0]);y=sub_last(y,f.eye[1]);z=sub_last(z,f.eye[2]);
            const auto dot=[&](const float* v){
                return vaddq_f32(vaddq_f32(vmulq_n_f32(x,v[0]),vmulq_n_f32(y,v[1])),
                                 vmulq_n_f32(z,v[2]));
            };
            float32x4x4_t m;
            m.val[0]=vmulq_n_f32(dot(f.right),f.projection[0]);
            m.val[1]=vmulq_n_f32(dot(f.up),f.projection[1]);
            m.val[3]=dot(f.forward);
            m.val[2]=vmulq_n_f32(sub_last(m.val[3],n),a);
            vst4q_f32(out,m);
            return;
        }
        for(int i=0;i<4;i++){
            const float* r=p.rows+4*i;
            float x=r[0],y=r[2],z=-r[1];
            if(i==3){x-=f.eye[0];y-=f.eye[1];z-=f.eye[2];}
            const auto dot=[&](const float* v){return v[0]*x+v[1]*y+v[2]*z;};
            float w=dot(f.forward);
            out[4*i+0]=dot(f.right)*f.projection[0];
            out[4*i+1]=dot(f.up)*f.projection[1];
            out[4*i+2]=(w-(i==3?n:0))*a;
            out[4*i+3]=w;
        }
    }
    // Four clip-space half planes. Reject only if every point of the
    // buffer is on the wrong side of the same edge. Include slack for
    // subpixel rounding and cancellation of large transform components.
    // No divide by W, so boxes straddling the eye remain conservative.
    // The projector maps X/W and Y/W to UV by adding .5, so the
    // headlight footprint spans +/- W/2. It has no contribution behind
    // the eye. Require extra slack at the texture border for interpolation.
    template<bool projector=false>
    static bool offscreen(const BeamBounds& box,const float* clip){
        if(!box.valid)return false;
        float32x4_t lower=vdupq_n_f32(0);
        float32x4_t error=vdupq_n_f32(projector?.1f:.01f);
        for(int i=0;i<4;++i){
            const auto xy=vld1_f32(clip+4*i);
            const auto values=vcombine_f32(xy,vneg_f32(xy));
            const auto w=vdupq_n_f32(clip[4*i+3]);
            const auto planes=vsubq_f32(values,projector?vmulq_n_f32(w,.5f):w);
            const float lo=i==3?1.f:box.low[i],hi=i==3?1.f:box.high[i];
            lower=vaddq_f32(lower,vminq_f32(vmulq_n_f32(planes,lo),vmulq_n_f32(planes,hi)));
            const auto pad=vaddq_f32(vmulq_n_f32(vabsq_f32(w),.04f),
                                     vmulq_n_f32(vabsq_f32(values),projector?.01f:.0001f));
            error=vaddq_f32(error,vmulq_n_f32(pad,std::max(std::fabs(lo),std::fabs(hi))));
        }
        const auto mask=vcgtq_f32(lower,error);
        return vget_lane_u64(vreinterpret_u64_u32(vorr_u32(vget_low_u32(mask),vget_high_u32(mask))),0)!=0;
    }
    // The coarse headlight test only reads clip W. Keep the scalar dot
    // products and eye subtraction in exactly the same order as matrix().
    // Only draws reaching the road shader need the other three columns.
    bool unlit(const DrawHeadlightUniform& f,const DrawInstanceUniform& p,
               const BeamBounds& bounds)const{
        alignas(16) float beam[16];
        if(baseline_)matrix(f,p,beam);
        else{
            const float* v=f.forward;
            for(unsigned i=0;i<4;++i){
                const float* r=p.rows+4*i;
                float x=r[0],y=r[2],z=-r[1];
                if(i==3){x-=f.eye[0];y-=f.eye[1];z-=f.eye[2];}
                beam[4*i+3]=v[0]*x+v[1]*y+v[2]*z;
            }
        }
        return bounds.outside(beam);
    }
    struct Parameter {
        const SceGxmProgramParameter* p=nullptr;
        unsigned offset=0,contiguous=0;
        void init(const SceGxmProgram* src,const char* name) {
            p=sceGxmProgramFindParameterByName(src,name);
            if(!p)throw std::runtime_error(std::string("shader parameter ")+name);
            // Verify the packed float layout against GXM once per program.
            // Stay on the SDK path for any other layout or parameter type.
            if(sceGxmProgramParameterGetCategory(p)!=SCE_GXM_PARAMETER_CATEGORY_UNIFORM||
               sceGxmProgramParameterGetType(p)!=SCE_GXM_PARAMETER_TYPE_F32)return;
            unsigned n=sceGxmProgramParameterGetComponentCount(p)*sceGxmProgramParameterGetArraySize(p);
            // The palette and bone arrays are common on the grid. Use a
            // single copy only after the SDK wrote the identical layout.
            if(n!=1&&n!=4&&n!=16&&n!=68&&n!=128&&n!=192&&n!=228)return;
            offset=sceGxmProgramParameterGetResourceIndex(p);
            const unsigned size=sceGxmProgramGetDefaultUniformBufferSize(src);
            if(size>1024||offset>size||n>size-offset)return;
            alignas(16) float probe[1024]{},expected[1024]{};
            for(unsigned k=0;k<n;++k)expected[offset+k]=float(k+1);
            if(sceGxmSetUniformDataF(probe,p,0,n,expected+offset)==0&&
               std::memcmp(probe,expected,sizeof probe)==0)contiguous=n;
        }
        void put(void* buf,const float* values,unsigned n=4)const{
            if(contiguous==n){
                auto* dst=static_cast<float*>(buf)+offset;
#ifdef DRIVE_PAIR
                if(baseline_){
                    if(n==1)check(sceGxmSetUniformDataF(buf,p,0,n,values),"reference scalar");
                    else std::memcpy(dst,values,n*sizeof(float));
                    return;
                }
#endif
                if(n==4)vst1q_f32(dst,vld1q_f32(values));
                else if(n==16){
                    const auto a=vld1q_f32(values),b=vld1q_f32(values+4);
                    const auto c=vld1q_f32(values+8),d=vld1q_f32(values+12);
                    vst1q_f32(dst,a);vst1q_f32(dst+4,b);
                    vst1q_f32(dst+8,c);vst1q_f32(dst+12,d);
                }else std::memcpy(dst,values,n*sizeof(float));
                return;
            }
            check(sceGxmSetUniformDataF(buf,p,0,n,values),"set uniform");
        }
    };
    static const SceGxmProgram* reg(const unsigned char* src,SceGxmShaderPatcherId& id){
        auto* gxp=reinterpret_cast<const SceGxmProgram*>(src);
        check(sceGxmProgramCheck(gxp),"GXP program");
        check(sceGxmShaderPatcherRegisterProgram(vita2d_get_shader_patcher(),gxp,&id),"register GXP");
        return gxp;
    }
    struct Stage {
        SceGxmShaderPatcherId id=nullptr;
        const SceGxmProgram* src=nullptr;
        SceGxmVertexProgram* prog=nullptr;
        Parameter wvp,shift;
        enum Kind {world,car,crowd,packed,repeat,wheels};
        void init(const unsigned char* bytes,Kind kind=world){
            const bool batch=kind==packed||kind==repeat;
            src=reg(bytes,id);
            if(!batch&&kind!=wheels)wvp.init(src,"wvp");
            if(kind!=car&&kind!=wheels)shift.init(src,"shift");
            SceGxmVertexAttribute a[4]{};
            SceGxmVertexStream s[3]{};
            auto attrib=[&](int i,const char* name,int stream,int offset,int count,SceGxmAttributeFormat format){
                Parameter parameter;parameter.init(src,name);
                a[i].streamIndex=stream;a[i].offset=offset;a[i].componentCount=count;
                a[i].format=format;a[i].regIndex=sceGxmProgramParameterGetResourceIndex(parameter.p);
            };
            attrib(0,"point",0,0,3,SCE_GXM_ATTRIBUTE_FORMAT_F32);
            attrib(1,"coord",0,12,2,SCE_GXM_ATTRIBUTE_FORMAT_F32);
            if(kind==crowd){
                attrib(2,"weight",0,20,3,SCE_GXM_ATTRIBUTE_FORMAT_F32);
                attrib(3,"joint",0,32,3,SCE_GXM_ATTRIBUTE_FORMAT_F32);
            }else if(kind==car||kind==wheels)attrib(2,"normal",1,0,3,SCE_GXM_ATTRIBUTE_FORMAT_F32);
            else attrib(2,"color",0,20,4,SCE_GXM_ATTRIBUTE_FORMAT_U8N);
            s[0].stride=sizeof(Vertex);s[1].stride=sizeof(Normal);
            s[0].indexSource=s[1].indexSource=SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
            if(kind==crowd)s[0].stride=sizeof(BindVertex);
            if(kind==wheels){
                attrib(3,"slot",2,0,1,SCE_GXM_ATTRIBUTE_FORMAT_F32);
                s[2].stride=4;s[2].indexSource=SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT;
            }
            if(batch){
                attrib(3,"slot",1,0,1,kind==packed?SCE_GXM_ATTRIBUTE_FORMAT_U8:SCE_GXM_ATTRIBUTE_FORMAT_F32);
                s[1].stride=kind==packed?sizeof(MatrixSlot):sizeof(float);
                if(kind==packed)s[0].indexSource=s[1].indexSource=SCE_GXM_INDEX_SOURCE_INDEX_32BIT;
                else s[1].indexSource=SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT;
            }
            check(sceGxmShaderPatcherCreateVertexProgram(vita2d_get_shader_patcher(),id,a,
                batch||kind==crowd||kind==wheels?4:3,s,kind==wheels?3:batch||kind==car?2:1,&prog),"vertex shader");
        }
        ~Stage(){
            auto* p=vita2d_get_shader_patcher();
            if(prog)sceGxmShaderPatcherReleaseVertexProgram(p,prog);
            if(id)sceGxmShaderPatcherUnregisterProgram(p,id);
        }
    };
#ifdef DRIVE_MSAA
    static constexpr auto display_samples=SCE_GXM_MULTISAMPLE_2X;
#else
    static constexpr auto display_samples=SCE_GXM_MULTISAMPLE_NONE;
#endif
    struct Pixel {
        SceGxmShaderPatcherId id=nullptr;
        SceGxmFragmentProgram* prog[4]{};
        const SceGxmProgram* init(const unsigned char* bytes,const Stage& vertex,SceGxmMultisampleMode samples=display_samples,bool opaque=false,
                                  bool overlay=false){
            const auto* src=reg(bytes,id);
            for(unsigned i=0;i<(opaque?1u:overlay?4u:3u);++i){
                SceGxmBlendInfo b{};
                b.colorFunc=b.alphaFunc=SCE_GXM_BLEND_FUNC_ADD;
                // vita2d additive overlays use ONE, ONE. Scene lights
                // continue to use SRC_ALPHA, ONE (program 2).
                b.colorSrc=b.alphaSrc=i==3?SCE_GXM_BLEND_FACTOR_ONE:SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
                b.colorDst=b.alphaDst=i>=2?SCE_GXM_BLEND_FACTOR_ONE:SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                b.colorMask=SCE_GXM_COLOR_MASK_ALL;
                check(sceGxmShaderPatcherCreateFragmentProgram(vita2d_get_shader_patcher(),id,
                    SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,samples,
                    i?&b:nullptr,vertex.src,&prog[i]),"fragment shader");
            }
            return src;
        }
        ~Pixel(){
            auto* p=vita2d_get_shader_patcher();
            for(auto* f:prog)if(f)sceGxmShaderPatcherReleaseFragmentProgram(p,f);
            if(id)sceGxmShaderPatcherUnregisterProgram(p,id);
        }
    };
    Stage world_,body_,road_;
    unsigned joined_=0,instanced_=0,groups_=0;
#ifdef DRIVE_BATCH
    static constexpr unsigned batch_limit=12,index_capacity=96*1024;
    Stage packed_,repeat_;
    Parameter palette_,style_;
    Vertex* pool_=nullptr;
    // Packed vertices reference one of 12 matrices, using the row
    // offset 0,4,...,44. Keep the small per-instance stream unchanged.
    static_assert((batch_limit-1)*4<=255);
    MatrixSlot* slots_=nullptr;
    float* repeat_slots_=nullptr;
    unsigned* joined_indices_=nullptr;
    unsigned used_=0;
#ifndef DRIVE_WORLD_BATCHES
    // With world baking disabled, batch() is the only writer and advances
    // monotonically within each page. Remember exactly which immutable
    // local spans were widened at each offset on its preceding visit.
    struct IndexHistory {
        struct Span {
            const unsigned short* src;
            unsigned start,length,base;
        };
        static constexpr unsigned limit=512;
        struct Page { Span spans[limit]; unsigned size=0; };
        Page pages[4];
        Page *current[3]={pages,pages+1,pages+2},*old=pages+3,*writing=nullptr;
        unsigned read=0;
        void begin(unsigned page){
            std::swap(old,current[page]);
            writing=current[page];writing->size=read=0;
        }
        bool hit(const unsigned short* src,unsigned start,unsigned length,unsigned base){
            if(writing->size==limit)return false;
            writing->spans[writing->size++]={src,start,length,base};
            while(read<old->size&&old->spans[read].start<start)++read;
            if(read==old->size)return false;
            const auto& before=old->spans[read];
            return before.start==start&&before.src==src&&before.length==length&&before.base==base;
        }
    };
    std::unique_ptr<IndexHistory> history_;
#endif
    static bool batch_mesh(const UploadResource& r){
        return r.kind==UploadResourceKind::vertex_buffer&&!r.streamed_vertices&&
               r.element_bytes==sizeof(TrackVertex);
    }
    // Each input index selects both a vertex and a matrix slot. Give
    // small, often repeated track meshes alternative slots so interleaved
    // placements can share one draw without changing primitive order.
    size_t plan_aliases(const RecordedCommands& c){
        const auto& resources=c.resource_table().resources;
        const auto* source=c.package_identity();
        if(!source||!c.race_environment)return 0;
        const auto n=resources.size();
        std::unique_ptr<unsigned char[]> uses(new(std::nothrow) unsigned char[n]{});
        if(!uses)return 0;
        for(size_t i=0;i<c.static_track_instance_count();++i){
            const auto id=source->track_mesh(i);
            if(id<n&&uses[id]<12)++uses[id];
        }
        for(size_t i=0;i<c.static_track_definition_count();++i){
            const auto& h=c.static_track_definition(i);
            if(h.mesh>=n||h.vertex_resource>=n||!h.index_count||h.index_count>1536)continue;
            const auto& r=resources[h.vertex_resource];
            if(!batch_mesh(r)||!r.elements||r.elements>512||uses[h.mesh]<2)continue;
            data_[h.vertex_resource].alias_step=static_cast<unsigned short>(r.elements);
            data_[h.vertex_resource].aliases=uses[h.mesh];
        }
        // Reserve at most four 256 KiB pages. Prioritize reused props
        // before giving a second copy to less frequent surfaces.
        constexpr size_t limit=36864;
        size_t count=0;
        for(size_t i=0;i<n;++i)uses[i]=static_cast<unsigned char>(data_[i].aliases);
        for(unsigned pass=0;pass<2;++pass){
            for(size_t i=0;i<n;++i){
                auto& vb=data_[i];
                if(!vb.alias_step||((uses[i]>=6)!=(pass==0)))continue;
                const unsigned want=pass?1:3;
                vb.aliases=std::min<size_t>(want,(limit-count)/vb.alias_step);
                count+=vb.aliases*vb.alias_step;
            }
        }
        return count;
    }
    static unsigned alias_slot(unsigned slot,unsigned copy){
        return (slot+5*copy)%batch_limit;
    }
    static bool ordinary(const RecordedDrawView& v){
        const auto& h=v.definition;
        const auto& m=v.material;
        return v.submit&&v.track_instance&&h.texture_resource!=kNoHandle&&
               h.index_count&&h.index_count<=1536&&m.alpha[3]==0&&
               m.fallback[3]!=7&&m.fallback[3]!=8&&m.fallback[3]!=9;
    }
    // Compatibility is transitive across adjacent entries. Do not include
    // the dynamic index cap, slot collisions or repeat mode here.
    static bool compatible(const RecordedDrawView& first,const RecordedDrawView& next){
        const auto& a=first.definition;
        const auto& b=next.definition;
        return ordinary(next)&&a.texture_resource==b.texture_resource&&
            a.program==b.program&&a.pipeline.depth_write==b.pipeline.depth_write&&
            a.pipeline.blend==b.pipeline.blend&&a.pipeline.blend_dst==b.pipeline.blend_dst&&
            a.pipeline.alpha_test==b.pipeline.alpha_test&&a.pipeline.alpha_ref==b.pipeline.alpha_ref&&
            first.material.alpha[0]==next.material.alpha[0]&&
            !std::memcmp(first.material.uv_animation,next.material.uv_animation,4*sizeof(float));
    }
#ifdef DRIVE_GROUND
    unsigned unlit_=0;
    bool light_receiver(const RecordedDrawView& v)const{
        if(baseline_)return true;
        const auto& h=v.definition;
        if(v.material.fallback[3]==7)return true;
        if(h.pipeline.blend||!h.pipeline.depth_write||h.texture_resource==kNoHandle||
           v.material.alpha[3]!=0)return false;
        if(h.group>=group_count_)return true;
        const auto& box=groups_bounds_[h.group];
        if(box.area2<=0||box.vb!=h.vertex_resource||box.ib!=h.index_resource)return true;
        const auto* n=box.normal;
        const auto* r=v.placement.rows;
        const float z=n[0]*r[2]+n[1]*r[6]+n[2]*r[10];
        const float x=n[0]*r[0]+n[1]*r[4]+n[2]*r[8];
        const float y=n[0]*r[1]+n[1]*r[5]+n[2]*r[9];
        return z*z>=x*x+y*y;
    }
#endif
    // Reduce only the tiny geometry of the two offscreen views. Compare
    // projected AABB width and height to the target, not the display size.
    // Keep bright sprites, translucent surfaces and objects near the eye.
    static bool small_reflection(const BeamBounds& bounds,const float* m,bool cube,float pixels=4.f){
        if(!bounds.valid)return false;
        float w=m[15],x=0,y=0,dw=0;
        for(int j=0;j<3;++j){
            const float width=bounds.high[j]-bounds.low[j];
            dw+=std::fabs(m[j*4+3])*width;
            w+=std::min(m[j*4+3]*bounds.low[j],m[j*4+3]*bounds.high[j]);
            x+=std::fabs(m[j*4])*width;
            y+=std::fabs(m[j*4+1])*width;
        }
        // For any two visible points, |x2/w2| <= 1, hence
        // |x1/w1 - x2/w2| <= (|x1-x2| + |w1-w2|) / min(w).
        // A narrow object running away from the camera may cover many pixels.
        return w>8.f&&(x+dw)*(cube?64.f:80.f)<w*pixels&&(y+dw)*(cube?64.f:45.f)<w*pixels;
    }
#ifdef DRIVE_WORLD_BATCHES
#include "city_batches.inl"
#endif
    // Reflection draws are copies, not references to a shared packet.
    // Match geometry and render state explicitly. The cube uses white tint.
    // A mirrored native world surface doubles vertex alpha, which can be
    // moved to a constant only if all vertices in the buffer are opaque.
    unsigned reflect_run(SceGxmContext* g,const RecordedCommands& c,
                         const DrawFrameUniform& frame,const RecordedDrawView& first,
                         size_t at,size_t end,bool probe,SceGxmVertexProgram*& bound,
                         const Vertex*& last){
        const auto& h=first.definition;
        const auto& m=first.material;
        const auto& vb=data_[h.vertex_resource];
        if(at+1>=end||!vb.track||h.texture_resource==kNoHandle||m.alpha[3]!=0||
           !h.index_count||h.index_count%3||h.index_count>1536||
           (probe?(m.fallback[3]!=6&&m.fallback[3]!=7):
                  (m.fallback[3]!=8||!vb.solid_alpha||h.frontend_sprite_view)))return 1;
        const DrawInstanceUniform* poses[batch_limit];
        poses[0]=&first.placement;
        unsigned n=1;
        for(;n<batch_limit&&at+n<end;++n){
            const auto& b=probe?c.frontend_cube_draws[at+n]:c.reflection_draw(at+n);
            if(b.vertex_resource!=h.vertex_resource||b.texture_resource!=h.texture_resource||
               b.index_resource!=h.index_resource||b.first_vertex!=h.first_vertex||
               b.first_index!=h.first_index||b.index_count!=h.index_count||
               b.frontend_sprite_view!=h.frontend_sprite_view||b.program!=h.program||
               b.pipeline.depth_write!=h.pipeline.depth_write||b.pipeline.blend!=h.pipeline.blend||
               b.pipeline.blend_dst!=h.pipeline.blend_dst||b.pipeline.alpha_test!=h.pipeline.alpha_test||
               b.pipeline.alpha_ref!=h.pipeline.alpha_ref||b.material.alpha[3]!=0||
               b.material.fallback[3]!=m.fallback[3]||b.material.alpha[0]!=m.alpha[0]||
               std::memcmp(b.material.uv_animation,m.uv_animation,sizeof m.uv_animation))break;
            poses[n]=&b.placement;
        }
        if(n<2)return 1;
        if(bound!=repeat_.prog){
            sceGxmSetVertexProgram(g,repeat_.prog);bound=repeat_.prog;
        }
        void* buf=nullptr;
        check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"reflection uniforms");
        alignas(16) float fallback[batch_limit*16];
        const bool direct=palette_.contiguous==16*batch_limit;
        auto* palette=direct?static_cast<float*>(buf)+palette_.offset:fallback;
        if(!direct)std::fill_n(fallback,16*batch_limit,0.f);
        for(unsigned i=0;i<n;++i)matrix(frame,*poses[i],palette+16*i);
        if(!direct)palette_.put(buf,palette,16*batch_limit);
        float uv[4];transform_uv(frame,m,uv);
        // Keep the track vertex lighting in both reflection passes.
        // The cube uses material alpha, the road uses doubled alpha.
        const float style[4]={2.f,0.f,probe?m.alpha[0]:2*m.alpha[0],0};
        repeat_.shift.put(buf,uv);style_.put(buf,style);
        if(h.pipeline.alpha_test!=shader_manifest::CompareOp::always){
            const float threshold=(h.pipeline.alpha_ref+.5f)/255.f;
            cut_.put(fragment(g),&threshold,1);
        }
        auto* verts=static_cast<const Vertex*>(vb.gpu)+h.first_vertex;
        sceGxmSetVertexStream(g,0,verts);
        sceGxmSetVertexStream(g,1,repeat_slots_);
        auto* ix=static_cast<unsigned short*>(data_[h.index_resource].gpu)+h.first_index;
        unsigned amount=h.index_count;
#ifdef DRIVE_WORLD_BATCHES
        mirror_lod(h,vb,ix,amount,n);
#endif
        check(sceGxmDrawInstanced(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,
                                  ix,n*amount,amount),"reflection instances");
        instanced_+=n-1;
        ++groups_;last=nullptr;
#ifdef DRIVE_BENCH
        reflected_+=n-1;
#endif
        return n;
    }
    // A rejected candidate is the next item in the same immutable list.
    // Keep the view only within this pass. No pose or state survives it.
    using Pending=std::optional<RecordedDrawView>;
#if defined(DRIVE_PREP) && !defined(DRIVE_WORLD_BATCHES)
#include "track_packets.inl"
#endif
    // The retail list already orders materials. Only consume adjacent entries
    // in that list, retaining the exact order, indices and per-instance WVP.
    // Adjacent copies use the instance stream. Distinct meshes share one
    // indexed stream and a separate immutable transform-slot attribute.
    unsigned batch(SceGxmContext* g,const RecordedCommands& commands,
                   size_t at,size_t end,const RecordedDrawView& first,
                   SceGxmVertexProgram*& bound,const Vertex*& last,Pending& pending) {
        const auto& frame=commands.frame;
        const auto& h=first.definition;
        if(at+1>=end||!ordinary(first))return 1;
        const bool lit=(frame.options[2]&16u)&&commands.headlight_texture!=kNoHandle;
        const RecordedDraw* defs[batch_limit];
        const DrawInstanceUniform* poses[batch_limit];
        defs[0]=&h;poses[0]=&first.placement;
#ifdef DRIVE_PREP
        const TrackPrep::Entry* prepared[batch_limit];
        prepared[0]=prep_.get(at);
#endif
        unsigned n=1,count=h.index_count;
        unsigned copies[batch_limit]{};
        unsigned mask=1u<<data_[h.vertex_resource].slot;
        bool instances=false;
#if defined(DRIVE_PREP) && !defined(DRIVE_WORLD_BATCHES)
        TrackPacket* packet=nullptr;
        if(!old_commands_&&!baseline_&&packets_&&prepared[0]&&prepared[0]->part)
            packet=&packets_[h.group%packet_count];
        const bool cached=packet&&packet->matches(h,end-at,index_capacity-used_,prepared,
            [&](unsigned k){return prep_.get(at+k);});
        if(cached){
            n=packet->size;
            count=packet->indices;
#ifdef DRIVE_BENCH
            ++packet_hits_;
            packet_parts_+=n;
#endif
        }else
#endif
        for(;n<batch_limit&&at+n<end;++n){
#ifdef DRIVE_PREP
            const auto* ready=prep_.get(at+n);
            const auto v=ready?ready->view:commands.draw_view(at+n);
            prepared[n]=ready;
#else
            const auto v=commands.draw_view(at+n);
#endif
            const auto& next=v.definition;
            auto reject=[&](){if(!baseline_)pending.emplace(v);};
#ifdef DRIVE_PREP
            if(ready){
                // A published entry stays available until the join.
                if(!ready->joins_previous){
                    if(old_commands_)reject();
                    break;
                }
                // A repeated draw consumes only its prepared transform.
                // Do not gather another copy of the same geometry metadata.
                if((n==1||instances) && &next==&h){
                    instances=true;
                    count+=h.index_count;
                    continue;
                }
            }else
#endif
            {
                if(!compatible(first,v)){reject();break;}
                const auto& resource=data_[next.vertex_resource];
                if(!resource.track||(lit&&
#ifdef DRIVE_GROUND
                    light_receiver(v)&&
#endif
                    !unlit(commands.headlight_frame,v.placement,resource.beam))){
                    reject();break;
                }
            }
            if(n==1)instances=&next==&h;
            if(instances){
                if(&next!=&h){reject();break;}
            }else{
                const auto& vb=data_[next.vertex_resource];
                if(count+next.index_count>index_capacity-used_){reject();break;}
                unsigned slot=vb.slot;
                if(mask&(1u<<slot)){
                    unsigned j=1;
                    for(;j<=vb.aliases;++j){
                        slot=alias_slot(vb.slot,j);
                        if(!(mask&(1u<<slot)))break;
                    }
                    if(j>vb.aliases){reject();break;}
                    copies[n]=j;
                }
                mask|=1u<<slot;
            }
            defs[n]=&next;poses[n]=&v.placement;
            count+=next.index_count;
        }
        if(n<2)return 1;
#if defined(DRIVE_PREP) && !defined(DRIVE_WORLD_BATCHES)
        if(packet&&!instances&&!cached){
            // Only learn complete spans backed by resident definitions.
            for(unsigned k=1;k<n;++k)
                if(!prepared[k]||!prepared[k]->part){packet=nullptr;break;}
            if(packet){
                for(unsigned k=0;k<n;++k){
                    const auto& part=*defs[k];
                    const auto& vb=data_[part.vertex_resource];
                    packet->spans[k]={&part,data_[part.index_resource].local_indices+part.first_index,
                        vb.start+copies[k]*vb.alias_step+part.first_vertex,alias_slot(vb.slot,copies[k])};
                }
                packet->size=n;packet->indices=count;
            }
        }
#endif
        auto& shader=instances?repeat_:packed_;
        if(bound!=shader.prog){
            sceGxmSetVertexProgram(g,shader.prog);bound=shader.prog;
        }
        void* buf=nullptr;
        check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"batch uniforms");
        // Only slots identified by the immutable stream or instance number
        // are fetched. Never write unused matrices to the uncached ring.
        alignas(16) float fallback[batch_limit*16];
        const bool direct=!baseline_&&palette_.contiguous==16*batch_limit;
        auto* palette=direct?static_cast<float*>(buf)+palette_.offset:fallback;
        if(!direct)std::fill_n(fallback,16*batch_limit,0.f);
        auto* out=joined_indices_+page_*index_capacity+used_;
        for(unsigned k=0;k<n;++k){
#if defined(DRIVE_PREP) && !defined(DRIVE_WORLD_BATCHES)
            const auto* span=cached?&packet->spans[k]:nullptr;
            const auto& item=span?*span->definition:instances?h:*defs[k];
            const unsigned slot=span?span->slot:instances?k:alias_slot(data_[item.vertex_resource].slot,copies[k]);
#else
            const auto& item=instances?h:*defs[k];
            const unsigned slot=instances?k:alias_slot(data_[item.vertex_resource].slot,copies[k]);
#endif
            auto* dest=palette+16*slot;
#ifdef DRIVE_PREP
            if(prepared[k]){
                std::memcpy(dest,prepared[k]->clip,16*sizeof(float));
#ifdef DRIVE_BENCH
                ++prepared_;
                if(prepared[k]->clip!=prepared[k]->storage)++samplers.reused;
#endif
            }else
#endif
            matrix(frame,*poses[k],dest);
            if(!instances){
                const unsigned short* src;
                unsigned offset;
#if defined(DRIVE_PREP) && !defined(DRIVE_WORLD_BATCHES)
                if(span){src=span->source;offset=span->base;}else
#endif
                {
                    const auto& vb=data_[item.vertex_resource];
                    src=data_[item.index_resource].local_indices+item.first_index;
                    offset=vb.start+copies[k]*vb.alias_step+item.first_vertex;
                }
#ifndef DRIVE_WORLD_BATCHES
                // The scalar reference must refill this page independently.
                if(!baseline_&&history_&&history_->hit(src,
                       unsigned(out-(joined_indices_+page_*index_capacity)),item.index_count,offset)){
#ifdef DRIVE_BENCH
                    saved_indices_+=item.index_count;
#endif
                    out+=item.index_count;
                    continue;
                }
#endif
                unsigned j=0;
                if(!baseline_){
                    const auto add=vdupq_n_u32(offset);
                    for(;j+8<=item.index_count;j+=8){
                        const auto ix=vld1q_u16(src+j);
                        vst1q_u32(out+j,vaddw_u16(add,vget_low_u16(ix)));
                        vst1q_u32(out+j+4,vaddw_u16(add,vget_high_u16(ix)));
                    }
                }
                for(;j<item.index_count;++j)out[j]=offset+src[j];
                out+=item.index_count;
            }
        }
        float uv[4];transform_uv(frame,first.material,uv);
        const float style[4]={2,0,first.material.alpha[0],0};
        shader.shift.put(buf,uv);style_.put(buf,style);
        if(!direct)palette_.put(buf,palette,16*batch_limit);
        if(h.pipeline.alpha_test!=shader_manifest::CompareOp::always){
            const float threshold=(h.pipeline.alpha_ref+.5f)/255.f;
            cut_.put(fragment(g),&threshold,1);
        }
        if(instances){
            auto* verts=static_cast<const Vertex*>(data_[h.vertex_resource].gpu)+h.first_vertex;
            sceGxmSetVertexStream(g,0,verts);
            sceGxmSetVertexStream(g,1,repeat_slots_);
            const auto* ix=static_cast<const unsigned short*>(data_[h.index_resource].gpu)+h.first_index;
            check(sceGxmDrawInstanced(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,
                                      ix,count,h.index_count),"track instances");
            instanced_+=n-1;
        }else{
            sceGxmSetVertexStream(g,0,pool_);sceGxmSetVertexStream(g,1,slots_);
            check(sceGxmDraw(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U32,
                             out-count,count),"track batch");
            used_+=count;
            joined_+=n-1;
        }
        ++groups_;last=nullptr;
        return n;
    }
#endif
#ifdef NFSU_CROWD_PALETTE
    Stage crowd_;
    Parameter bones_;
    unsigned skinned_=0;
#ifdef DRIVE_COMPARE
    bool reference_=false;
    void draw_reference(SceGxmContext* g,const DrawFrameUniform& frame,
                        const RecordedDrawView& v,Resource& vb){
        const auto& h=v.definition;
        const auto& s=*vb.stream->skin;
        const auto count=vb.stream->elements;
        auto* dst=reinterpret_cast<Vertex*>(static_cast<BindVertex*>(vb.gpu)+count);
        if(vb.copied!=serial_){
            std::vector<MeshVertex> temp(count);
            update_crowd_positions(s.vertices,count,s.matrices,temp.data());
            for(unsigned k=0;k<count;++k){
                const auto& p=temp[k];const auto& src=s.vertices[k].vertex;
                dst[k]={p.px,p.pz,p.py,src.u,src.v,{}};
                std::memcpy(dst[k].color,src.color,4);
            }
            vb.copied=serial_;
        }
        alignas(16) float wvp[16],uv[4];
        matrix(frame,v.placement,wvp);transform_uv(frame,v.material,uv);
        sceGxmSetVertexStream(g,0,dst);
        void* buf=nullptr;
        check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"reference uniforms");
        world_.wvp.put(buf,wvp,16);world_.shift.put(buf,uv);
        world_uniforms(buf,v,vb,false,false,false);
        const auto* ix=static_cast<const unsigned short*>(data_[h.index_resource].gpu)+h.first_index;
        check(sceGxmDraw(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,ix,h.index_count),"reference crowd");
    }
#endif
    void draw_crowd(SceGxmContext* g,const DrawFrameUniform& frame,
                    const RecordedDrawView& v,const Resource& vb) {
        const auto& h=v.definition;
        const auto& s=*vb.stream->skin;
        if(h.first_vertex||h.vertex_count!=vb.stream->elements||
           h.texture_resource==kNoHandle||h.pipeline.blend||!h.pipeline.depth_write||
           h.pipeline.alpha_test!=shader_manifest::CompareOp::always)
            throw std::runtime_error("invalid crowd draw");
        const auto* mat=s.materials;
        const auto* end=mat+s.material_count;
        while(mat!=end&&mat->first_index!=h.first_index)++mat;
        if(mat==end||mat->index_count!=h.index_count)
            throw std::runtime_error("crowd palette range");
        // Bind the authored local palette. Bone 0 is harmless padding for
        // unused slots, all weighted indices were validated by skin_mesh.
        alignas(16) float rows[19*12],wvp[16],uv[4];
        for(unsigned i=0;i<19;++i){
            unsigned b=mat->raw[33+i];
            auto& m=s.matrices[b<s.bone_count?b:0];
            for(unsigned j=0;j<3;++j)
                for(unsigned k=0;k<4;++k)rows[12*i+4*j+k]=m[4*k+j];
        }
        matrix(frame,v.placement,wvp);transform_uv(frame,v.material,uv);
        sceGxmSetVertexStream(g,0,vb.gpu);
        void* buf=nullptr;
        check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"crowd uniforms");
        crowd_.wvp.put(buf,wvp,16);crowd_.shift.put(buf,uv);
        bones_.put(buf,rows,19*12);
        const auto* ix=static_cast<const unsigned short*>(data_[h.index_resource].gpu)+h.first_index;
        check(sceGxmDraw(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,ix,h.index_count),"crowd draw");
        ++skinned_;
    }
#endif
    // The patcher can place uniforms at different offsets in each binary.
    struct RoadPixel : Pixel {
        Parameter flags;
        void load(const unsigned char* bytes,const Stage& vertex){
            flags.init(init(bytes,vertex),"flags");
        }
    };
    struct BodyPixel : Pixel {
        Parameter minimum,range,lamp;
        void load(const unsigned char* bytes,const Stage& vertex,bool atlas,bool opaque=false){
            const auto* src=init(bytes,vertex,display_samples,opaque);
            if(atlas){
                minimum.init(src,"envMin");
                range.init(src,"envRange");
            }
            lamp.init(src,"lamp");
        }
    };
    Pixel solid_,mask_;
    Pixel reduce_,radial_,combine_;
    bool quality_=false,filter_scene_=false;
    // Auxiliary vita2d targets are single-sample. The source for a filtered
    // scene must match the main scene programs, including 2x MSAA and depth.
    struct SpeedTarget {
        vita2d_texture target{};
        vita2d_texture *half[2]{};
        SceUID block=-1;
        void* memory=nullptr;
        void release() {
            for(auto& image:half)if(image){vita2d_free_texture(image);image=nullptr;}
            if(target.gxm_rtgt)sceGxmDestroyRenderTarget(target.gxm_rtgt);
            if(memory)sceGxmUnmapMemory(memory);
            if(block>=0)sceKernelFreeMemBlock(block);
            target.gxm_rtgt=nullptr;memory=nullptr;block=-1;
        }
        ~SpeedTarget(){release();}
        bool open(bool fast) {
            constexpr unsigned w=960,h=544,color=w*h*4;
            constexpr bool msaa=display_samples==SCE_GXM_MULTISAMPLE_2X;
            // The optional single pass needs local video memory to meet
            // its frame budget. Omit it if this allocation is unavailable.
            const unsigned bytes=fast?2U*1024*1024:color;
            block=sceKernelAllocMemBlock("Speed",fast?SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW:
                SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,bytes,nullptr);
            void* ptr=nullptr;
            if(block<0||sceKernelGetMemBlockBase(block,&ptr)<0||
               sceGxmMapMemory(ptr,bytes,SCE_GXM_MEMORY_ATTRIB_RW)<0)return false;
            memory=ptr;
            if(sceGxmColorSurfaceInit(&target.gxm_sfc,SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                SCE_GXM_COLOR_SURFACE_LINEAR,msaa?SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE:
                SCE_GXM_COLOR_SURFACE_SCALE_NONE,SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,w,h,w,ptr)<0||
               sceGxmTextureInitLinear(&target.gxm_tex,ptr,SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,w,h,1)<0)
                return false;
            vita2d_texture_set_filters(&target,SCE_GXM_TEXTURE_FILTER_LINEAR,SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetUAddrMode(&target.gxm_tex,SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&target.gxm_tex,SCE_GXM_TEXTURE_ADDR_CLAMP);
            SceGxmRenderTargetParams params{};
            params.width=w;params.height=h;params.scenesPerFrame=1;
            params.multisampleMode=display_samples;params.driverMemBlock=-1;
#ifndef NFSU_VITA_APP
            return false; // Standalone scene viewer has no race speed filter.
#else
            target.gxm_sfd=*drive_display_depth();
            // Only Quality draws depth-tested actors after the filter.
            sceGxmDepthStencilSurfaceSetForceStoreMode(&target.gxm_sfd,fast?
                SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED:SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
            if(sceGxmCreateRenderTarget(&params,&target.gxm_rtgt)<0)return false;
            if(fast)return true;
            try{for(auto& image:half)image=Renderer::target(w/2,h/2);}
            catch(const std::runtime_error&){return false;}
            return true;
#endif
        }
    } speed_;
    BodyPixel paint_[2],local_[2];
#ifdef DRIVE_BATCH
    struct WheelSet {
        Stage vertex;
        Parameter poses,common;
        BodyPixel paint[2],local[2];
    };
    std::optional<WheelSet> wheels_;
    void try_wheels(){
        // Link the optional programs last. An incomplete set must release
        // partial registrations and leave the single-copy path usable.
        if(!packed_body_||!repeat_slots_)return;
        try{
            auto& w=wheels_.emplace();
            w.vertex.init(bodyv_repeat_gxp,Stage::wheels);
            w.poses.init(w.vertex.src,"poses");
            w.common.init(w.vertex.src,"commonData");
            for(unsigned i=0;i<2;++i){
                const auto* paint=faces_?(i?bodyf_cube_cut_gxp:bodyf_cube_gxp):(i?bodyf_cut_gxp:bodyf_gxp);
                w.paint[i].load(paint,w.vertex,true,true);
                w.local[i].load(i?bodyf_local_cut_gxp:bodyf_local_gxp,w.vertex,false,true);
            }
        }catch(const std::runtime_error&){wheels_.reset();}
        catch(const std::bad_alloc&){wheels_.reset();}
    }
#endif
    RoadPixel surface_[2],wet_only_[2],lit_only_,base_only_;
#ifdef DRIVE_LIGHT_CONE
    RoadPixel cone_wet_,cone_dry_;
#endif
    static bool uses_environment(const CarShadingMaterial& s){
        if(s.gates[1]==0||s.gates[2]==0)return false;
        // Lighting alpha multiplies both specular and environment terms.
        if(s.diffuse_min[3]==0&&s.diffuse_range[3]==0)return false;
        for(unsigned i=0;i<3;++i)
            if(s.environment_min[i]!=0||s.environment_range[i]!=0)return true;
        return false;
    }
#ifdef DRIVE_MSAA
    Pixel aux_solid_,aux_mask_;
#endif
    Parameter scale_,bias_,cut_,beam_;
    bool packed_lights_=false,packed_body_=false;
    // The cached bytes live in normal CPU memory for one camera pass.
    // Every draw still reserves and fills its own GXM uniform buffer.
    struct BodyCache {
        static constexpr unsigned words=100;
        alignas(16) float image[words];
        const DrawInstanceUniform* placement=nullptr;
        unsigned lights=0;
    };
    Parameter eye_,row_[3],rig_[10],axes_[3],dmin_,drange_,smin_,srange_;
    vita2d_texture *reflect_=nullptr,*cube_=nullptr;
    // Each probe face shares the same depth buffer and render target.
    // The texture owns all six swizzled color surfaces in +X,-X,+Y,-Y,+Z,-Z
    // order. Keep the 2D atlas path for the showroom and for allocation
    // failures. No readback or inter-pass conversion is needed.
    bool faces_=false;
    SceGxmTexture environment_{};
    SceGxmColorSurface sides_[6]{};
    bool cube_ready_=false;
#ifdef DRIVE_CADENCE
    DrawFrameUniform road_view_{};
    bool have_road_=false,held_road_=false;
    unsigned road_holds_=0;
    bool hold_road(const RecordedCommands& commands){
        // Compare against the last capture, never the last reuse. Allow
        // a longer lifetime for dense reflections on a nearly fixed grid.
        // All holds share the same motion and projection budget.
        const auto& now=commands.frame;
        const auto& prev=road_view_;
        const auto close=[](const float* a,const float* b,float limit) {
            const auto x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
            return x*x+y*y+z*z<=limit*limit;
        };
        const bool can=commands.borrowed()&&commands.race_environment&&
                       commands.cube_face_mask!=63;
        const unsigned limit=commands.reflection_draw_count()>300?8u:
            (quality_?2u:commands.cube_face_mask?4u:3u);
        if(have_road_&&can&&road_holds_<limit&&
           close(now.eye,prev.eye,quality_?1.35f:2.6f)&&close(now.right,prev.right,.020f)&&
           close(now.up,prev.up,.020f)&&close(now.forward,prev.forward,.020f)&&
           std::memcmp(now.projection,prev.projection,sizeof now.projection)==0) {
            ++road_holds_;
            return true;
        }
        road_holds_=0;
        road_view_=now;
        have_road_=can;
        return false;
    }
#endif
    unsigned car_draws_=0,capture_draws_=0,road_draws_=0;
    static vita2d_texture* target(unsigned w,unsigned h){
        auto* t=vita2d_create_empty_texture_rendertarget(w,h,SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR);
        if(!t)throw std::runtime_error("reflection target");
        vita2d_texture_set_filters(t,SCE_GXM_TEXTURE_FILTER_LINEAR,SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetUAddrMode(&t->gxm_tex,SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetVAddrMode(&t->gxm_tex,SCE_GXM_TEXTURE_ADDR_CLAMP);
        return t;
    }
    bool open_cube(){
        constexpr unsigned side=128;
        // Six face images and one scratch depth image. Only the color
        // surfaces are sampled. Both layouts use four bytes per sample.
        auto* storage=vita2d_create_empty_texture(side,7*side);
        if(!storage)return false;
        // Non-target allocations in the bundled library leave these unset.
        storage->gxm_rtgt=nullptr;storage->depth_UID=0;
        auto* first=static_cast<unsigned char*>(vita2d_texture_get_datap(storage));
        // A nonzero mip count makes the sampler step past a mip chain
        // between faces, even when the filter does not use lower levels.
        bool ok=first&&sceGxmTextureInitCube(&environment_,first,
                SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,side,side,0)>=0 &&
            sceGxmTextureSetMinFilter(&environment_,SCE_GXM_TEXTURE_FILTER_LINEAR)>=0 &&
            sceGxmTextureSetMagFilter(&environment_,SCE_GXM_TEXTURE_FILTER_LINEAR)>=0;
        for(unsigned i=0;ok&&i<6;++i)
            ok=sceGxmColorSurfaceInit(&sides_[i],SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                SCE_GXM_COLOR_SURFACE_SWIZZLED,SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,side,side,side,first+i*side*side*4)>=0;
        if(ok)ok=sceGxmDepthStencilSurfaceInit(&storage->gxm_sfd,
            SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24,SCE_GXM_DEPTH_STENCIL_SURFACE_TILED,
            side,first+6*side*side*4,nullptr)>=0;
        SceGxmRenderTargetParams params{};
        params.width=params.height=side;
        params.scenesPerFrame=6;
        params.multisampleMode=SCE_GXM_MULTISAMPLE_NONE;
        params.driverMemBlock=-1;
        SceGxmRenderTarget* rt=nullptr;
        if(!ok||sceGxmCreateRenderTarget(&params,&rt)<0){
            vita2d_free_texture(storage);return false;
        }
        storage->gxm_rtgt=rt;
        cube_=storage;
        faces_=true;
        return true;
    }
    void programs(){
        world_.init(worldv_gxp);body_.init(bodyv_gxp,Stage::car);road_.init(roadv_gxp);
#ifdef NFSU_CROWD_PALETTE
        crowd_.init(crowdv_gxp,Stage::crowd);
        bones_.init(crowd_.src,"bones");
#endif
#ifdef DRIVE_BATCH
        packed_.init(batchv_gxp,Stage::packed);
        repeat_.init(batchv_gxp,Stage::repeat);
        palette_.init(packed_.src,"palette");style_.init(packed_.src,"style");
#endif
        solid_.init(worldf_gxp,world_,display_samples,false,true);
#ifdef DRIVE_MSAA
        aux_solid_.init(worldf_gxp,world_,SCE_GXM_MULTISAMPLE_NONE);
        aux_mask_.init(maskf_gxp,world_,SCE_GXM_MULTISAMPLE_NONE);
#endif
        cut_.init(mask_.init(maskf_gxp,world_),"cut");
        // A discard in an opaque program forces unnecessary fragment work.
        // Query parameters for both binaries since the layouts can differ.
        for(unsigned i=0;i<2;++i){
            surface_[i].load(i?roadf_cut_gxp:roadf_gxp,road_);
            wet_only_[i].load(i?roadf_wet_cut_gxp:roadf_wet_gxp,road_);
            const auto* paint=faces_?(i?bodyf_cube_cut_gxp:bodyf_cube_gxp):(i?bodyf_cut_gxp:bodyf_gxp);
            paint_[i].load(paint,body_,true);
            local_[i].load(i?bodyf_local_cut_gxp:bodyf_local_gxp,body_,false);
        }
        // Alpha-tested surfaces never enter the headlight pass.
        lit_only_.load(roadf_lit_gxp,road_);
#ifdef DRIVE_LIGHT_CONE
        cone_wet_.load(roadlamp_gxp,road_);
        cone_dry_.load(roadlamp_lit_gxp,road_);
#endif
        base_only_.load(roadf_base_gxp,road_);
        scale_.init(world_.src,"scale");bias_.init(world_.src,"bias");beam_.init(road_.src,"beam");
        const auto* v=body_.src;
        for(unsigned i=0;i<10;i++){
            char label[]={'h',char('0'+i),0};
            rig_[i].init(v,label);
            if(i<3){
                char row[]="row0",axis[]="axes0";row[3]+=i;axis[4]+=i;
                row_[i].init(v,row);axes_[i].init(v,axis);
            }
        }
        packed_lights_=true;
        for(unsigned i=0;i<10;++i)
            if(rig_[i].contiguous!=4 || rig_[i].offset!=rig_[0].offset+4*i)packed_lights_=false;
        eye_.init(v,"eye");dmin_.init(v,"dMin");drange_.init(v,"dRange");
        smin_.init(v,"sMin");srange_.init(v,"sRange");
        // Accept only a complete, non-overlapping image of SDK-verified
        // parameters. Any padding or other layout uses direct setters.
        bool used[BodyCache::words]{};
        auto field=[&](const Parameter& p,unsigned n=4){
            if(p.contiguous!=n||p.offset>BodyCache::words-n)return false;
            for(unsigned j=0;j<n;++j){
                if(used[p.offset+j])return false;
                used[p.offset+j]=true;
            }
            return true;
        };
        packed_body_=field(body_.wvp,16)&&field(eye_)&&field(dmin_)&&field(drange_)&&
                     field(smin_)&&field(srange_);
        for(unsigned i=0;i<3;++i)packed_body_&=field(row_[i])&&field(axes_[i]);
        for(auto& p:rig_)packed_body_&=field(p);
    }
    static void* fragment(SceGxmContext* g){
        void* buffer=nullptr;
        check(sceGxmReserveFragmentDefaultUniformBuffer(g,&buffer),"fragment uniforms");
        return buffer;
    }
    static void local_eye(const DrawFrameUniform& f,const DrawInstanceUniform& p,float* eye){
        const float x=f.eye[0]-p.rows[12],y=-f.eye[2]-p.rows[13],z=f.eye[1]-p.rows[14];
        float sq=0;
        for(int i=0;i<3;++i){
            auto* r=p.rows+i*4;
            eye[i]=x*r[0]+y*r[1]+z*r[2];sq+=eye[i]*eye[i];
        }
        const float k=sq>0?2.78f/std::sqrt(sq):0;
        for(int i=0;i<3;++i)eye[i]*=k;
    }
    void car_uniforms(SceGxmContext* g,void* ring,const RecordedCommands& c,const RecordedDrawView& v,
                      float threshold,const BodyPixel& pixel,bool atlas,const float* clip,BodyCache& cache,
                      bool stage){
        const auto& f=c.frame;
        const auto& p=v.placement;
        const auto& m=v.material;
        const auto& s=m.surface;
        const unsigned slot=v.definition.race_light_slot;
        void* buf=stage?cache.image:ring;
        // In a race the eye comes solely from the fixed camera and pose.
        // Paint and glass still update their material and pixel parameters.
        const bool reuse=stage&&cache.placement&&slot==cache.lights&&
            !std::memcmp(p.rows,cache.placement->rows,sizeof p.rows);
        if(!reuse){
            body_.wvp.put(buf,clip,16);
            float eye[4]={m.environment_color[0],m.environment_color[1],m.environment_color[2],float(f.options[0]!=0)};
            if(c.race_environment){
                local_eye(f,p,eye);
            }
            eye_.put(buf,eye);
            const float* basis[]={f.right,f.up,f.forward};
            for(int i=0;i<3;++i){
                row_[i].put(buf,p.rows+4*i);
                auto* a=basis[i];float sign=i==1?-1.f:1.f;
                float axis[]={sign*a[0],-sign*a[2],sign*a[1],0};
                axes_[i].put(buf,axis);
            }
            if(slot>=c.race_light_slots)throw std::runtime_error("car lighting slot");
            const auto& light=slot?c.actor_lights[slot-1]:c.frontend_light;
            if(packed_lights_&&!baseline_){
                std::memcpy(static_cast<float*>(buf)+rig_[0].offset,light.harmonic,sizeof light.harmonic);
            }else for(int i=0;i<10;i++)rig_[i].put(buf,light.harmonic[i]);
            if(stage){
                cache.lights=slot;
                cache.placement=&p;
            }
        }
#ifdef DRIVE_BENCH
        else ++samplers.pose;
#endif
        const auto scaled=[](void* b,const Parameter& dst,const float* src,float k,bool alpha){
            const float value[]={src[0]*k,src[1]*k,src[2]*k,src[3]*(alpha?k:1.f)};
            dst.put(b,value);
        };
        scaled(buf,dmin_,s.diffuse_min,s.gates[1],true);
        scaled(buf,drange_,s.diffuse_range,s.gates[1],true);
        scaled(buf,smin_,s.specular_min,s.gates[1],false);
        scaled(buf,srange_,s.specular_range,s.gates[1],false);
        if(stage&&ring){
            // Sequential vector stores to the uncached GXM ring. The
            // layout check above covers all 100 words including the tail.
            auto* dst=static_cast<float*>(ring);
            for(unsigned j=0;j<96;j+=16){
                const auto a=vld1q_f32(cache.image+j),b=vld1q_f32(cache.image+j+4);
                const auto c=vld1q_f32(cache.image+j+8),d=vld1q_f32(cache.image+j+12);
                vst1q_f32(dst+j,a);vst1q_f32(dst+j+4,b);
                vst1q_f32(dst+j+8,c);vst1q_f32(dst+j+12,d);
            }
            vst1q_f32(dst+96,vld1q_f32(cache.image+96));
        }
        void* frag=fragment(g);
        if(atlas){
            const float power=cube_ready_?4*s.gates[2]:0;
            scaled(frag,pixel.minimum,s.environment_min,power,false);
            scaled(frag,pixel.range,s.environment_range,power,false);
        }
        static constexpr float lamps[][4]={{},{120.f/255,120.f/255,110.f/255,0},
            {52.f/255,4.f/255,2.f/255,0},{192.f/255,28.f/255,18.f/255,0}};
        const auto mode=unsigned(m.alpha[3]);
        const auto& rgb=lamps[mode<4?mode:0];
        const float lamp[]={rgb[0],rgb[1],rgb[2],threshold};
        pixel.lamp.put(frag,lamp);
    }
#ifdef DRIVE_BATCH
#include "vehicle_instances.inl"
#endif
    static void transform_uv(const DrawFrameUniform& f,const DrawMaterialUniform& m,float* shift){
        auto& uv=m.uv_animation;
        float seconds=f.light[3];
        if(uv[3]==2)seconds=uv[2]?std::trunc(seconds/uv[2]):0;
        for(int i=0;i<2;i++){
            const float v=uv[i]*seconds;
            shift[i]=uv[3]==0?0:uv[3]==3?uv[i]:v-std::trunc(v);
        }
        shift[2]=shift[3]=1;
        if(f.options[0]){shift[1]=1-shift[1];shift[3]=-1;}
    }
    void world_uniforms(void* buf,const RecordedDrawView& v,const Resource& vb,bool sky,bool unlit_capture,bool room){
        const auto& m=v.material;
        float scale[4]={},bias[4]={1,1,1,m.alpha[0]};
        if(v.definition.texture_resource==kNoHandle){
            for(int i=0;i<3;i++)bias[i]=m.fallback[i]/255.f;
        }else if(m.alpha[3]==7){
            unsigned rgb=unsigned(m.alpha[2]);
            for(int i=0;i<3;i++)bias[i]=float((rgb>>(8*i))&255)*(2.f/255);
        }else if(m.alpha[3]==4){
            bias[0]=bias[1]=bias[2]=0;
        }else if(m.alpha[3]==5||m.alpha[3]==8){
            for(int i=0;i<3;i++)bias[i]=m.environment_color[i]*(2.f/255);
            bias[3]*=2;
        }else if(sky||m.fallback[3]==8||m.fallback[3]==9||(vb.stream&&vb.stream->streamed_elements)){
            scale[0]=scale[1]=scale[2]=2;scale[3]=2*m.alpha[0];
            std::fill_n(bias,4,0.f);
        }else if(!unlit_capture&&(vb.track||room)){
            scale[0]=scale[1]=scale[2]=room?1.f:2.f;
            std::fill_n(bias,3,0.f);
        }
        scale_.put(buf,scale);bias_.put(buf,bias);
    }
    // Auxiliary targets stay single-sampled, including the clear program.
    void clear_target(SceGxmContext* g,float alpha=1){
        sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(g,SCE_GXM_DEPTH_FUNC_ALWAYS);
        sceGxmSetVertexProgram(g,world_.prog);
#ifdef DRIVE_MSAA
        sceGxmSetFragmentProgram(g,aux_solid_.prog[0]);
#else
        sceGxmSetFragmentProgram(g,solid_.prog[0]);
#endif
        sceGxmSetFragmentTexture(g,0,&white_);
        const float matrix[]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        const float black[]={0,0,0,alpha},zero[]={0,0,0,0};
        void* buf=nullptr;
        check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"clear uniforms");
        world_.wvp.put(buf,matrix,16);world_.shift.put(buf,zero);
        scale_.put(buf,zero);bias_.put(buf,black);
        sceGxmSetVertexStream(g,0,base_+1792);
        check(sceGxmDraw(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,base_+1920,3),"target clear");
    }
    static void clip(SceGxmContext* g,int face){
        if(face<0)sceGxmSetRegionClip(g,SCE_GXM_REGION_CLIP_NONE,0,0,0,0);
        else{
            unsigned x=(face%3)*128,y=(face/3)*128;
            sceGxmSetRegionClip(g,SCE_GXM_REGION_CLIP_OUTSIDE,x,y,x+127,y+127);
        }
    }
    SoftAtlas soft_;
    vita2d_texture* soft_target_=nullptr;
    SceGxmFragmentProgram* accumulate_=nullptr;
    SceGxmFragmentProgram* composite_=nullptr;
    std::vector<size_t> soft_slots_;
    static bool soft_draw(const RecordedDraw& h) {
        return race_particle_zero_alpha_shader(h) &&
            h.pipeline.blend_dst==shader_manifest::BlendFactor::one_minus_src_alpha &&
            h.pipeline.depth_test==shader_manifest::CompareOp::less_equal &&
            (h.name.find("particle/smoke/")!=std::string::npos ||
             h.name.find("particle/water/")!=std::string::npos ||
             h.name.find("particle/environment/")!=std::string::npos);
    }
    void setup_soft(const RecordedCommands& c) {
        if(!c.borrowed()||!c.race_environment)return;
        const auto base=c.static_track_draw_count(),end=c.draw_count();
        for(size_t i=base;i<end;++i){
            const auto& h=c.draw_view(i).definition;
            if(soft_draw(h)){
                soft_slots_.push_back(i-base);
                if(h.name.find("particle/water/")!=std::string::npos)spray_slot_=i-base;
                if(race_vehicle_smoke_draw(h))smoke_slot_=i-base;
            }
        }
        if(soft_slots_.empty())return;
        // Accumulate premultiplied color and coverage. The ordinary blend
        // would square alpha. Composite uses ONE so RGB is not scaled twice.
        auto make=[&](bool resolve,SceGxmFragmentProgram** out){
            SceGxmBlendInfo b{};
            b.colorFunc=b.alphaFunc=SCE_GXM_BLEND_FUNC_ADD;
            b.colorSrc=resolve?SCE_GXM_BLEND_FACTOR_ONE:SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
            b.alphaSrc=SCE_GXM_BLEND_FACTOR_ONE;
            b.colorDst=b.alphaDst=SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            b.colorMask=SCE_GXM_COLOR_MASK_ALL;
            return sceGxmShaderPatcherCreateFragmentProgram(vita2d_get_shader_patcher(),
                solid_.id,SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                resolve?display_samples:SCE_GXM_MULTISAMPLE_NONE,&b,world_.src,out);
        };
        if(make(false,&accumulate_)<0||make(true,&composite_)<0)return;
        try{soft_target_=target(SoftAtlas::width,SoftAtlas::height);}
        catch(const std::runtime_error&){return;}
    }
    Vertex* soft_vertices(const RecordedDraw& h){
        auto& vb=data_[h.vertex_resource];
        return reinterpret_cast<Vertex*>(static_cast<unsigned char*>(vb.gpu)+page_*vb.stream_stride);
    }
    void soft_source(SceGxmContext* g,const RecordedCommands& c,const RecordedDrawView& v){
        const auto& h=v.definition;
        sceGxmSetFragmentTexture(g,0,&data_[data_[h.texture_resource].frame].image);
        sceGxmSetVertexStream(g,0,soft_vertices(h));
        alignas(16) float mat[16],uv[4];matrix(c.frame,v.placement,mat);
        transform_uv(c.frame,v.material,uv);
        void* buf=nullptr;
        check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"particle uniforms");
        world_.wvp.put(buf,mat,16);world_.shift.put(buf,uv);
        world_uniforms(buf,v,data_[h.vertex_resource],false,false,false);
    }
    void soft_range(SceGxmContext* g,const RecordedDraw& h,unsigned from,unsigned end){
        auto* ix=static_cast<unsigned short*>(data_[h.index_resource].gpu)+6*from;
        check(sceGxmDraw(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,ix,6*(end-from)),"particle range");
    }

    // Dense wheel spray has many overlapping, camera-facing quads. Group
    // them back to front by eye distance, preserving order within a layer.
    // Use disjoint tile-aligned viewports. A one-texel gutter on each
    // side keeps bilinear filtering inside that layer's tile rectangle.
    static constexpr unsigned spray_limit=kRaceWaterPool;
    size_t spray_slot_=kNoHandle,smoke_slot_=kNoHandle;
    int layer_width_=0,layer_height_=0;
    // Dense tire clouds can straddle the camera too. Give wheel water
    // priority and keep the packed path for sparse or distant smoke.
    bool prepare_layers(const RecordedCommands& c,size_t first,size_t end,bool smoke){
        const size_t slot=smoke?smoke_slot_:spray_slot_;
        layer_width_=0;
        if(end<=first||slot==kNoHandle||slot>=end-first)return false;
        const size_t i=first+slot;
        const auto v=c.draw_view(i);
        const auto& h=v.definition;
        if(!v.submit||h.first_index||h.first_vertex||h.index_count%6||
           h.index_count<8*6||h.index_count>spray_limit*6||v.material.alpha[0]<=0.f||
           !soft_draw(h))return false;
        if(smoke?(!race_vehicle_smoke_draw(h)||h.index_count<16*6):
                 h.name.find("particle/water/")==std::string::npos)return false;
        const auto* stream=data_[h.vertex_resource].stream;
        const unsigned n=h.index_count/6;
        if(!stream||!stream->streamed_elements||*stream->streamed_elements<4*n||
           *stream->streamed_elements>stream->elements)return false;
        const auto* src=reinterpret_cast<const MeshVertex*>(stream->data);
        const float near_z=c.frame.projection[2],far_z=c.frame.projection[3];
        if(!(far_z>near_z&&near_z>0))return false;
        alignas(16) float m[16];matrix(c.frame,v.placement,m);
        struct Layer {
            unsigned n=0,next=0;
            float closest=0,farthest=0;
            float x0=480,y0=272,x1=0,y1=0;
            bool full=false;
        };
        Layer layers[4];
        unsigned char bucket[spray_limit];
        const int width=smoke?160:224,height=smoke?96:128;
        static_assert(448<=SoftAtlas::width && 256<=SoftAtlas::height);
        static_assert(SoftAtlas::capacity>=4);
        for(unsigned k=0;k<n;++k){
            const auto& p=src[k*4];
            // All four corners of a billboard share the same camera Z.
            const float w=p.px*m[3]+p.pz*m[7]+p.py*m[11]+m[15];
            // Camera crossings are clipped by GXM in the atlas pass.
            // A single clipped quad must not force all spray to full size.
            if(!std::isfinite(w))return false;
            const unsigned id=w<2.5f?3u:w<4.15f?2u:w<7.f?1u:0u;
            bucket[k]=static_cast<unsigned char>(id);
            auto& layer=layers[id];
            const auto visible=std::clamp(w,near_z,far_z);
            layer.closest=layer.n?std::min(visible,layer.closest):visible;
            layer.farthest=std::max(visible,layer.farthest);
            // Bound only the resolve. The atlas and the far stencil
            // replay still receive every quad. If even one billboard
            // cannot be bounded safely, keep the whole viewport.
            if(!layer.full){
                SoftAtlas::Box b;
                if(!SoftAtlas::project(m,src+k*4,b))layer.full=true;
                else{
                    layer.x0=std::min(layer.x0,b.x0);
                    layer.y0=std::min(layer.y0,b.y0);
                    layer.x1=std::max(layer.x1,b.x1);
                    layer.y1=std::max(layer.y1,b.y1);
                }
            }
            ++layer.n;
        }
        if(layers[0].n==n)return false; // Distant traffic only.
        layer_width_=width;layer_height_=height;
        for(unsigned j=0;j<4;++j){
            auto& layer=layers[j];
            if(!layer.n)continue;
            layer.next=soft_.quads;
            // On Vita trade exact intersections within a near layer for
            // bounded fill cost. Never move mist outside its depth range.
            // Keep a stable plane inside a broad plume where possible.
            const float plane=j==3?1.5f:j==2?2.55f:5.9f;
            const float depth=j?std::clamp(plane,layer.closest,layer.farthest):layer.farthest;
            const float z=std::clamp((1.f-near_z/depth)*
                                    (far_z/(far_z-near_z)),0.f,1.f);
            soft_.items[soft_.count++]={i,layer.next,layer.next+layer.n,
                0,0,480,272,int(j%2)*width,int(j/2)*height,z};
            // Half-screen coordinates. Pad both sides by more than
            // one atlas texel for bilinear filtering and rounding.
            if(!layer.full){
                auto& slice=soft_.items[soft_.count-1];
                const int left=std::max(0,int(layer.x0)-8);
                const int top=std::max(0,int(layer.y0)-8);
                const int right=std::min(480,int(layer.x1)+9);
                const int bottom=std::min(272,int(layer.y1)+9);
                if(right>left&&bottom>top){
                    slice.x=left;slice.w=right-left;
                    slice.y=top;slice.h=bottom-top;
                }
            }
            soft_.quads+=layer.n;
        }
        auto* dst=soft_vertices(h);
        for(unsigned k=0;k<n;++k){
            auto* q=dst+4*layers[bucket[k]].next++;
            for(unsigned j=0;j<4;++j){
                const auto& t=src[4*k+j];
                q[j]={t.px,t.pz,t.py,t.u,t.v,{}};
                std::memcpy(q[j].color,t.color,4);
            }
        }
        return true;
    }
    unsigned prepare_soft(const RecordedCommands& c) {
        soft_.reset();
        if(!soft_target_||!c.borrowed()||!c.race_environment)return 0;
        const size_t start=c.static_track_draw_count(),end=c.draw_count();
        const bool layered=prepare_layers(c,start,end,false)||
                           (!quality_&&prepare_layers(c,start,end,true));
        if(!layered)for(size_t slot:soft_slots_){
            if(start+slot>=end||soft_.count==SoftAtlas::capacity)break;
            const auto i=start+slot;
            auto v=c.draw_view(i);const auto& h=v.definition;
            if(!v.submit||h.index_count<12||v.material.alpha[0]<=0.f||!soft_draw(h))continue;
            auto* stream=data_[h.vertex_resource].stream;
            if(!stream||!stream->streamed_elements||h.first_vertex||h.first_index%6||h.index_count%6)continue;
            const auto used=*stream->streamed_elements;
            const unsigned begin=h.first_index/6,limit=begin+h.index_count/6;
            if(used>stream->elements||limit>used/4)continue;
            const auto* vertices=reinterpret_cast<const MeshVertex*>(stream->data);
            alignas(16) float mat[16];matrix(c.frame,v.placement,mat);
            const auto count=soft_.count;
            if(limit-begin<4)continue;
            soft_.plan(i,mat,vertices,begin,limit,c.frame.projection[2],c.frame.projection[3]);
            unsigned short order[SoftAtlas::split_limit];
            const bool split=!soft_.count&&!begin&&race_vehicle_smoke_draw(h)&&
                soft_.split_smoke(i,mat,vertices,limit,c.frame.projection[2],c.frame.projection[3],order);
            if(count==soft_.count)continue;
            // Also supply the exact full-resolution spans between slices.
            // These vertices are borrowed by both passes, never rewritten.
            Vertex* out=soft_vertices(h);
            for(unsigned j=4*begin;j<4*limit;++j){
                const auto& t=vertices[split?4u*order[j/4]+j%4:j];
                out[j]={t.px,t.pz,t.py,t.u,t.v,{}};
                std::memcpy(out[j].color,t.color,4);
            }
        }
        if(!soft_.count)return 0;
        auto* g=vita2d_get_context();
        DrawingPass drawing;
        drawing.begin(soft_target_);
        sceGxmSetViewport(g,240,240,136,-136,0,1);
        sceGxmSetCullMode(g,SCE_GXM_CULL_NONE);
        clear_target(g,0);
        sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_DISABLED);
        sceGxmSetFragmentProgram(g,accumulate_);
        size_t last=kNoHandle;
        for(unsigned j=0;j<soft_.count;++j){
            const auto& s=soft_.items[j];
            const auto v=c.draw_view(s.draw);
            if(last!=s.draw){soft_source(g,c,v);last=s.draw;}
            if(layer_width_){
                const int x=layer_width_/2,y=layer_height_/2;
                sceGxmSetRegionClip(g,SCE_GXM_REGION_CLIP_OUTSIDE,s.u,s.v,s.u+2*x-1,s.v+2*y-1);
                sceGxmSetViewport(g,s.u+x,x-1,s.v+y,1-y,0,1);
            }else sceGxmSetViewport(g,240+s.u-s.x,240,136+s.v-s.y,-136,0,1);
            soft_range(g,v.definition,s.begin,s.end);
        }
        if(layer_width_)sceGxmSetRegionClip(g,SCE_GXM_REGION_CLIP_NONE,0,0,0,0);
        drawing.finish();
#ifdef DRIVE_FENCES
        fences.close(FenceProbe::soft,soft_.count);
#endif
        return soft_.count+1;
    }
    unsigned composite_soft(const RecordedCommands& c,const RecordedDrawView& v,
                            unsigned& cursor,size_t draw){
        auto* g=vita2d_get_context();
        const auto& h=v.definition;
        const unsigned end=h.first_index/6+h.index_count/6;
        quads_+=h.index_count/6;
        unsigned position=h.first_index/6,calls=0;
        sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_DISABLED);
        sceGxmSetVertexProgram(g,world_.prog);
        auto gap=[&](unsigned limit){
            if(position>=limit)return;
            sceGxmSetFragmentProgram(g,solid_.prog[1]);
            soft_source(g,c,v);
            soft_range(g,h,position,limit);++calls;
        };
        while(cursor<soft_.count&&soft_.items[cursor].draw==draw){
            const auto& s=soft_.items[cursor];
            gap(s.begin);
            auto* out=reinterpret_cast<Vertex*>(base_+soft_base)+
                      (page_*SoftAtlas::capacity+cursor)*4;
            // A cropped spray slice still uses its original projection
            // inside the one-texel gutter. Packed smoke is already local.
            for(int k=0;k<4;++k){
                const int dx=(k==1||k==2)?s.w:0,dy=k>=2?s.h:0;
                out[k]={(s.x+dx)/240.f-1,1-(s.y+dy)/136.f,s.z,
                        (s.u+(layer_width_?1+(s.x+dx)*(layer_width_-2)/480.f:dx))/480.f,
                        (s.v+(layer_width_?1+(s.y+dy)*(layer_height_-2)/272.f:dy))/272.f,{}};
            }
            sceGxmSetVertexStream(g,0,out);
            sceGxmSetFragmentTexture(g,0,&soft_target_->gxm_tex);
            sceGxmSetFragmentProgram(g,composite_);
            const float identity[]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            const float uv[]={0,0,1,1},zero[]={0,0,0,0},unit[]={1,1,1,1};
            void* buf=nullptr;
            check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"resolve uniforms");
            world_.wvp.put(buf,identity,16);world_.shift.put(buf,uv);
            scale_.put(buf,zero);bias_.put(buf,unit);
            // Only approximate the three near bands. The distant band
            // (atlas origin) keeps depth repair across other cars and walls.
            if(layer_width_&&(s.u||s.v)){
                soft_range(g,h,0,1);
                ++cursor;++calls;position=s.end;
                continue;
            }
            // One stencil bit describes whether an occluder is closer
            // than the far plane of this slice. At those samples, replay
            // the source triangles with their original independent Z.
            // The padded rectangle covers all of them. Samples passing
            // the composite clear the bit so no color is applied twice.
            constexpr auto keep=SCE_GXM_STENCIL_OP_KEEP;
            sceGxmSetFrontStencilRef(g,1);
            sceGxmSetFrontStencilFunc(g,SCE_GXM_STENCIL_FUNC_ALWAYS,keep,
                SCE_GXM_STENCIL_OP_REPLACE,SCE_GXM_STENCIL_OP_ZERO,1,1);
            soft_range(g,h,0,1);
            sceGxmSetFrontStencilFunc(g,SCE_GXM_STENCIL_FUNC_EQUAL,keep,keep,keep,1,0);
            sceGxmSetFragmentProgram(g,solid_.prog[1]);
            soft_source(g,c,v);
            soft_range(g,h,s.begin,s.end);
            sceGxmSetFrontStencilFunc(g,SCE_GXM_STENCIL_FUNC_ALWAYS,keep,keep,keep,255,255);
            ++cursor;calls+=2;position=s.end;
        }
        gap(end);
        return calls;
    }
public:
#ifdef DRIVE_FENCES
    // A deliberately serialized rendering experiment. Issue includes
    // driver and CPU work as well as any concurrent GPU execution.
    // The tail is only the remaining time until completion.
    struct FenceProbe {
        enum Pass { capture, road, soft, main, passes };
        unsigned stamp=0,issue[passes]{},tail[passes]{},draws[passes]{},hits[passes]{};
        bool active=false;
        unsigned faces[6]{};
        void begin(unsigned frame,unsigned mask){
            // An even stride aliases with the six-face update cycle.
            // Select 5,16,27,38,49,60 within each 60-interval window.
            const unsigned j=frame?(frame-1)%60:0;
            active=j%11==4;
            if(!active)return;
            for(unsigned i=0;i<6;i++)faces[i]+=(mask>>i)&1u;
            sceGxmFinish(vita2d_get_context());
            stamp=sceKernelGetProcessTimeLow();
        }
        void close(Pass pass,unsigned calls){
            if(!active)return;
            const auto end=sceKernelGetProcessTimeLow();
            sceGxmFinish(vita2d_get_context());
            const auto done=sceKernelGetProcessTimeLow();
            issue[pass]+=end-stamp;
            tail[pass]+=done-end;
            draws[pass]+=calls;
            ++hits[pass];
            stamp=done;
        }
        void report(unsigned frame){
            for(unsigned i=0;i<passes;++i)
                std::printf("VITA_FENCE f=%u pass=%u n=%u calls=%u issue=%u tail=%u\n",
                    frame,i,hits[i],draws[i],issue[i],tail[i]);
            std::printf("VITA_FACES f=%u a=%u b=%u c=%u d=%u e=%u f6=%u\n",
                frame,faces[0],faces[1],faces[2],faces[3],faces[4],faces[5]);
            *this={};
        }
    } fences;
#endif
    Renderer()=default;
    Renderer(const Renderer&)=delete;
    ~Renderer(){
#ifdef DRIVE_TRACK_LEAD
        prep_.close_frame();
#endif
        vita2d_wait_rendering_done();
        if(soft_target_)vita2d_free_texture(soft_target_);
        if(composite_)sceGxmShaderPatcherReleaseFragmentProgram(vita2d_get_shader_patcher(),composite_);
        if(accumulate_)sceGxmShaderPatcherReleaseFragmentProgram(vita2d_get_shader_patcher(),accumulate_);
        if(cube_)vita2d_free_texture(cube_);
        if(reflect_)vita2d_free_texture(reflect_);
#ifdef DRIVE_WORLD_BATCHES
        if(city_vertices_)sceGxmUnmapMemory(city_vertices_);
        if(city_uid_>=0)sceKernelFreeMemBlock(city_uid_);
#endif
        if(texture_base_)sceGxmUnmapMemory(texture_base_);
        if(texture_uid_>=0)sceKernelFreeMemBlock(texture_uid_);
        if(base_)sceGxmUnmapMemory(base_);
        if(uid_>=0)sceKernelFreeMemBlock(uid_);
    }
    // Only append static car data. Existing GPU addresses (including the
    // room, other cars and in-flight frames) never move. Do not rebuild
    // the shader programs, reflection targets or the resident UI atlas.
    bool extend(const RecordedCommands& commands,size_t& used){
        const auto& src=commands.resource_table().resources;
        if(data_.size()>src.size()||commands.borrowed()||commands.race_environment)
            throw std::runtime_error("invalid browser extension");
        if(!next_upload_){
            size_t bytes=0;
            for(size_t i=data_.size();i<src.size();++i){
                const auto& r=src[i];
                // Texture plans validate both linear and compact sources.
                if(r.streamed_vertices||(!r.data&&r.kind!=UploadResourceKind::texture)||!size(r))
                    throw std::runtime_error("invalid starter resource");
                bytes+=align(size(r),64);
            }
            if(!bytes)return true;
            data_.reserve(src.size());
            bytes=align(bytes,256*1024);
            auto bank=std::make_unique<ExtraBank>();
            bank->uid=sceKernelAllocMemBlock("Starter",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,bytes,nullptr);
            if(bank->uid<0)bank->uid=sceKernelAllocMemBlock("Starter",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,bytes,nullptr);
            check(bank->uid,"starter allocation");
            void* addr=nullptr;
            check(sceKernelGetMemBlockBase(bank->uid,&addr),"starter address");
            check(sceGxmMapMemory(addr,bytes,SCE_GXM_MEMORY_ATTRIB_READ),"starter map");
            bank->mapped=static_cast<unsigned char*>(addr);
            browser_banks_.push_back(std::move(bank));
            next_upload_=browser_banks_.back()->mapped;
            upload_end_=src.size();
            used+=bytes;
        }
        if(upload_end_!=src.size())throw std::runtime_error("changed starter upload");
        // Yield between resources. Until the whole bank is ready no
        // visible draw or user selection can reference any new slot.
        size_t submitted=0;
        while(data_.size()<src.size()&&submitted<128*1024){
            const size_t i=data_.size();
            const auto& r=src[i];
            auto& dst=data_.emplace_back();
            dst.frame=i;dst.gpu=next_upload_;
            if(r.kind==UploadResourceKind::texture)texture(dst,r);
            else if(r.kind==UploadResourceKind::index_buffer){
                std::memcpy(dst.gpu,r.data,r.bytes);
#ifdef DRIVE_BATCH
                dst.local_indices=reinterpret_cast<const unsigned short*>(r.data);
#endif
            }else if(r.element_bytes==sizeof(TrackVertex))vertices<TrackVertex>(dst,r);
            else if(r.element_bytes==sizeof(MeshVertex))vertices<MeshVertex>(dst,r);
            else throw std::runtime_error("invalid starter vertices");
            const auto n=align(size(r),64);
            submitted+=n;next_upload_+=n;
        }
        if(data_.size()!=src.size())return false;
        next_upload_=nullptr;
        return true;
    }
    // The base car and room have identical indices and immutable payloads
    // across previews. Only the suffix from the previous selection expires.
    bool replace_previews(const RecordedCommands& c,size_t prefix,size_t& used){
        const auto& resources=c.resource_table().resources;
        if(!prefix||next_upload_||prefix>data_.size()||prefix>resources.size()||
           c.borrowed()||c.race_environment)return false;
        for(const auto& r:resources)if(r.streamed_vertices)return false;
        vita2d_wait_rendering_done();
        data_.resize(prefix);
        browser_banks_.clear();
        used=bytes_+texture_bytes_;
        while(!extend(c,used)){}
        prepare_room(c);
        return true;
    }
    size_t upload(const RecordedCommands& commands,bool quality=false,bool fast_blur=false){
        quality_=quality;
        const auto& resources=commands.resource_table().resources;
        data_.resize(resources.size());
        if(commands.borrowed()&&commands.race_environment){
            const auto count=commands.static_track_definition_count();
            for(size_t i=0;i<count;++i){
                const auto& h=commands.static_track_definition(i);
                if(h.material.fallback[3]==7&&h.texture_resource<resources.size())
                    data_[h.texture_resource].road_levels=true;
            }
        }
#ifdef NFSU_CROWD_PALETTE
        actor_bounds_.clear();actor_bounds_.resize(resources.size());
#endif
        size_t total=reserved;
        for(size_t i=0;i<resources.size();++i){
            const auto& r=resources[i];
#ifdef NFSU_CROWD_PALETTE
            if(r.skin){total+=align(size(r),64);continue;}
#endif
            total+=align(size(r,data_[i].road_levels),64)*(r.streamed_vertices?3:1);
        }
        const size_t original=total;
#ifdef DRIVE_BATCH
        size_t points=0;
        if(commands.borrowed()&&commands.static_track_instance_count())
            for(const auto& r:resources)if(batch_mesh(r))points+=r.elements;
        if(points)total+=align(points*sizeof(MatrixSlot),64)+64+3*index_capacity*sizeof(unsigned);
        const auto standard_total=total;
        const auto extra=points?plan_aliases(commands):0;
        if(extra)total+=align(extra*sizeof(Vertex),64)+align(extra*sizeof(MatrixSlot),64);
#endif
        bytes_=align(total,256*1024);
        uid_=sceKernelAllocMemBlock("Drive",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,bytes_,nullptr);
#ifdef DRIVE_BATCH
        if(extra){
            if(uid_>=0)points+=extra;
            else{
                for(auto& vb:data_)vb.aliases=0;
                bytes_=align(standard_total,256*1024);
                uid_=sceKernelAllocMemBlock("Drive",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,bytes_,nullptr);
            }
        }
        if(uid_<0&&points&&!split_textures(resources,standard_total)){
            points=0;bytes_=align(original,256*1024);
            uid_=sceKernelAllocMemBlock("Drive",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,bytes_,nullptr);
        }
#endif
        if(uid_<0)split_textures(resources,original);
        if(uid_<0)uid_=sceKernelAllocMemBlock("Drive",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,bytes_,nullptr);
        check(uid_,"GXM allocation");
        void* addr=nullptr;
        check(sceKernelGetMemBlockBase(uid_,&addr),"GXM address");
        check(sceGxmMapMemory(addr,bytes_,SCE_GXM_MEMORY_ATTRIB_READ),"GXM map");
        base_=static_cast<unsigned char*>(addr);
        std::memset(base_,255,256);
        const Vertex screen[]={{-1,-1,1,0,0,{}},{3,-1,1,0,0,{}},{-1,3,1,0,0,{}}};
        const unsigned short order[]={0,1,2,0,2,3};
        std::memcpy(base_+1792,screen,sizeof screen);
        std::memcpy(base_+1920,order,sizeof order);
        check(sceGxmTextureInitSwizzled(&white_,base_,SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,8,8,1),"white");
        if(commands.frame.options[2]&10U) {
            if(quality_||commands.race_environment) {
                try{reflect_=target(320,180);}
                catch(const std::runtime_error&){std::printf("VITA_ROAD standard fallback\n");}
            }
            if(!reflect_)reflect_=target(160,90);
        }
        if(commands.race_environment||!commands.frontend_cube_draws.empty()){
            if(!commands.race_environment||!commands.borrowed()||!open_cube())cube_=target(384,256);
        }
        programs();
        if(quality_||fast_blur) {
            if(speed_.open(!quality_)) {
                if(quality_) {
                    reduce_.init(speedreducef_gxp,world_,SCE_GXM_MULTISAMPLE_NONE,true);
                    radial_.init(speedradialf_gxp,world_,SCE_GXM_MULTISAMPLE_NONE,true);
                    combine_.init(speedf_gxp,world_,display_samples,true);
                } else radial_.init(speedradialf_gxp,world_,display_samples,true);
                const Vertex uv[]={{-1,-1,1,0,1,{}},{3,-1,1,2,1,{}},{-1,3,1,0,-1,{}}};
                std::memcpy(base_+1792,uv,sizeof uv);
            } else speed_.release();
            std::printf("VITA_QUALITY blur=%u mirror=%ux%u\n",speed_.target.gxm_rtgt?1u:0u,
                reflect_?vita2d_texture_get_width(reflect_):0u,reflect_?vita2d_texture_get_height(reflect_):0u);
        }
        auto* ptr=base_+reserved;
        size_t texture_offset=0;
#ifdef DRIVE_BATCH
        unsigned offset=0,next_slot=0;
#ifdef DRIVE_WORLD_BATCHES
        unsigned bodies=0;
        if(points&&commands.race_environment){
            size_t count=0;
            for(const auto& r:resources)if(r.kind==UploadResourceKind::vertex_buffer&&
                !r.streamed_vertices&&r.element_bytes==sizeof(MeshVertex))count+=r.elements;
            // The two arrays share the allocation previously occupied by
            // the separate meshes. Do not add alignment between streams.
            if(count){
                body_vertices_=reinterpret_cast<Vertex*>(ptr);
                body_normals_=reinterpret_cast<Normal*>(body_vertices_+count);
                ptr+=align(count*(sizeof(Vertex)+sizeof(Normal)),64);
            }
        }
#endif
        if(points){
            pool_=reinterpret_cast<Vertex*>(ptr);ptr+=align(points*sizeof(Vertex),64);
            slots_=reinterpret_cast<MatrixSlot*>(ptr);ptr+=align(points*sizeof(MatrixSlot),64);
            repeat_slots_=reinterpret_cast<float*>(ptr);ptr+=64;
            for(unsigned j=0;j<batch_limit;++j)repeat_slots_[j]=float(4*j);
            joined_indices_=reinterpret_cast<unsigned*>(ptr);ptr+=3*index_capacity*sizeof(unsigned);
        }
#endif
        for(size_t i=0;i<resources.size();i++){
            const auto& r=resources[i];
            auto& dst=data_[i];
            dst.frame=i;
#ifdef DRIVE_BATCH
#ifdef DRIVE_WORLD_BATCHES
            if(body_vertices_&&r.kind==UploadResourceKind::vertex_buffer&&!r.streamed_vertices&&
               r.element_bytes==sizeof(MeshVertex)){
                dst.start=bodies;dst.gpu=body_vertices_+bodies;dst.normals=body_normals_+bodies;
                vertices<MeshVertex>(dst,r);bodies+=r.elements;
                continue;
            }
#endif
            if(points&&batch_mesh(r)){
                dst.slot=next_slot++%batch_limit;dst.start=offset;
                dst.gpu=pool_+offset;vertices<TrackVertex>(dst,r);
                std::fill_n(slots_+offset,r.elements,MatrixSlot(4*dst.slot));
                offset+=unsigned(r.elements);
                for(unsigned j=1;j<=dst.aliases;++j){
                    Resource copy;
                    copy.gpu=pool_+offset;
                    vertices<TrackVertex>(copy,r);
                    std::fill_n(slots_+offset,r.elements,MatrixSlot(4*alias_slot(dst.slot,j)));
                    offset+=unsigned(r.elements);
                }
                continue;
            }
            if(r.kind==UploadResourceKind::index_buffer)
                dst.local_indices=reinterpret_cast<const unsigned short*>(r.data);
#endif
            if(i>=first_external_&&r.kind==UploadResourceKind::texture&&!r.streamed_vertices){
                const auto span=plan_texture(r,dst.road_levels).span();
                if(span>texture_bytes_-texture_offset)throw std::runtime_error("texture upload layout");
                dst.gpu=texture_base_+texture_offset;
                texture(dst,r);texture_offset+=span;
                continue;
            }
            dst.gpu=ptr;
#ifdef NFSU_CROWD_PALETTE
            if(r.skin){
                if(!r.streamed_vertices||!r.skin->bone_count||!r.skin->matrices)
                    throw std::runtime_error("crowd stream layout");
                dst.stream=&r;
                actor_bounds_.at(i).build(*r.skin,r.elements);
                auto* to=reinterpret_cast<BindVertex*>(ptr);
                for(size_t k=0;k<r.elements;++k){
                    const auto& src=r.skin->vertices[k];
                    const auto& t=src.vertex;
                    to[k]={t.px,t.pz,t.py,t.u,t.v,{},{}};
                    for(unsigned j=0;j<3;++j){
                        to[k].weight[j]=src.weight[j];
                        to[k].joint[j]=float(src.local[j]*3);
                    }
                }
            }else
#endif
            if(r.streamed_vertices){
                if(r.kind!=UploadResourceKind::vertex_buffer||r.element_bytes!=sizeof(MeshVertex)||!r.data)throw std::runtime_error("stream layout "+r.name);
                dst.stream=&r;
                dst.stream_stride=align(size(r),64);
                ptr+=dst.stream_stride*2;
            }
            else if(r.kind==UploadResourceKind::texture)texture(dst,r);
            else if(r.kind==UploadResourceKind::index_buffer)std::memcpy(ptr,r.data,r.bytes);
            else if(r.element_bytes==sizeof(TrackVertex))vertices<TrackVertex>(dst,r);
            else if(r.element_bytes==sizeof(MeshVertex))vertices<MeshVertex>(dst,r);
            else throw std::runtime_error("vertex stride");
            ptr+=align(size(r,dst.road_levels),64);
        }
        if(ptr>base_+bytes_)throw std::runtime_error("upload layout");
#ifdef DRIVE_WORLD_BATCHES
        for(size_t i=0;i<data_.size();++i)if(data_[i].stream)streams_.push_back(i);
#endif
        prepare_room(commands);
        prepare_groups(commands);
#ifdef DRIVE_WORLD_BATCHES
        if(pool_&&commands.borrowed()&&commands.race_environment)prepare_city(commands);
#endif
        setup_soft(commands);
#if defined(DRIVE_BATCH) && !defined(DRIVE_WORLD_BATCHES)
        if(pool_&&commands.race_environment&&commands.static_track_definition_count()){
            history_.reset(new(std::nothrow) IndexHistory);
#ifdef DRIVE_PREP
            parts_.build(commands,group_count_,data_.size());
            if(parts_.items)packets_.reset(new(std::nothrow) TrackPacket[packet_count]);
#endif
        }
#endif
#ifdef DRIVE_BATCH
        if(commands.race_environment)try_wheels();
#endif
#ifdef DRIVE_PREP
        if(commands.borrowed()&&commands.race_environment)prep_.open();
#endif
        return bytes_+texture_bytes_;
    }
    // Four indexed scene vertices fit into the six unindexed vertices
    // already reserved for this quad on the current frame page.
    void draw_overlay_quad(vita2d_texture* texture,const TrackVertex* src,unsigned width,unsigned height,
                           unsigned atlas_height,vita2d_texture_vertex* dst,bool route,bool twice,bool add){
        Vertex quad[4];
        static_assert(sizeof quad<=6*sizeof(*dst));
        overlay_quad(quad,src,width,height,route,kRaceHudAtlasWidth,atlas_height);
        std::memcpy(static_cast<void*>(dst),quad,sizeof quad);
        auto* g=vita2d_get_context();
        sceGxmSetVertexProgram(g,world_.prog);
        sceGxmSetFragmentProgram(g,solid_.prog[add?3:1]);
        check(sceGxmSetFragmentTexture(g,0,&texture->gxm_tex),"overlay texture");
        // z contains clip W. Match the route transform and depth 0.5.
        const float transform[]={1,0,0,0,0,1,0,0,0,0,.5f,1,0,0,0,0};
        const float gain=twice?2.f:1.f;
        const float shift[]={0,0,1,1},scale[]={gain,gain,gain,gain},zero[]={0,0,0,0};
        void* buf=nullptr;
        check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"overlay vertex");
        if(!buf)throw std::runtime_error("overlay uniforms");
        world_.wvp.put(buf,transform,16);world_.shift.put(buf,shift);
        scale_.put(buf,scale);bias_.put(buf,zero);
        sceGxmSetVertexStream(g,0,dst);
        check(sceGxmDraw(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,base_+1920,6),"overlay draw");
    }
    vita2d_texture_vertex* overlay_vertices()const{
        return reinterpret_cast<vita2d_texture_vertex*>(base_+2048+page_*overlay_bytes);
    }
#ifdef DRIVE_COMPARE
    void reference(bool on){reference_=on;}
#elif defined(DRIVE_PAIR)
    void reference(bool on){
#ifdef DRIVE_SHADER_PAIR
        old_commands_=true;
#else
        old_commands_=on;
#endif
#ifndef DRIVE_COMMAND_PAIR
        full_shaders_=on;
#ifndef DRIVE_SHADER_PAIR
        baseline_=on;
#endif
#endif
    }
    void read_targets(bool first,std::vector<unsigned char>& cube,
                      std::vector<unsigned char>& floor,unsigned interval)const{
        // Called after the paired wait only. The display comparison does
        // not cover every texel read by the car and road shaders.
        auto check_target=[&](const char* name,const vita2d_texture* target,
                              std::vector<unsigned char>& ref){
            if(!target)return;
            const unsigned width=vita2d_texture_get_width(target);
            const unsigned height=faces_&&target==cube_?6*128:vita2d_texture_get_height(target);
            const unsigned stride=vita2d_texture_get_stride(target);
            const auto* pixels=static_cast<const unsigned char*>(vita2d_texture_get_datap(target));
            if(!pixels||!width||!height||stride<width*4)throw std::runtime_error("target readback");
            if(first)ref.resize(width*height*4);
            if(ref.size()!=width*height*4)throw std::runtime_error("target size");
            unsigned changed=0,peak=0,lit=0;
            for(unsigned y=0;y<height;++y){
                const auto* src=pixels+y*stride;
                auto* row=ref.data()+width*y*4;
                if(first){std::memcpy(row,src,width*4);continue;}
                for(unsigned x=0;x<width*4;x+=4){
                    lit+=bool(src[x]||src[x+1]||src[x+2]);
                    unsigned delta=0;
                    for(unsigned k=0;k<4;++k)
                        delta=std::max(delta,unsigned(std::abs(int(row[x+k])-int(src[x+k]))));
                    changed+=delta!=0;
                    peak=std::max(peak,delta);
                }
            }
            if(!first)std::printf("VITA_TARGET %s interval=%u lit=%u changed=%u peak=%u\n",
                                  name,interval,lit,changed,peak);
        };
        check_target("cube",cube_,cube);
        check_target("mirror",reflect_,floor);
    }
#endif
#ifdef DRIVE_WORLD_BATCHES
    void use_streams(const RecordedCommands& c){
        const auto& resources=c.resource_table().resources;
        for(auto i:streams_)data_[i].stream=&resources.at(i);
    }
    unsigned reduced_indices()const{return simplified_;}
    unsigned saved_world()const{return baked_;}
    unsigned saved_car()const{return parts_;}
    unsigned saved_reflections()const{return small_;}
#endif
    unsigned joined()const{return joined_;}
    unsigned instanced()const{return instanced_;}
    unsigned groups()const{return groups_;}
    unsigned skinned()const{
#ifdef NFSU_CROWD_PALETTE
        return skinned_;
#else
        return 0;
#endif
    }
#ifdef DRIVE_BENCH
    struct Samplers {
        unsigned local_car=0,lit=0,wet=0,base=0;
        unsigned planned=0,clipped=0,pose=0,reused=0;
    } samplers;
    unsigned hidden()const{return hidden_;}
    unsigned reflected()const{return reflected_;}
    unsigned merged()const{return merged_;}
#endif
    unsigned quads()const{return quads_;}
    unsigned soft_quads()const{return soft_.quads;}
    unsigned soft_slices()const{return soft_.count;}
#ifdef DRIVE_BENCH
    unsigned saved_indices_=0;
#endif
    unsigned car_draws()const{return car_draws_;}
    unsigned road_draws()const{return road_draws_;}
#ifdef DRIVE_GROUND
    unsigned saved_lamp()const{return unlit_;}
#endif
#ifdef DRIVE_CADENCE
    bool held_road()const{return held_road_;}
#endif
    unsigned capture_draws()const{return capture_draws_;}
#ifdef DRIVE_GXM_TRACE
    GxmTrace trace;
#endif
#ifdef DRIVE_PREP
#ifdef DRIVE_TRACK_LEAD
    void start_track(const RecordedCommands& c) {
        if(!baseline_)prep_.start(c,this,old_commands_?prepare_track<false>:prepare_track<true>);
    }
    void cancel_track(){prep_.close_frame();}
#endif
    TrackPrep::Guard prepare(const RecordedCommands& c,bool race){
        // Snapshot the comparison mode at submission. The producer may
        // still own an unpublished suffix when the next mode is selected.
        if(!baseline_&&race)prep_.start(c,this,old_commands_?prepare_track<false>:prepare_track<true>);
        return {prep_};
    }
private:
    bool may_join(size_t i){
        const auto* next=prep_.get(i);
        return !next||next->joins_previous;
    }
    template<bool plan>
    static void prepare_track(void* ctx,const RecordedCommands& src,TrackPrep::Entry& e,const TrackPrep::Entry* prev){
        auto& r=*static_cast<Renderer*>(ctx);
        const auto& v=e.view;
        const auto& vb=r.data_.at(v.definition.vertex_resource);
        const bool lit=(src.frame.options[2]&16u)&&src.headlight_texture!=kNoHandle;
        const TrackPrep::Entry* prior=nullptr;
        if constexpr(plan){
            if(!prev)std::fill_n(r.projections_,1024,nullptr);
            auto& slot=r.projections_[v.instance%1024];
            if(slot && &slot->view.placement==&v.placement)prior=slot;
            slot=&e;
        }
        if(prior)e.clip=prior->clip;
        else r.matrix(src.frame,v.placement,e.storage);
#ifdef DRIVE_GROUND
        const bool receive=r.light_receiver(v);
        e.receives=receive;
#else
        constexpr bool receive=true;
#endif
        // The specialized main pass never projects headlights onto a
        // non-receiver. Such an entry cannot provide a shared beam test
        // for a later material that uses the same instance.
        if(lit&&(receive||r.full_shaders_)){
            if(prior&&(prior->receives||r.full_shaders_)&&
               prior->view.definition.vertex_resource==v.definition.vertex_resource)
                e.outside=prior->outside;
            else e.outside=r.unlit(src.headlight_frame,v.placement,vb.beam);
        }
#ifdef DRIVE_BATCH
        bool same=false;
#ifndef DRIVE_WORLD_BATCHES
        if constexpr(plan){
            e.part=r.parts_.lookup(src,v);
            same=e.part&&prev&&prev->part==e.part;
        }
#endif
        e.joins_previous=prev && prev->view.submit && vb.track && (!lit||!receive||e.outside) &&
            (same||compatible(prev->view,v));
#else
        (void)prev;
#endif
        if constexpr(plan){
            const auto& h=v.definition;
            const auto& m=v.material;
            const bool wet=m.fallback[3]==7;
            const bool lamp=lit&&receive&&h.pipeline.alpha_test==shader_manifest::CompareOp::always;
            if(v.submit&&vb.track&&!vb.stream&&m.alpha[3]!=4&&
               (wet||(lamp&&(!e.outside||h.texture_resource==kNoHandle||
                     m.alpha[3]!=0||m.fallback[3]==8||m.fallback[3]==9)))){
                const auto& group=r.extent(h,vb);
                e.road_ready=true;
                e.hidden=offscreen(group,e.clip);
                if(lamp&&!e.hidden){
                    if(prior&&prior->projected)std::memcpy(e.beam,prior->beam,sizeof e.beam);
                    else r.matrix(src.headlight_frame,v.placement,e.beam);
                    e.projected=(&group==&vb.beam||!group.outside(e.beam))&&
                        !offscreen<true>(group,e.beam);
                }
            }
        }
    }
public:
#ifdef DRIVE_BENCH
    unsigned prepared()const{return prepared_;}
#if defined(DRIVE_BATCH) && !defined(DRIVE_WORLD_BATCHES)
    void reset_packets(){packet_hits_=packet_parts_=0;}
    void report_packets(unsigned f){
        std::printf("VITA_PACKETS f=%u groups=%u spans=%u\n",f,packet_hits_,packet_parts_);
        reset_packets();
    }
#endif
#endif
#endif
    unsigned start(const RecordedCommands& commands,DrawingPass& drawing,bool blur=false){
#if defined(DRIVE_PREP) && defined(DRIVE_BENCH)
        prepared_=0;
#endif
#ifdef DRIVE_BENCH
        hidden_=merged_=reflected_=0;
        samplers={};
#endif
#ifdef DRIVE_BENCH
        saved_indices_=0;
#endif
        quads_=car_draws_=road_draws_=capture_draws_=0;
        joined_=instanced_=groups_=0;
#ifdef DRIVE_WORLD_BATCHES
        baked_=parts_=small_=simplified_=0;
#endif
#ifdef DRIVE_GROUND
        unlit_=0;
#endif
#ifdef DRIVE_BATCH
        used_=0;
#endif
#ifdef NFSU_CROWD_PALETTE
        skinned_=0;
#endif
        unsigned calls=0;
        page_=(page_+1)%3;
#if defined(DRIVE_BATCH) && !defined(DRIVE_WORLD_BATCHES)
        if(history_)history_->begin(page_);
#endif
        auto* g=vita2d_get_context();
#ifdef DRIVE_WORLD_BATCHES
        // The previous slot can belong to a different command page.
        use_streams(commands);
#endif
        const size_t aliases=commands.texture_alias_count();
        for(size_t i=0;i<aliases;++i){
            const auto a=commands.texture_alias(i);
            if(a.resource>=data_.size()||a.frame>=data_.size())throw std::runtime_error("texture alias");
            data_[a.resource].frame=a.frame;
        }
        VITA_PASS(aliases);
        vita2d_set_clear_color(0xff000000);
        if(faces_&&!commands.frontend_cube_draws.empty()){
            for(unsigned face=0;face<6;++face){
                if(!(commands.cube_face_mask&(1u<<face)))continue;
                check(sceGxmBeginScene(g,0,cube_->gxm_rtgt,nullptr,nullptr,nullptr,
                                      &sides_[face],&cube_->gxm_sfd),"begin cube face");
                try{
                    sceGxmSetViewport(g,64,64,64,-64,0.f,1.f);
                    clear_target(g);
                    capture_draws_+=draw(commands,false,face);
                }catch(...){
                    DrawingPass::restore();
                    sceGxmEndScene(g,nullptr,nullptr);
                    throw;
                }
                check(sceGxmEndScene(g,nullptr,nullptr),"end cube face");
            }
            cube_ready_=true;
            calls+=capture_draws_;
#ifdef DRIVE_FENCES
            fences.close(FenceProbe::capture,capture_draws_);
#endif
        }else if(cube_&&!commands.frontend_cube_draws.empty()){
            drawing.begin(cube_);
            const bool clear=!cube_ready_||commands.cube_face_mask==63;
            if(clear)clear_target(g);
            for(int face=0;face<6;face++){
                if(!(commands.cube_face_mask&(1u<<face)))continue;
                clip(g,face);
                if(!clear)clear_target(g);
                capture_draws_+=draw(commands,false,face);
            }
            clip(g,-1);
            drawing.finish();
            cube_ready_=true;
            calls+=capture_draws_;
#ifdef DRIVE_FENCES
            fences.close(FenceProbe::capture,capture_draws_);
#endif
        }
        VITA_PASS(cube);
#ifdef DRIVE_CADENCE
        const bool wants_road=reflect_&&commands.reflection_draw_count();
        if(!wants_road)have_road_=false;
        held_road_=wants_road&&hold_road(commands);
        if(wants_road&&!held_road_){
#else
        if(reflect_ && commands.reflection_draw_count()){
#endif
            drawing.begin(reflect_);
            clear_target(g);
            const auto count=draw(commands,true);
            calls+=count;
            drawing.finish();
#ifdef DRIVE_FENCES
            fences.close(FenceProbe::road,count);
#endif
        }
        VITA_PASS(mirror);
        calls+=prepare_soft(commands);
        VITA_PASS(particles);
#ifdef DRIVE_PAIR
        capture_aux_work();
#endif
        vita2d_set_clear_color(0xff100904);
        filter_scene_=blur&&speed_.target.gxm_rtgt;
        drawing.begin(filter_scene_?&speed_.target:nullptr);
        vita2d_clear_screen();
        VITA_PASS(begin);
        return calls;
    }
    bool use_speed_filter(const SpeedBlurFrame& blur) const noexcept {
        if(!blur.active()||quality_)return blur.active();
        // Outermost tap of the four-sample Performance filter, in native
        // pixels. Avoid a full scene resolve for subpixel displacement.
        float reach=0;
        for(unsigned k=0;k<4;++k)
            reach=std::max(reach,std::abs(blur.offsets[k])*(k%2?544.f:960.f));
        return reach*15.f*(blur.alpha/255.f)>=.8f;
    }
    bool filtering() const noexcept {return filter_scene_;}
    bool filter_after_actors() const noexcept {return filter_scene_&&!quality_;}
    unsigned resolve_speed(const SpeedBlurFrame& blur,DrawingPass& drawing) {
        if(!filter_scene_)return 0;
        drawing.finish();
        auto* g=vita2d_get_context();
        // PC 40D370, 40D090 x2, 40D6E0. Correct the half-pixel origin
        // independently for every target. Both radial passes use the four
        // UVs generated for each clip corner by the original.
        auto pass=[&](Pixel& program,vita2d_texture* dst,vita2d_texture* src,const float* params){
            if(dst)drawing.begin(dst);
            else {
#ifdef NFSU_VITA_APP
                if(quality_) {
                    auto* depth=drive_display_depth();
                    const auto previous=sceGxmDepthStencilSurfaceGetForceLoadMode(depth);
                    sceGxmDepthStencilSurfaceSetForceLoadMode(depth,SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
                    drawing.begin();
                    sceGxmDepthStencilSurfaceSetForceLoadMode(depth,previous);
                } else drawing.begin();
#endif
            }
            const float w=dst?240.f:480.f,h=dst?136.f:272.f;
            sceGxmSetViewport(g,w,w,h,-h,0.f,1.f);
            sceGxmSetFrontDepthFunc(g,SCE_GXM_DEPTH_FUNC_ALWAYS);
            sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_DISABLED);
            sceGxmSetCullMode(g,SCE_GXM_CULL_NONE);
            sceGxmSetVertexProgram(g,world_.prog);
            sceGxmSetFragmentProgram(g,program.prog[0]);
            sceGxmSetFragmentTexture(g,0,&src->gxm_tex);
            if(!dst&&quality_)sceGxmSetFragmentTexture(g,1,&speed_.half[0]->gxm_tex);
            const float matrix[]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            const float zero[]={0,0,0,0},shift[]={dst?-.5f/480:0,dst?-.5f/272:0,1,1};
            void* buf=nullptr;
            check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"speed vertex");
            world_.wvp.put(buf,matrix,16);world_.shift.put(buf,shift);
            scale_.put(buf,zero);bias_.put(buf,params);
            sceGxmSetVertexStream(g,0,base_+1792);
            check(sceGxmDraw(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,base_+1920,3),"speed resolve");
            if(dst)drawing.finish();
        };
        if(!quality_) {
            // Approximate the combined 1x + 4x displacement and fade.
            // Four samples of the native world, no intermediate images.
            auto offsets=blur.offsets;
            for(float& value:offsets)value*=5.f*(blur.alpha/255.f);
            pass(radial_,nullptr,&speed_.target,offsets.data());
            sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_ENABLED);
            return 1;
        }
        auto far=blur.offsets;
        for(auto& value:far)value*=4;
        const float alpha[]={blur.alpha/255.f,0,0,0};
        pass(reduce_,speed_.half[0],&speed_.target,alpha);
        pass(radial_,speed_.half[1],speed_.half[0],blur.offsets.data());
        pass(radial_,speed_.half[0],speed_.half[1],far.data());
        pass(combine_,nullptr,&speed_.target,alpha);
        sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_ENABLED);
        return 4;
    }
    unsigned draw(const RecordedCommands& commands,bool mirror=false,int face=-1,
                  size_t first=0,size_t last_draw=kNoHandle){
        if(face>=0)return draw_pass<false,true>(commands,face,first,last_draw);
        if(mirror)return draw_pass<true,false>(commands,face,first,last_draw);
        return draw_pass<false,false>(commands,face,first,last_draw);
    }
private:
    // Choose the camera pass once. In particular, the hot scene loop
    // never needs the cube-face or mirror selectors and vice versa.
    template<bool mirror,bool probe>
    unsigned draw_pass(const RecordedCommands& commands,int face,size_t first,size_t last_draw){
        auto* g=vita2d_get_context();
        constexpr bool main=!mirror&&!probe;
        const bool frontend=(commands.frame.options[2]&8u)!=0;
        const auto& frame=probe?commands.frontend_cube_frames[face]:
            mirror&&frontend?commands.frontend_floor_frame:commands.frame;
        const float x=probe?64.f:mirror?0.5f*vita2d_texture_get_width(reflect_):480.f;
        const float y=probe?64.f:mirror?0.5f*vita2d_texture_get_height(reflect_):272.f;
        sceGxmSetViewport(g,x+(probe&&!faces_?(face%3)*128:0),x,y+(probe&&!faces_?(face/3)*128:0),-y,0.f,1.f);
        sceGxmSetFrontDepthFunc(g,SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
        sceGxmSetCullMode(g,SCE_GXM_CULL_NONE);
        int last_z=-1;
        const SceGxmTexture* last_texture[3]{};
        const Vertex* last_v=nullptr;
        SceGxmVertexProgram* last_vertex=nullptr;
        SceGxmFragmentProgram* last_pixel=nullptr;
        unsigned count=0,shadow_count=0,soft_cursor=0;
        if(++serial_==0){for(auto& r:data_)r.copied=0;++serial_;}
        auto bind=[&](int slot,const SceGxmTexture* t){
            if(t!=last_texture[slot]){
                check(sceGxmSetFragmentTexture(g,slot,t),"texture slot");
                last_texture[slot]=t;
            }
        };
#ifdef DRIVE_BATCH
        Pending pending;
#endif
        const shader_manifest::Program* program=nullptr;
        bool sky=false,body_shader=false;
        BodyCache car_cache;
#ifdef NFSU_CROWD_PALETTE
        size_t last_actor=kNoHandle;
        BeamBounds actor_box;
#endif
        const bool stage_body=packed_body_&&!old_commands_&&main&&!frontend&&commands.race_environment;
        // One pass, one camera. Adjacent body parts often use the
        // same vertex buffer and placement, even with different paint.
        const BeamBounds* previous_box=nullptr;
        const DrawInstanceUniform* previous_pose=nullptr;
        alignas(16) float last_clip[16];
        bool hidden=false;
        const bool reflected=!baseline_&&main&&reflect_&&commands.reflection_draw_count();
        const auto draws=probe?commands.frontend_cube_draws.size():
            mirror?commands.reflection_draw_count():std::min(last_draw,commands.draw_count());
        for(size_t i=first;i<draws;i++){
            if(probe){
                const auto view=commands.frontend_cube_draws[i].frontend_sprite_view;
                if(view&&view!=unsigned(face+10))continue;
            }
#ifdef DRIVE_PREP
            const auto* prepared=main?prep_.get(i):nullptr;
#endif
            auto v=[&]() -> RecordedDrawView {
#ifdef DRIVE_BATCH
                if(pending){
                    const auto item=*pending;
                    pending.reset();
                    return item;
                }
#endif
#ifdef DRIVE_PREP
                if(prepared)return prepared->view;
#endif
                if(main)return commands.draw_view(i);
                const auto& draw=probe?commands.frontend_cube_draws[i]:commands.reflection_draw(i);
                return {draw,draw.instance,draw.placement,draw.material,false};
            }();
            VITA_STEP(select);
            if(!v.submit)continue;
            const auto& h=v.definition;
            const auto& m=v.material;
            auto& vb=data_[h.vertex_resource];
            if((vb.stream||m.alpha[3]==5||h.frontend_sprite_view)&&m.alpha[0]<=0.f)continue;
            if(main&&soft_cursor<soft_.count&&soft_.items[soft_cursor].draw==i){
                count+=composite_soft(commands,v,soft_cursor,i);
                VITA_STEP(composite);
                last_pixel=nullptr;last_vertex=nullptr;last_v=nullptr;last_z=-1;
                last_texture[0]=nullptr;
                continue;
            }
            const bool additive=h.pipeline.blend&&h.pipeline.blend_dst==shader_manifest::BlendFactor::one;
            const bool test=h.pipeline.alpha_test!=shader_manifest::CompareOp::always;
            const float threshold=test?(h.pipeline.alpha_ref+.5f)/255.f:0;
            if(baseline_||program!=h.program){
                program=h.program;
                sky=std::strcmp(program->name,"sky_textured")==0;
                body_shader=main&&program->vertex_source&&(std::strcmp(program->vertex_source,"car_shaded.vert.glsl")==0||
                    std::strcmp(program->vertex_source,"frontend_car.vert.glsl")==0);
            }
            const bool shadow=m.alpha[3]==4;
            const bool write=h.pipeline.depth_write&&!sky;
            const bool car=body_shader&&vb.normals;
            // The main track already passed the shared visibility walk.
            // Never apply static bounds to a stream or projected shadow.
            const bool room_view=frontend&&main&&!h.frontend_sprite_view;
            const bool view_test=!baseline_&&(room_view||(!frontend&&commands.race_environment))&&
                !v.track_instance&&!shadow&&!sky&&!vb.stream&&vb.beam.valid;
            if(view_test){
                const auto& box=room_view&&i<room_count_&&room_[i].matches(h)?
                    room_[i].box:probe?extent(h,vb):vb.beam;
                // Bounds belong to the mesh. The transform only depends
                // on the camera and pose, shared across rigid submeshes.
                const bool moved=!previous_pose||(previous_pose!=&v.placement&&
                    std::memcmp(previous_pose->rows,v.placement.rows,sizeof last_clip));
                if(moved){
                    previous_pose=&v.placement;
                    matrix(frame,v.placement,last_clip);
                }
                if(moved||previous_box!=&box){
                    previous_box=&box;
                    hidden=offscreen(box,last_clip);
                }
                if(hidden){
#ifdef DRIVE_BENCH
                    ++hidden_;
#endif
                    VITA_STEP(classify);
                    continue;
                }
            }
#ifdef DRIVE_WORLD_BATCHES
            if(!main&&view_test&&vb.track&&!h.pipeline.blend&&!h.frontend_sprite_kind&&
               (probe||m.fallback[3]==8)&&small_reflection(extent(h,vb),last_clip,probe)){
                ++small_;continue;
            }
#elif defined(DRIVE_BATCH)
            // Only the low-resolution road mirror. Preserve the main scene,
            // light sprites, moving cars, near objects and blended geometry.
            if(mirror&&view_test&&vb.track&&!h.frontend_sprite_kind&&m.fallback[3]==8&&
               !h.pipeline.blend&&small_reflection(extent(h,vb),last_clip,false,9.f))continue;
#endif
            const bool wet=(baseline_?(main&&reflect_&&commands.reflection_draw_count()):reflected)&&
                (m.fallback[3]==7||(frontend&&m.environment_min[3]>.5f&&!car));
            // The showroom never projects race headlights. Use the same
            // reduced wet and local paint shaders as an unlit road.
            const bool specialize=!full_shaders_&&(frontend?main:commands.race_environment);
            bool lamp=main&&!frontend&&v.track_instance&&vb.track&&!sky&&!test&&
                (frame.options[2]&16u)&&commands.headlight_texture!=kNoHandle;
#ifdef DRIVE_GROUND
            if(lamp&&specialize&&!baseline_){
#ifdef DRIVE_PREP
                const bool receiver=prepared?prepared->receives:light_receiver(v);
#else
                const bool receiver=light_receiver(v);
#endif
                if(!receiver){lamp=false;++unlit_;}
            }
#endif
            alignas(16) float beam[16];
            if(lamp){
                // Wet pavement stays on the road shader with its original
                // alpha and reflection. Outside the conservative W interval
                // the spotlight mask vanishes for the entire buffer.
                const bool dry_world=!wet&&h.texture_resource!=kNoHandle&&m.alpha[3]==0&&
                    m.fallback[3]!=8&&m.fallback[3]!=9;
                if((dry_world||(specialize&&wet))&&
#ifdef DRIVE_PREP
                   (prepared?prepared->outside:unlit(commands.headlight_frame,v.placement,vb.beam)))lamp=false;
#else
                   unlit(commands.headlight_frame,v.placement,vb.beam))lamp=false;
#endif
            }
            const bool road=!car&&(wet||lamp);
            const float* projector=beam;
            alignas(16) float road_clip[16];
            bool computed_clip=false;
#ifdef DRIVE_PREP
            // These groups never enter batch(). Consume an entire published
            // decision or use the original scalar path, without waiting.
            if(road&&specialize&&main&&prepared&&prepared->road_ready&&!sky){
#ifdef DRIVE_BENCH
                ++samplers.planned;
#endif
                if(prepared->hidden){
#ifdef DRIVE_BENCH
                    ++samplers.clipped;
#endif
                    VITA_STEP(classify);
                    continue;
                }
                lamp=lamp&&prepared->projected;
                if(lamp)projector=prepared->beam;
            }else
#endif
            {
                // Keep clipping independent of worker scheduling, even at
                // the end of the prefix and on allocation failure.
                if(road&&specialize&&!old_commands_&&main&&v.track_instance&&vb.track&&
                   !vb.stream&&!shadow&&!sky){
                    matrix(frame,v.placement,road_clip);
                    computed_clip=true;
                    if(offscreen(extent(h,vb),road_clip)){
#ifdef DRIVE_BENCH
                        ++samplers.clipped;
#endif
                        VITA_STEP(classify);
                        continue;
                    }
                }
                if(lamp){
                    matrix(commands.headlight_frame,v.placement,beam);
                    if(road&&specialize){
                        // Select the road pipeline before refining the beam.
                        // The world shader would change interpolation.
                        const auto& group=extent(h,vb);
                        if((&group!=&vb.beam&&group.outside(beam))||offscreen<true>(group,beam))lamp=false;
                    }
                }
            }
            const int blend=additive?2:h.pipeline.blend||shadow?1:0;
            VITA_STEP(classify);
            if(int(write)!=last_z){
                sceGxmSetFrontDepthWriteEnable(g,write?SCE_GXM_DEPTH_WRITE_ENABLED:SCE_GXM_DEPTH_WRITE_DISABLED);
                last_z=write;
            }
#ifdef NFSU_CROWD_PALETTE
            if(vb.stream&&vb.stream->skin){
#ifdef DRIVE_COMPARE
                if(reference_){
                    sceGxmSetVertexProgram(g,world_.prog);last_vertex=world_.prog;
                    sceGxmSetFragmentProgram(g,solid_.prog[0]);last_pixel=solid_.prog[0];
                    bind(0,&data_[data_[h.texture_resource].frame].image);
                    draw_reference(g,frame,v,vb);
                    last_v=nullptr;++count;continue;
                }
#endif
                if(!baseline_&&main&&!frontend&&commands.race_environment){
                    if(last_actor!=h.vertex_resource){
                        last_actor=h.vertex_resource;
                        actor_box=actor_bounds_[last_actor].project(*vb.stream->skin);
                    }
                    alignas(16) float clip[16];
                    matrix(frame,v.placement,clip);
                    if(offscreen(actor_box,clip))continue;
                }
                if(last_vertex!=crowd_.prog){sceGxmSetVertexProgram(g,crowd_.prog);last_vertex=crowd_.prog;}
                if(last_pixel!=solid_.prog[0]){sceGxmSetFragmentProgram(g,solid_.prog[0]);last_pixel=solid_.prog[0];}
                bind(0,&data_[data_[h.texture_resource].frame].image);
                draw_crowd(g,frame,v,vb);
                VITA_STEP(skin);
                last_v=nullptr;++count;continue;
            }
#endif
            auto& vs=car?body_:road?road_:world_;
            const bool atlas=car&&(!specialize||(cube_ready_&&uses_environment(m.surface)));
            auto& paint=atlas?paint_[test]:local_[test];
            auto& surface=
#ifdef DRIVE_LIGHT_CONE
                          (specialize&&!quality_&&lamp&&!test)?(wet?cone_wet_:cone_dry_):
#endif
                          (!specialize||(wet&&lamp))?surface_[test]:
                          wet?wet_only_[test]:lamp?lit_only_:base_only_;
            Pixel& ps=car?static_cast<Pixel&>(paint):road?static_cast<Pixel&>(surface):
#ifdef DRIVE_MSAA
                !main?(test?aux_mask_:aux_solid_):
#endif
                test?mask_:solid_;
#ifdef DRIVE_BATCH
            // The repeated vertex shader matches the masked cube path
            // in paired captures. Keep solid cube surfaces on the scalar
            // path: batching those changed RGB at reflection edges.
            if((mirror||(probe&&test))&&!baseline_&&pool_&&!frontend&&commands.race_environment&&vb.track&&!sky&&
               h.texture_resource!=kNoHandle){
                if(last_pixel!=ps.prog[blend]){sceGxmSetFragmentProgram(g,ps.prog[blend]);last_pixel=ps.prog[blend];}
                bind(0,&data_[data_[h.texture_resource].frame].image);
                const unsigned run=reflect_run(g,commands,frame,v,i,draws,probe,last_vertex,last_v);
                VITA_STEP(batch);
                if(run>1){i+=run-1;++count;continue;}
            }
#ifdef DRIVE_WORLD_BATCHES
            Range merged;
            if(main&&pool_&&!frontend&&!baseline_&&commands.race_environment&&!sky&&!shadow){
                if(car&&!v.track_instance)merged=collect_body(commands,v,i,draws);
                else if(v.track_instance&&vb.track)merged=collect_city(commands,v,i,draws,lamp,road);
            }
            if(!merged.draws)
#endif
            if(main&&pool_&&!frontend&&v.track_instance&&vb.track&&!road&&!sky
#ifdef DRIVE_PREP
               &&(old_commands_||may_join(i+1))
#endif
#ifdef DRIVE_COMPARE
               &&!reference_
#endif
            ){
                if(last_pixel!=ps.prog[blend]){sceGxmSetFragmentProgram(g,ps.prog[blend]);last_pixel=ps.prog[blend];}
                if(h.texture_resource!=kNoHandle)bind(0,&data_[data_[h.texture_resource].frame].image);
                const unsigned run=batch(g,commands,i,draws,v,last_vertex,last_v,pending);
                VITA_STEP(batch);
                if(run>1){i+=run-1;++count;continue;}
            }
#endif
#ifdef DRIVE_BATCH
            if(car&&view_test&&stage_body&&wheels_&&!vb.stream&&!v.track_instance&&
               !h.pipeline.blend&&h.pipeline.depth_write&&!h.vehicle_window_layer&&
               !h.frontend_sprite_view&&!shadow&&i+1<draws
#ifdef DRIVE_WORLD_BATCHES
               &&!merged.draws
#endif
            ){
                const DrawInstanceUniform* copies[4];
                const unsigned n=body_run(commands,v,i,draws,copies,pending);
                if(n>1){
                    auto& paint_run=atlas?wheels_->paint[test]:wheels_->local[test];
                    if(last_vertex!=wheels_->vertex.prog){sceGxmSetVertexProgram(g,wheels_->vertex.prog);last_vertex=wheels_->vertex.prog;}
                    if(last_pixel!=paint_run.prog[0]){sceGxmSetFragmentProgram(g,paint_run.prog[0]);last_pixel=paint_run.prog[0];}
                    bind(0,h.texture_resource==kNoHandle?&white_:&data_[data_[h.texture_resource].frame].image);
                    if(atlas)bind(1,faces_?&environment_:cube_ready_?&cube_->gxm_tex:&white_);
                    draw_copies(g,commands,v,copies,n,threshold,paint_run,atlas,last_clip,car_cache);
                    instanced_+=n-1;++groups_;
#ifdef DRIVE_BENCH
                    if(!atlas)++samplers.local_car;
#endif
                    ++car_draws_;++count;i+=n-1;last_v=nullptr;
                    VITA_STEP(body);
                    continue;
                }
            }
#endif
            if(last_vertex!=vs.prog){sceGxmSetVertexProgram(g,vs.prog);last_vertex=vs.prog;}
            if(last_pixel!=ps.prog[blend]){sceGxmSetFragmentProgram(g,ps.prog[blend]);last_pixel=ps.prog[blend];}
            bind(0,h.texture_resource==kNoHandle?&white_:&data_[data_[h.texture_resource].frame].image);
            VITA_STEP(bind);
            auto* verts=reinterpret_cast<Vertex*>(static_cast<unsigned char*>(vb.gpu)+page_*vb.stream_stride)+h.first_vertex;
#ifdef DRIVE_WORLD_BATCHES
            if(merged.draws)verts=(car?body_vertices_:city_vertices_)+merged.origin;
#endif
            const MeshVertex* live=nullptr;
            // An explicit live count denotes a quad stream. Crowd poses and
            // projected silhouettes instead own arbitrary indexed meshes.
            if(vb.stream && !vb.stream->streamed_elements){
                const auto& src=*vb.stream;
                if(h.first_vertex>src.elements||h.vertex_count>src.elements-h.first_vertex)
                    throw std::runtime_error("mesh stream range "+h.name);
                if(vb.copied!=serial_){
                    const auto* from=reinterpret_cast<const MeshVertex*>(src.data);
                    auto* to=verts-h.first_vertex;
                    for(size_t k=0;k<src.elements;++k){
                        const auto& t=from[k];to[k]={t.px,t.pz,t.py,t.u,t.v,{}};std::memcpy(to[k].color,t.color,4);
                    }
                    vb.copied=serial_;
                }
            }else if(vb.stream){
                const size_t used=*vb.stream->streamed_elements;
                if(used>vb.stream->elements||h.index_count%6||h.first_index%6||h.first_vertex!=0
                    ||4*((size_t(h.first_index)+h.index_count)/6)>used)
                    throw std::runtime_error("stream range "+h.name);
                live=reinterpret_cast<const MeshVertex*>(vb.stream->data);
                quads_+=h.index_count/6;
                // Stream only the selected quad span. Consecutive batches share one page.
                for(size_t j=(h.first_index/6)*4;j<(h.first_index+h.index_count)/6*4;j++){
                    const auto& t=live[j];
                    verts[j]={t.px,t.pz,t.py,t.u,t.v,{}};std::memcpy(verts[j].color,t.color,4);
                }
            }
            DrawInstanceUniform pose;
            // FE meshes already carry their floor height and four raised
            // inner samples. Only the projected race shader supplies taps.
            const bool projected=shadow&&std::strcmp(program->name,"car_shadow_textured")==0;
            if(projected){
                // Substitute the common terrain heights at the sixteen shadow taps.
                pose=v.placement;
                const float* rows[]={v.material.fallback,v.material.environment_min,
                    v.material.environment_range,v.material.environment_color};
                // Each queued draw retains its own terrain projection until
                // the display slot is available again, including traffic.
                if(shadow_count>=shadow_slots||h.vertex_count!=16)
                    throw std::runtime_error("shadow grid capacity");
                auto* output=reinterpret_cast<Vertex*>(base_+shadow_base+
                    (page_*shadow_slots+shadow_count++)*shadow_stride);
                for(unsigned j=0;j<16;j++){
                    Vertex t=verts[j];
                    t.z=rows[j/4][j%4];
                    output[j]=t;
                }
                pose.rows[2]=pose.rows[6]=pose.rows[8]=pose.rows[9]=pose.rows[14]=0;
                pose.rows[10]=1;
                verts=output;
            }
            if(last_v!=verts){sceGxmSetVertexStream(g,0,verts);last_v=verts;}
            VITA_STEP(stream);
            alignas(16) float mat[16];
#ifdef DRIVE_WORLD_BATCHES
            if(merged.draws&&!car){
                const DrawInstanceUniform world{};
                matrix(frame,world,mat);
                if(lamp){matrix(commands.headlight_frame,world,beam);projector=beam;}
            }else
#endif
#ifdef DRIVE_PREP
            if(prepared&&!shadow){
                std::memcpy(mat,prepared->clip,sizeof mat);
#ifdef DRIVE_BENCH
                ++prepared_;
                if(prepared->clip!=prepared->storage)++samplers.reused;
#endif
            }else
#endif
            if(computed_clip)std::memcpy(mat,road_clip,sizeof mat);
            else if(view_test)std::memcpy(mat,last_clip,sizeof mat);
            else matrix(frame,projected?pose:v.placement,mat);
            if(sky)for(int j=0;j<4;j++)mat[j*4+2]=mat[j*4+3]*.999999f;
            void* buf=nullptr;
            check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"vertex uniforms");
            if(car){
#ifdef DRIVE_WORLD_BATCHES
                if(merged.draws)sceGxmSetVertexStream(g,1,body_normals_+merged.origin);
                else
#endif
                sceGxmSetVertexStream(g,1,vb.normals+h.first_vertex);
                if(atlas)bind(1,faces_?&environment_:cube_ready_?&cube_->gxm_tex:&white_);
                car_uniforms(g,buf,commands,v,threshold,paint,atlas,mat,car_cache,stage_body&&!shadow);++car_draws_;
#ifdef DRIVE_BENCH
                if(!atlas)++samplers.local_car;
#endif
            }else{
                vs.wvp.put(buf,mat,16);
                float uv[4];transform_uv(frame,m,uv);vs.shift.put(buf,uv);
                if(road){
                    if(wet||!specialize)bind(1,wet?&reflect_->gxm_tex:&white_);
                    if(lamp||!specialize)
                        bind(2,lamp?&data_.at(commands.headlight_texture).image:&white_);
#ifdef DRIVE_BENCH
                    if(specialize){
                        if(!lamp&&!wet)++samplers.base;
                        else if(!wet)++samplers.lit;
                        else if(!lamp)++samplers.wet;
                    }
#endif
                    if(!lamp)std::fill_n(beam,16,0.f);
                    beam_.put(buf,projector,16);
                    float flags[]={float(wet),float(lamp),m.alpha[0],threshold};
                    surface.flags.put(fragment(g),flags);
                    ++road_draws_;
                }else{
                    // Track materials 6 and 7 use twice the baked vertex color
                    // in the car environment, just as on the direct path.
                    // Room probes and unlit track materials stay texture-only.
                    const bool lit_capture=probe&&!frontend&&commands.race_environment&&
                        (m.fallback[3]==6||m.fallback[3]==7);
                    world_uniforms(buf,v,vb,sky,probe&&!lit_capture,frontend&&main&&!h.frontend_sprite_view);
                    if(test){
                        cut_.put(fragment(g),&threshold,1);
                    }
                }
            }
            if(car){VITA_STEP(body);}else{VITA_STEP(uniforms);}
            auto* indices=static_cast<unsigned short*>(data_[h.index_resource].gpu)+h.first_index;
            unsigned indices_used=h.index_count;
#ifdef DRIVE_BATCH
#ifdef DRIVE_WORLD_BATCHES
            if(!main&&!frontend&&!sky&&vb.track&&(probe||mirror)&&pool_&&!baseline_)
                mirror_lod(h,vb,indices,indices_used,1);
            if(merged.draws){
                indices=merged.indices;indices_used=merged.count;
                i+=merged.draws-1;
            }else
#endif
            if(!baseline_&&car&&!frontend&&commands.race_environment&&!vb.stream&&
               !v.track_instance&&!shadow&&!h.frontend_sprite_view&&indices_used%3==0){
                // Same streams, triangle list, shader inputs and consecutive
                // indices. Keep exact primitive order even for blended glass.
                while(i+1<draws){
                    // Reuse the failed instance lookahead. Its view is
                    // valid until the end of this immutable submission.
                    const auto next=pending?*pending:commands.draw_view(i+1);
                    pending.reset();
                    const auto& b=next.definition;
                    const auto& p=b.pipeline;
                    if(!next.submit||next.track_instance||b.frontend_sprite_view||
                       b.vertex_resource!=h.vertex_resource||b.index_resource!=h.index_resource||
                       b.first_vertex!=h.first_vertex||b.first_index!=h.first_index+indices_used||
                       !b.index_count||b.index_count%3||b.index_count>65535||indices_used>65535-b.index_count||
                       b.program!=program||b.texture_resource!=h.texture_resource||
                       b.race_light_slot!=h.race_light_slot||p.blend!=h.pipeline.blend||
                       p.blend_dst!=h.pipeline.blend_dst||p.depth_write!=h.pipeline.depth_write||
                       p.alpha_test!=h.pipeline.alpha_test||p.alpha_ref!=h.pipeline.alpha_ref||
                       next.material.alpha[3]!=m.alpha[3]||
                       std::memcmp(v.placement.rows,next.placement.rows,sizeof mat)||
                       std::memcmp(&m.surface,&next.material.surface,sizeof m.surface)){
                        pending.emplace(next);
                        break;
                    }
                    indices_used+=b.index_count;
                    ++i;
#ifdef DRIVE_BENCH
                    ++merged_;
#endif
                }
                VITA_STEP(batch);
            }
#endif
            check(sceGxmDraw(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,indices,indices_used),"scene draw");
            VITA_STEP(draw);
            ++count;
        }
        sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_ENABLED);
        sceGxmSetFrontDepthFunc(g,SCE_GXM_DEPTH_FUNC_ALWAYS);
        return count;
    }
};
}
