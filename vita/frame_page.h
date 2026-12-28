#pragma once
#include "nfsu/draw_commands.h"
#include "nfsu/crowd_stream.h"
#include "beam_bounds.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace nfsu {
// Two owners, one outstanding presentation. The producer keeps the live
// RaceGpuScene. The renderer only borrows immutable track definitions and
// static asset bytes after this snapshot. Keep the dynamic draw numbering
// intact: the low resolution particle pass uses slots relative to the track.
class VitaFramePage final : private PreparedCommandSource {
    struct Actor { RecordedDraw draw; bool active; };
    struct Stream {
        size_t index=0,used=0;
        std::vector<MeshVertex> vertices;
#ifdef NFSU_CROWD_PALETTE
        CrowdSkinStream skin{};
        std::vector<std::array<float,16>> bones;
#endif
    };
    size_t prefix_=0;
    std::vector<Actor> actors_;
    std::vector<unsigned> order_;
    // Distinct opaque materials can share a depth. A moving part may
    // cross only those whose local volumes are strictly disjoint.
    struct Part {
        size_t vb=kNoHandle,ib=kNoHandle;
        unsigned base=0,first=0,count=0;
        drive::BeamBounds box;
    };
    std::vector<Part> parts_;
    const drive::BeamBounds& part(unsigned id){
        const auto& h=actors_[id].draw;
        auto& p=parts_[id];
        if(p.vb==h.vertex_resource&&p.ib==h.index_resource&&p.base==h.first_vertex&&
           p.first==h.first_index&&p.count==h.index_count)return p.box;
        p={h.vertex_resource,h.index_resource,h.first_vertex,h.first_index,h.index_count,{}};
        if(p.vb>=table_.resources.size()||p.ib>=table_.resources.size())return p.box;
        const auto& vb=table_.resources[p.vb];
        const auto& ib=table_.resources[p.ib];
        if(!vb.data||!ib.data||vb.streamed_vertices||ib.streamed_vertices||
           vb.element_bytes!=sizeof(MeshVertex)||ib.element_bytes!=sizeof(unsigned short)||
           p.first>ib.elements||p.count>ib.elements-p.first||p.base>=vb.elements)return p.box;
        const auto* v=reinterpret_cast<const MeshVertex*>(vb.data)+p.base;
        const auto* ix=reinterpret_cast<const unsigned short*>(ib.data)+p.first;
        for(unsigned i=0;i<p.count;++i){
            if(ix[i]>=vb.elements-p.base){p.box.valid=false;break;}
            const auto& a=v[ix[i]];
            p.box.add(a.px,a.pz,a.py,i==0);
        }
        return p.box;
    }
    bool separate(unsigned a,unsigned b){
        const auto& x=part(a);
        const auto& y=part(b);
        if(x.valid&&y.valid)
            for(unsigned k=0;k<3;++k)
                if(x.high[k]+.01f<y.low[k]||y.high[k]+.01f<x.low[k])return true;
        return false;
    }
    std::vector<unsigned char> needed_;
    // Reorder only opaque body segments within one rigid pose. Never
    // cross glass, decals, lamps, particle slots or a change of light rig.
    bool body(const RecordedDraw& h)const{
        if(!h.program||!h.program->vertex_source||!h.pipeline.depth_write||h.pipeline.blend||
           h.vehicle_window_layer||h.window_slot>=0||h.frontend_sprite_view||h.material.alpha[3]!=0||
           h.vertex_resource>=table_.resources.size()||table_.resources[h.vertex_resource].streamed_vertices)
            return false;
        return std::strcmp(h.program->vertex_source,"car_shaded.vert.glsl")==0;
    }
    void group_bodies(){
        order_.resize(active_);
        if(parts_.size()<active_)parts_.resize(active_);
        for(unsigned i=0;i<active_;++i)order_[i]=i;
        for(unsigned i=0;i<active_;){
            const auto& a=actors_[i].draw;
            if(!actors_[i].active||!body(a)){++i;continue;}
            unsigned end=i+1;
            for(;end<active_;++end){
                const auto& b=actors_[end].draw;
                if(!actors_[end].active||!body(b)||a.program!=b.program||
                   a.race_light_slot!=b.race_light_slot||a.pipeline.depth_test!=b.pipeline.depth_test||
                   a.pipeline.alpha_test!=b.pipeline.alpha_test||a.pipeline.color_write!=b.pipeline.color_write||
                   std::memcmp(a.placement.rows,b.placement.rows,sizeof a.placement.rows))break;
            }
            // Extend a material run only when the move can actually
            // remove a binding. No global sort by texture ID.
            for(unsigned j=i+2;j<end;++j){
                const auto texture=actors_[j].draw.texture_resource;
                unsigned k=j;
                while(k>i&&actors_[order_[k-1]].draw.texture_resource!=texture){
                    if(!separate(j,order_[k-1]))break;
                    --k;
                }
                if(k==i||k==j||actors_[order_[k-1]].draw.texture_resource!=texture)continue;
                std::move_backward(order_.begin()+k,order_.begin()+j,order_.begin()+j+1);
                order_[k]=j;
            }
            i=end;
        }
    }
    std::vector<Stream> streams_;
    UploadTable table_;
    const PreparedCommandSource* owner_=nullptr;
    size_t active_=0,reflected_=0;
    std::uint64_t generation_=0;
    RecordedCommands frozen_;

