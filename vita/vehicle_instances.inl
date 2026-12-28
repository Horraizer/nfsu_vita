// Reuse a single index list for successive opaque copies (notably the
// four wheels). Do not move any primitive across another material.
static unsigned body_run(const RecordedCommands& c,const RecordedDrawView& first,
                         size_t at,size_t end,const DrawInstanceUniform** copies,Pending& pending){
    const auto& h=first.definition;
    if(!h.index_count||h.index_count%3||h.index_count>65535)return 1;
    unsigned n=1;
    for(;n<4&&at+n<end;++n){
        const auto next=c.draw_view(at+n);
        const auto& b=next.definition;
        if(!next.submit||next.track_instance||b.vertex_resource!=h.vertex_resource||
           b.index_resource!=h.index_resource||b.first_vertex!=h.first_vertex||
           b.first_index!=h.first_index||b.index_count!=h.index_count||
           b.texture_resource!=h.texture_resource||b.program!=h.program||
           b.frontend_sprite_view||b.vehicle_window_layer||b.race_light_slot!=h.race_light_slot||
           b.pipeline.blend||!b.pipeline.depth_write||b.pipeline.cull!=h.pipeline.cull||
           b.pipeline.depth_test!=h.pipeline.depth_test||b.pipeline.color_write!=h.pipeline.color_write||
           b.pipeline.alpha_test!=h.pipeline.alpha_test||b.pipeline.alpha_ref!=h.pipeline.alpha_ref||
           next.material.alpha[3]!=first.material.alpha[3]||
           std::memcmp(&first.material.surface,&next.material.surface,sizeof first.material.surface)){
            if(n==1)pending.emplace(next);
            break;
        }
        copies[n]=&next.placement;
    }
    return n;
}
void draw_copies(SceGxmContext* g,const RecordedCommands& c,const RecordedDrawView& v,
                 const DrawInstanceUniform* const* copies,unsigned n,float threshold,
                 const BodyPixel& pixel,bool atlas,const float* clip,BodyCache& cache){
    const auto& h=v.definition;
    const auto& vb=data_[h.vertex_resource];
    sceGxmSetVertexStream(g,0,static_cast<const Vertex*>(vb.gpu)+h.first_vertex);
    sceGxmSetVertexStream(g,1,vb.normals+h.first_vertex);
    sceGxmSetVertexStream(g,2,repeat_slots_);
    void* buf=nullptr;
    check(sceGxmReserveVertexDefaultUniformBuffer(g,&buf),"vehicle instance uniforms");
    // Preserve the scalar packed lighting, material and local view equations.
    car_uniforms(g,nullptr,c,v,threshold,pixel,atlas,clip,cache,true);
    alignas(16) float params[68],pose[128]{};
    auto extract=[&](float* to,const Parameter& p){std::memcpy(to,cache.image+p.offset,16);};
    for(unsigned k=0;k<10;++k)extract(params+4*k,rig_[k]);
    for(unsigned k=0;k<3;++k)extract(params+40+4*k,axes_[k]);
    extract(params+52,dmin_);extract(params+56,drange_);
    extract(params+60,smin_);extract(params+64,srange_);
    std::memcpy(pose,clip,64);
    std::memcpy(pose+16,v.placement.rows,48);extract(pose+28,eye_);
    for(unsigned k=1;k<n;++k){
        float* p=pose+32*k;
        matrix(c.frame,*copies[k],p);
        std::memcpy(p+16,copies[k]->rows,48);
        local_eye(c.frame,*copies[k],p+28);
        p[31]=pose[31];
    }
    wheels_->common.put(buf,params,68);wheels_->poses.put(buf,pose,128);
    const auto* ix=static_cast<const unsigned short*>(data_[h.index_resource].gpu)+h.first_index;
    check(sceGxmDrawInstanced(g,SCE_GXM_PRIMITIVE_TRIANGLES,SCE_GXM_INDEX_FORMAT_U16,
                              ix,h.index_count*n,h.index_count),"vehicle copies");
}
