// Part keys belong to one resident package. Only immutable mesh and
// material data may outlive the frame. Every submission uses this frame's
// selection, light tests, transforms, texture bindings and index page.
struct TrackParts {
    struct Part {
        const RecordedDraw* source=nullptr;
        unsigned short key=0;
    };
    const PreparedCommandSource* package=nullptr;
    std::unique_ptr<Part[]> items;
    size_t count=0;
    void build(const RecordedCommands& c,size_t capacity,size_t textures){
        if(!capacity||capacity>8192||!textures||!c.package_identity())return;
        std::unique_ptr<Part[]> list(new(std::nothrow) Part[capacity]);
        std::unique_ptr<unsigned short[]> last(new(std::nothrow) unsigned short[textures]{});
        if(!list||!last)return;
        const auto view=[](const RecordedDraw& h){
            return RecordedDrawView{h,h.instance,h.placement,h.material,true,true};
        };
        unsigned serial=0;
        for(size_t i=0;i<c.static_track_definition_count();++i){
            const auto& h=c.static_track_definition(i);
            if(h.group>=capacity||h.texture_resource>=textures||!compatible(view(h),view(h)))continue;
            auto& part=list[h.group];
            if(part.source)continue;
            auto& other=last[h.texture_resource];
            // Splitting a class is harmless: different keys fall back to
            // the original predicate. Equal keys must imply compatibility.
            if(other&&compatible(view(*list[other-1].source),view(h)))
                part.key=list[other-1].key;
            else part.key=static_cast<unsigned short>(++serial);
            part.source=&h;
            other=static_cast<unsigned short>(h.group+1);
        }
        count=capacity;
        package=c.package_identity();
        items=std::move(list);
    }
    unsigned short lookup(const RecordedCommands& c,const RecordedDrawView& v)const{
        const auto& h=v.definition;
        if(h.group>=count||!v.submit||!v.track_instance||&v.material!=&h.material||
           c.package_identity()!=package)return 0;
        const auto& entry=items[h.group];
        return entry.source==&h?entry.key:0;
    }
};
TrackParts parts_;

// Store the resolved slot and index address once for each ordered
// sequence of distinct meshes. The cache never retains frame pointers.
struct TrackPacket {
    struct Span {
        const RecordedDraw* definition;
        const unsigned short* source;
        unsigned base,slot;
    };
    Span spans[batch_limit];
    unsigned size=0,indices=0;
    template<class Get>
    bool matches(const RecordedDraw& first,size_t remaining,unsigned room,
                 const TrackPrep::Entry** views,Get get)const{
        if(!size||size>remaining||indices>room||spans[0].definition!=&first)return false;
        for(unsigned k=1;k<size;++k){
            const auto* e=get(k);
            if(!e||!e->part||!e->joins_previous||&e->view.definition!=spans[k].definition)
                return false;
            views[k]=e;
        }
        // An unseen suffix may extend the batch. Let the ordinary planner
        // decide in that case, including any slot or capacity boundary.
        if(size<batch_limit&&size<remaining){
            const auto* next=get(size);
            if(!next||next->joins_previous)return false;
        }
        return true;
    }
};
static constexpr unsigned packet_count=512;
std::unique_ptr<TrackPacket[]> packets_;
#ifdef DRIVE_BENCH
unsigned packet_hits_=0,packet_parts_=0;
#endif
