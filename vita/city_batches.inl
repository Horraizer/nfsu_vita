// Private implementation of Renderer. Static placements use a bounded
// world vertex pool. The common visibility list still decides which spans
// are emitted and in what order, including reverse tracks and shortcuts.
void mirror_lod(const RecordedDraw& h,const Resource& vb,unsigned short*& indices,
                unsigned& count,unsigned instances){
    // Face selectors 10..15 identify cube views, not UI sprites.
    if(h.group>=group_count_||h.frontend_sprite_kind||h.material.alpha[3]!=0||
       h.pipeline.alpha_test!=shader_manifest::CompareOp::always||
       &extent(h,vb)==&vb.beam)return;
    const auto& mesh=groups_bounds_[h.group].mirror;
    if(!mesh.count||mesh.count>2*(index_capacity-used_))return;
    indices=reinterpret_cast<unsigned short*>(joined_indices_+page_*index_capacity+used_);
    std::memcpy(indices,mirror_indices_.data()+mesh.first,mesh.count*sizeof(*indices));
    used_+=(mesh.count+1)/2;
    simplified_+=(count-mesh.count)*instances;
    count=mesh.count;
}
struct CitySpan {
    size_t resource=kNoHandle;
    unsigned first=0;
};
std::vector<CitySpan> city_;
Vertex* city_vertices_=nullptr;
SceUID city_uid_=-1;
Vertex* body_vertices_=nullptr;
Normal* body_normals_=nullptr;
unsigned baked_=0,parts_=0,small_=0;
void prepare_city(const RecordedCommands& c){
    const auto& resources=c.resource_table().resources;
    const auto* source=c.package_identity();
    std::vector<size_t> buffers;
    for(size_t i=0;i<c.static_track_definition_count();++i){
        const auto& h=c.static_track_definition(i);
        if(h.mesh>=resources.size()||!h.pipeline.depth_write||h.pipeline.blend||
           h.texture_resource==kNoHandle||!data_[h.vertex_resource].track)continue;
        if(h.mesh>=buffers.size())buffers.resize(h.mesh+1,kNoHandle);
        buffers[h.mesh]=h.vertex_resource;
    }
    // Lay out the entire static opaque track first. A second pass
    // can still place complete spans if contiguous graphics memory is
    // scarce. Unplaced instances keep the pooled local geometry path.
    city_.resize(c.static_track_instance_count());
    const auto plan=[&](size_t capacity){
        unsigned points=0;
        for(size_t i=0;i<city_.size();++i){
            city_[i]={};
            const size_t mesh=source->track_mesh(i);
            if(mesh>=buffers.size()||buffers[mesh]==kNoHandle||c.movable_track_instance(i))continue;
            const size_t id=buffers[mesh];
            const auto count=resources[id].elements;
            if(!count||count>capacity-points)continue;
            city_[i]={id,points};
            points+=count;
        }
        return points;
    };
    const unsigned wanted=plan(~0u/sizeof(Vertex));
    if(!wanted)return;
    unsigned points=wanted;
    size_t bytes=0;
    const auto reserve=[&](size_t budget,auto type){
        if(points>budget/sizeof(Vertex))points=plan(budget/sizeof(Vertex));
        if(!points)return false;
        bytes=align(points*sizeof(Vertex),256*1024);
        city_uid_=sceKernelAllocMemBlock("DriveCity",type,bytes,nullptr);
        void* block=nullptr;
        if(city_uid_<0||sceKernelGetMemBlockBase(city_uid_,&block)<0||
           sceGxmMapMemory(block,bytes,SCE_GXM_MEMORY_ATTRIB_READ)<0){
            if(city_uid_>=0)sceKernelFreeMemBlock(city_uid_);
            city_uid_=-1;
            return false;
        }
        bytes_+=bytes;
        city_vertices_=static_cast<Vertex*>(block);
        return true;
    };
    constexpr unsigned mib=1024*1024;
    if(!reserve(32*mib,SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW)&&
       !reserve(32*mib,SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE)&&
       !reserve(4*mib,SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW)){
        city_.clear();return;
    }
    for(size_t i=0;i<city_.size();++i){
        const auto& span=city_[i];
        if(span.resource==kNoHandle)continue;
        const auto* m=c.static_track_instance(i).rows;
        const auto& resource=resources[span.resource];
        const auto* in=reinterpret_cast<const TrackVertex*>(resource.data);
        auto* dst=city_vertices_+span.first;
        for(size_t j=0;j<resource.elements;++j){
            const auto& t=in[j];
            const auto coord=[&](unsigned k){
                return t.px*m[k]+t.pz*m[k+4]+t.py*m[k+8]+m[k+12];
            };
            dst[j]={coord(0),coord(1),coord(2),t.u,t.v,
                {t.color[2],t.color[1],t.color[0],t.color[3]}};
        }
    }
#ifdef DRIVE_BENCH
    std::printf("VITA_CITY vertices=%u bytes=%u wanted=%u\n",points,unsigned(bytes),wanted);
#endif
}
static bool same_pass(const RecordedDraw& a,const RecordedDraw& b){
    const auto& x=a.pipeline;
    const auto& y=b.pipeline;
    return a.program==b.program&&a.texture_resource==b.texture_resource&&
        x.alpha_test==y.alpha_test&&x.alpha_ref==y.alpha_ref&&x.depth_test==y.depth_test&&
        x.cull==y.cull&&x.depth_write==y.depth_write&&x.blend==y.blend&&x.blend_dst==y.blend_dst&&
        x.blend_src==y.blend_src&&x.blend_op==y.blend_op&&x.color_write==y.color_write;
}
bool baked(const RecordedDrawView& v)const{
    return v.track_instance&&v.submit&&v.instance<city_.size()&&
        city_[v.instance].resource==v.definition.vertex_resource&&
        v.material.alpha[3]==0&&v.material.fallback[3]!=8&&v.material.fallback[3]!=9;
}
struct Range {
    unsigned short* indices=nullptr;
    unsigned count=0,draws=0,origin=0;
};
// Ordinary vertex programs fetch 16-bit indices. Slide both streams by
// the same origin, and split at a 64K boundary instead of wrapping.
static bool fits(const RecordedDraw& h,unsigned base,unsigned origin){
    const unsigned start=base+h.first_vertex;
    return start>=origin&&start-origin<65536&&h.vertex_count<=65536-(start-origin);
}
void append_span(Range& range,const RecordedDraw& h,unsigned base){
    if(!range.indices)range.indices=reinterpret_cast<unsigned short*>(joined_indices_+page_*index_capacity+used_);
    const auto* from=data_[h.index_resource].local_indices+h.first_index;
    auto* dst=range.indices+range.count;
    const auto offset=base+h.first_vertex-range.origin;
    const auto add=vdupq_n_u16(offset);
    unsigned j=0;
    for(;j+8<=h.index_count;j+=8)vst1q_u16(dst+j,vaddq_u16(add,vld1q_u16(from+j)));
    for(;j<h.index_count;++j)dst[j]=offset+from[j];
    range.count+=h.index_count;
    ++range.draws;
}
Range collect_city(const RecordedCommands& c,const RecordedDrawView& v,size_t at,size_t end,bool lamp,bool road=false){
    Range run;
    const auto& h=v.definition;
    if(!city_vertices_||!h.pipeline.depth_write||h.pipeline.blend||!baked(v)||
       h.texture_resource==kNoHandle||h.index_count>index_capacity-used_)return run;
    const auto first=city_[v.instance].first;
    run.origin=first>16384?first-16384:0;
    if(!fits(h,first,run.origin))return {};
    const bool check_light=(c.frame.options[2]&16u)&&c.headlight_texture!=kNoHandle&&
        h.pipeline.alpha_test==shader_manifest::CompareOp::always;
    const auto& m=v.material;
    unsigned room=std::min(65532u,index_capacity-used_);
    if(h.index_count>=room)return run;
    room-=h.index_count;
    for(size_t i=at+1;i<end&&i-at<64;++i){
#ifdef DRIVE_PREP
        const auto* cached=prep_.get(i);
        const auto next=cached?cached->view:c.draw_view(i);
#else
        const auto next=c.draw_view(i);
#endif
        const auto& b=next.definition;
        // Let the hardware repeat the original index list when the
        // same rigid geometry is placed many times. Keep mixed spans
        // and road lighting on the baked path.
        if(i==at+1&&(&h==&b)&&!road&&!lamp&&ordinary(v)){
#ifdef DRIVE_PREP
            if(cached){
                if(cached->joins_previous)return {};
            }else
#endif
            if(compatible(v,next)){
                const bool lit=(c.frame.options[2]&16u)&&c.headlight_texture!=kNoHandle;
                if(!lit||!light_receiver(next)||
                   unlit(c.headlight_frame,next.placement,data_[b.vertex_resource].beam))return {};
            }
        }
        if(!baked(next)||!fits(b,city_[next.instance].first,run.origin)||b.index_count>room||!same_pass(h,b)||
           m.fallback[3]!=next.material.fallback[3]||m.alpha[0]!=next.material.alpha[0]||
           std::memcmp(m.uv_animation,next.material.uv_animation,sizeof m.uv_animation))break;
        // Keep the local projector on the entire lit run. Never merge an
        // unlit first surface with one that might require a light.
        if(check_light&&lamp!=light_receiver(next))break;
        if(!run.draws)append_span(run,h,city_[v.instance].first);
        append_span(run,b,city_[next.instance].first);
        room-=b.index_count;
    }
    if(run.draws){
        used_+=(run.count+1)/2;
        baked_+=run.draws-1;
    }
    return run;
}
Range collect_body(const RecordedCommands& c,const RecordedDrawView& v,size_t at,size_t end){
    Range run;
    const auto& h=v.definition;
    if(!body_vertices_||h.vehicle_window_layer||h.pipeline.blend||!h.pipeline.depth_write||
       h.frontend_sprite_view||v.material.alpha[3]==4||h.index_count>index_capacity-used_)return run;
    const auto& vb=data_[h.vertex_resource];
    if(!vb.normals||vb.stream)return run;
    run.origin=vb.start>16384?vb.start-16384:0;
    if(!fits(h,vb.start,run.origin))return {};
    unsigned room=std::min(65532u,index_capacity-used_);
    if(h.index_count>=room)return run;
    room-=h.index_count;
    for(size_t i=at+1;i<end&&i-at<32;++i){
        const auto next=c.draw_view(i);
        const auto& b=next.definition;
        if(!next.submit||next.track_instance||b.vehicle_window_layer||b.frontend_sprite_view||
           b.index_count>room||!same_pass(h,b)||b.race_light_slot!=h.race_light_slot||
           next.material.alpha[3]!=v.material.alpha[3]||
           std::memcmp(v.placement.rows,next.placement.rows,sizeof v.placement.rows)||
           std::memcmp(&v.material.surface,&next.material.surface,sizeof v.material.surface))break;
        const auto& second=data_[b.vertex_resource];
        if(!second.normals||second.stream||!fits(b,second.start,run.origin))break;
        if(!run.draws)append_span(run,h,vb.start);
        append_span(run,b,second.start);
        room-=b.index_count;
    }
    if(run.draws){
        used_+=(run.count+1)/2;
        parts_+=run.draws-1;
    }
    return run;
}