    const UploadTable& resource_table() const override {return table_;}
    std::uint64_t command_generation() const override {return generation_;}
    // Keep the original logical offsets for soft slices. This is a
    // tail page: the producer can recycle the complete track, mirror,
    // cube and alias lists after their GXM commands have been recorded.
    size_t static_track_draw_count()const override{return prefix_;}
    size_t static_track_instance_count()const override{return 0;}
    const DrawInstanceUniform& static_track_instance(size_t)const override{throw std::logic_error("actor page");}
    size_t static_track_definition_count()const override{return 0;}
    const RecordedDraw& static_track_definition(size_t)const override{throw std::logic_error("actor page");}
    size_t selected_draw_count()const override{return prefix_+active_;}
    size_t reflection_draw_count()const override{return reflected_;}
    const RecordedDraw& reflection_draw(size_t)const override{throw std::logic_error("actor page");}
    RecordedDrawView selected_draw(size_t i)const override{
        if(i<prefix_||i-prefix_>=active_)throw std::out_of_range("Vita actor slot");
        const auto& a=actors_[order_[i-prefix_]];
        return {a.draw,a.draw.instance,a.draw.placement,a.draw.material,false,a.active};
    }
    // Stable resource handles index the same resident upload table.
    static void copy(RecordedDraw& b,const RecordedDraw& a) {
        b.window_slot=a.window_slot;b.race_light_slot=a.race_light_slot;
        b.frontend_sprite_kind=a.frontend_sprite_kind;b.frontend_sprite_view=a.frontend_sprite_view;
        b.vehicle_window_layer=a.vehicle_window_layer;
        b.group=a.group;b.mesh=a.mesh;b.instance=a.instance;
        b.vertex_resource=a.vertex_resource;b.index_resource=a.index_resource;
        b.texture_resource=a.texture_resource;b.first_vertex=a.first_vertex;b.vertex_count=a.vertex_count;
        b.first_index=a.first_index;b.index_count=a.index_count;
        b.program=a.program;b.pipeline=a.pipeline;b.placement=a.placement;b.material=a.material;
    }
    void stream_data(const UploadTable& live){
        for(auto& s:streams_){
            if(!needed_[s.index])continue;
            const auto& src=live.resources.at(s.index);
            auto& dst=table_.resources[s.index];
#ifdef NFSU_CROWD_PALETTE
            if(src.skin){
                s.skin=*src.skin;
                s.bones.assign(s.skin.matrices,s.skin.matrices+s.skin.bone_count);
                s.skin.matrices=s.bones.data();dst.skin=&s.skin;
                continue;
            }
#endif
            s.used=src.streamed_elements?*src.streamed_elements:src.elements;
            if(s.used>src.elements||src.element_bytes!=sizeof(MeshVertex))
                throw std::runtime_error("Vita page stream capacity");
            if(s.vertices.size()<s.used)s.vertices.resize(s.used);
            if(s.used)std::memcpy(s.vertices.data(),src.data,s.used*sizeof(MeshVertex));
            dst.data=reinterpret_cast<const unsigned char*>(s.vertices.data());
            dst.streamed_elements=src.streamed_elements?&s.used:nullptr;
        }
    }
public:
    VitaFramePage()=default;
    VitaFramePage(const VitaFramePage&)=delete;
    const RecordedCommands& capture(const RecordedCommands& c){
        const auto* src=c.package_identity();
        if(!src||!c.generation_valid())throw std::runtime_error("Vita page expired input");
        const auto& live=src->resource_table();
        const bool reset=owner_!=src||table_.resources.size()!=live.resources.size();
        if(reset){
            streams_.clear();parts_.clear();table_=live;
            for(size_t i=0;i<live.resources.size();i++){
                if(live.resources[i].streamed_vertices)streams_.emplace_back().index=i;
            }
            needed_.resize(live.resources.size());
            owner_=src;
        }
        std::fill(needed_.begin(),needed_.end(),0);
        const auto need=[&](const RecordedDraw& h){
            if(h.vertex_resource<needed_.size())needed_[h.vertex_resource]=1;
        };
        auto& f=frozen_;
        f.frame=c.frame;f.headlight_frame=c.headlight_frame;f.headlight_texture=c.headlight_texture;
        f.race_environment=c.race_environment;f.cube_face_mask=c.cube_face_mask;
        f.frontend_floor_frame=c.frontend_floor_frame;f.frontend_light=c.frontend_light;
        f.actor_lights=c.actor_lights;f.frontend_light_enabled=c.frontend_light_enabled;
        f.frontend_car_only=c.frontend_car_only;f.frontend_cube_frames=c.frontend_cube_frames;
        f.width=c.width;f.height=c.height;
        std::memcpy(f.clear_color,c.clear_color,sizeof f.clear_color);
        prefix_=src->static_track_draw_count();
        const size_t total=src->selected_draw_count();
        if(prefix_>total)throw std::out_of_range("Vita track prefix");
        active_=total-prefix_;
        if(actors_.size()<active_)actors_.resize(active_);
        for(size_t i=0;i<active_;i++){
            const auto v=src->selected_draw(prefix_+i);
            auto& a=actors_[i];a.active=v.submit;
            if(!a.active){
                // Soft atlas slots consult the vertex resource even if hidden.
                a.draw.vertex_resource=v.definition.vertex_resource;
                a.draw.index_count=0;
                continue;
            }
            need(v.definition);
            copy(a.draw,v.definition);
            // Particle names select the soft compositing path.
            if(a.draw.name!=v.definition.name)a.draw.name=v.definition.name;
            a.draw.instance=v.instance;
        }
        group_bodies();
        reflected_=src->reflection_draw_count();
        stream_data(live);
        f.source_=this;f.generation_=++generation_;
        return f;
    }
};
}
