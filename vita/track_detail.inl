// Whole-object distance LOD for low, repeated cutout detail. Every
// material of a mesh uses the same bound. Keep animated, translucent,
// road and movable objects, as well as any mesh with incomplete bounds.
struct Detail {
    float x=0,y=0,z=0,diameter=0;
};
std::unique_ptr<Detail[]> details_;
size_t detail_count_=0;
const PreparedCommandSource* detail_source_=nullptr;
static constexpr float detail_pixels=9.f;
void build_details(const RecordedCommands& c){
    const auto* src=c.package_identity();
    if(!src||!groups_bounds_||!c.race_environment)return;
    const auto count=c.static_track_instance_count();
    const auto n=c.resource_table().resources.size();
    if(!count||count>32768||!n||n>32768)return;
    struct Shape { BeamBounds box; unsigned copies=0,groups=0,cutouts=0; bool keep=false; };
    std::unique_ptr<Shape[]> shapes(new(std::nothrow) Shape[n]);
    std::unique_ptr<Detail[]> table(new(std::nothrow) Detail[count]);
    if(!shapes||!table)return;
    for(size_t i=0;i<count;++i){
        const auto m=src->track_mesh(i);
        if(m<n)++shapes[m].copies;
    }
    for(size_t i=0;i<c.static_track_definition_count();++i){
        const auto& h=c.static_track_definition(i);
        if(h.mesh>=n||!h.index_count)continue;
        auto& s=shapes[h.mesh];
        if(s.keep||s.copies<12)continue;
        ++s.groups;
        if(h.pipeline.alpha_test!=shader_manifest::CompareOp::always)++s.cutouts;
        const auto& m=h.material;
        if(h.group>=group_count_||h.texture_resource==kNoHandle||
           h.pipeline.blend||!h.pipeline.depth_write||m.alpha[3]!=0||
           m.fallback[3]!=6||m.uv_animation[3]!=0){
            s.keep=true;continue;
        }
        const auto& g=groups_bounds_[h.group];
        if(!g.box.valid||g.vb!=h.vertex_resource||g.ib!=h.index_resource||
           g.first!=h.first_index||g.base!=h.first_vertex||g.count!=h.index_count){
            s.keep=true;continue;
        }
        for(size_t k=0;k<c.texture_alias_count();++k)
            if(c.texture_alias(k).resource==h.texture_resource){s.keep=true;break;}
        s.box.add(g.box.low[0],g.box.low[1],g.box.low[2],!s.box.valid);
        s.box.add(g.box.high[0],g.box.high[1],g.box.high[2],false);
    }
    unsigned eligible=0;
    for(size_t i=0;i<count;++i){
        const auto m=src->track_mesh(i);
        if(m>=n||shapes[m].keep||!shapes[m].box.valid||
           shapes[m].groups<3||shapes[m].cutouts<2)continue;
        const auto& b=shapes[m].box;
        const auto* a=c.static_track_instance(i).rows;
        // Transform three full local edges. The longest of the four
        // diagonals bounds the diameter even for nonuniform scale or shear.
        float center[3],sq=0;
        for(unsigned k=0;k<3;++k)
            center[k]=a[k+12]+0.5f*((b.low[0]+b.high[0])*a[k]+
                (b.low[1]+b.high[1])*a[k+4]+(b.low[2]+b.high[2])*a[k+8]);
        for(unsigned mask=0;mask<4;++mask){
            float len=0;
            for(unsigned k=0;k<3;++k){
                const float t=(b.high[0]-b.low[0])*a[k]+
                    (mask&1?-1.f:1.f)*(b.high[1]-b.low[1])*a[k+4]+
                    (mask&2?-1.f:1.f)*(b.high[2]-b.low[2])*a[k+8];
                len+=t*t;
            }
            sq=std::max(sq,len);
        }
        const float height=(b.high[0]-b.low[0])*std::fabs(a[2])+
            (b.high[1]-b.low[1])*std::fabs(a[6])+(b.high[2]-b.low[2])*std::fabs(a[10]);
        if(sq>9&&sq<25&&height>0&&height<1.65f){
            table[i]={center[0],center[2],-center[1],std::sqrt(sq)};
            ++eligible;
        }
    }
    if(!eligible)return;
    details_=std::move(table);detail_count_=count;detail_source_=src;
#ifdef DRIVE_BENCH
    std::printf("VITA_DETAIL eligible=%u instances=%u\n",eligible,unsigned(count));
#endif
}
bool distant(const RecordedCommands& c,const RecordedDrawView& v)const{
    if(!v.track_instance||v.instance>=detail_count_)return false;
    const auto& p=details_[v.instance];
    if(!p.diameter||detail_source_!=c.package_identity()||c.movable_track_instance(v.instance))
        return false;
    const auto& f=c.frame;
    const float depth=(p.x-f.eye[0])*f.forward[0]+(p.y-f.eye[1])*f.forward[1]+
                      (p.z-f.eye[2])*f.forward[2];
    const float focal=std::max(480.f*f.projection[0],272.f*f.projection[1]);
    return depth>100.f&&focal>0.f&&p.diameter*focal<(depth-0.5f*p.diameter)*detail_pixels;
}
RecordedDrawView visible_draw(const RecordedCommands& c,size_t i)const{
    auto v=c.draw_view(i);
    if(!baseline_&&v.submit&&distant(c,v))v.submit=false;
    return v;
}
