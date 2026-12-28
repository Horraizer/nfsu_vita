#include <switch.h>
#include "deko_renderer.h"
#include "overlay.h"
#include <cstdio>
#ifdef DRIVE_QUEUE
unsigned vita_queue_sequence();
void vita_queue_report(unsigned);
#endif

#ifdef DRIVE_PAIR
// Count actual accepted GXM calls including vita2d clears and HUD.
// One render thread owns the context. Instanced indexCount already
// includes all repetitions. Index volume is not GPU utilization.
namespace {
struct Work {
    unsigned calls=0,indices=0,instances=0;
};
Work issued,aux;
}
void drive::capture_aux_work(){aux=issued;}
extern "C" int __real_sceGxmDraw(SceGxmContext*,SceGxmPrimitiveType,SceGxmIndexFormat,const void*,unsigned);
extern "C" int __real_sceGxmDrawInstanced(SceGxmContext*,SceGxmPrimitiveType,SceGxmIndexFormat,const void*,unsigned,unsigned);
extern "C" int __wrap_sceGxmDraw(SceGxmContext* g,SceGxmPrimitiveType mode,SceGxmIndexFormat fmt,
                                  const void* data,unsigned count){
    const int result=__real_sceGxmDraw(g,mode,fmt,data,count);
    if(result>=0){++issued.calls;issued.indices+=count;}
    return result;
}
extern "C" int __wrap_sceGxmDrawInstanced(SceGxmContext* g,SceGxmPrimitiveType mode,SceGxmIndexFormat fmt,
                                           const void* data,unsigned count,unsigned wrap){
    const int result=__real_sceGxmDrawInstanced(g,mode,fmt,data,count,wrap);
    if(result>=0){++issued.calls;++issued.instances;issued.indices+=count;}
    return result;
}
#endif

namespace nfsu {
namespace {
template<class F> bool guard(std::string& error,F fn) {
    try { fn();return true; }
    catch(const std::exception& e){error=e.what();std::printf("Vita GPU: %s\n",e.what());return false;}
}
}
struct DekoRenderer::Impl {
    std::unique_ptr<drive::Renderer> gpu;
    std::unique_ptr<drive::Overlay> overlay;
    const RecordedCommands* source=nullptr;
#ifdef DRIVE_QUEUE
    unsigned queue_first=0;
#endif
    size_t world_bytes=0,ui_bytes=0;
#ifdef DRIVE_BENCH
    unsigned half_quads=0,half_slices=0,half_frames=0;
#ifdef DRIVE_CADENCE
    unsigned retained_cube=0,retained_road=0,ground_skips=0;
#endif
#ifdef DRIVE_WORLD_BATCHES
    unsigned city=0,parts=0,minor=0,excluded=0,removed=0;
#endif
#ifdef DRIVE_PREP
    unsigned prepared=0;
#endif
    unsigned hidden=0,merged=0,reflected=0;
    drive::Renderer::Samplers variants{};
    unsigned joined=0,instanced=0,groups=0,skin=0,reused_indices=0;
    unsigned race_frames=0,slow=0,draws=0,body=0,faces=0,road=0,quads=0;
    u64 first=0,previous=0,elapsed=0,record=0,swap=0,max_frame=0;
#endif
    SpeedBlurFrame speed_blur{};
    void load(const RecordedCommands& c,bool quality=false,bool fast_blur=false) {
        vita2d_wait_rendering_done();
        source=nullptr;gpu.reset();
        auto next=std::make_unique<drive::Renderer>();
        world_bytes=next->upload(c,quality,fast_blur);
        gpu=std::move(next);source=&c;
        std::printf("GXM upload %u draws=%u size=%ux%u\n",unsigned(world_bytes),unsigned(c.draw_count()),unsigned(c.width),unsigned(c.height));
    }
    void ui(unsigned width,unsigned height,const std::vector<unsigned char>& pixels,bool race,const FrontendArt* art=nullptr,const FrontendArt* footer=nullptr,
            const RaceLoadingArt* loading=nullptr) {
        vita2d_wait_rendering_done();overlay.reset();
        std::printf("GXM atlas %ux%u race=%d\n",width,height,int(race));
        auto next=std::make_unique<drive::Overlay>();
        next->load(width,height,pixels,race,art,footer,loading);
        ui_bytes=size_t(width)*height*4;overlay=std::move(next);
    }
    void hud(const RaceHudAtlas& atlas) {
        const unsigned w=kRaceHudAtlasWidth;
        const auto footer_height=atlas.song_art?atlas.song_art->upload_atlas().height:0;
        if(atlas.height>4096 || footer_height>4096-atlas.height)
            throw std::runtime_error("HUD height");
        ui(w,atlas.height+footer_height,atlas.rgba,true,nullptr,atlas.song_art);
    }
    void frame(DekoPresentTiming* timing,const RaceHudFrame* race,const FrontendUiFrame* fe
#if defined(DRIVE_CITY) || defined(DRIVE_SCENE_LEAD)
               ,const VitaTail* tail=nullptr
#endif
               ){
        if(!source||!gpu)throw std::runtime_error("scene missing");
        const auto& c=*source;
        const auto width=c.width,height=c.height;
#ifdef DRIVE_BENCH
        const auto face_mask=c.cube_face_mask;
#ifdef DRIVE_CADENCE
        const bool retained=c.race_environment&&face_mask==0;
#endif
#endif
        const size_t count=fe?fe->additive.size():0,back=fe?fe->background_quads:0,n=race?race->quads:0;
        if(back>count||(fe&&fe->vertices.size()!=4*count)||n>kRaceHudMaxQuads||
           n+count>kFrontendUiMaxQuads||((n||count)&&!overlay))throw std::runtime_error("invalid UI frame");
#if defined(DRIVE_COMPARE) || defined(DRIVE_PAIR)
#ifdef DRIVE_PAIR
        const bool compare=race&&(race_frames==0||race_frames==83||
            race_frames==155||race_frames==255||race_frames==420);
#else
        const bool compare=race&&!race_frames;
#endif
#ifdef DRIVE_PAIR
        std::vector<unsigned char> cube,floor;
#endif
        std::vector<unsigned char> ref;
        if(compare){ref.resize(960*544*4);gpu->reference(true);}
        unsigned before=0;
        bool first_draw=true;
        for(;;){
#endif
#ifdef DRIVE_GXM_TRACE
#if defined(DRIVE_COMPARE) || defined(DRIVE_PAIR)
        gpu->trace.frame(race&&!compare?race_frames:0);
#else
        gpu->trace.frame(race?race_frames:0);
#endif
#endif
#ifdef DRIVE_FENCES
        gpu->fences.begin(race?race_frames:0,c.frontend_cube_draws.empty()?0:c.cube_face_mask);
#endif
#ifdef DRIVE_PAIR
        issued={};
#endif
        const auto t0=armGetSystemTick();
#ifdef DRIVE_PREP
        auto prep=gpu->prepare(c,race!=nullptr);
#endif
        // The tail handoff can release the source page before the HUD.
        const auto filter=speed_blur;
        drive::DrawingPass drawing;
        unsigned calls=gpu->start(c,drawing,gpu->use_speed_filter(filter));
        auto* g=vita2d_get_context();
        auto* vertices=gpu->overlay_vertices();
        auto layer=[&](size_t first,size_t length){
            if(!length)return;
            sceGxmSetFrontDepthFunc(g,SCE_GXM_DEPTH_FUNC_ALWAYS);
            sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_DISABLED);
            overlay->draw(*gpu,fe->vertices.data()+first*4,length,width,height,vertices+6*(n+first),
                          fe->additive.data()+first);
            sceGxmSetFrontDepthWriteEnable(g,SCE_GXM_DEPTH_WRITE_ENABLED);
        };
        layer(0,back);
        // Keep the 409580 order for Quality. The optional Performance
        // filter includes actors to avoid storing and reloading world
        // depth across scenes. Both modes resolve before the HUD.
        const bool late_filter=gpu->filter_after_actors();
        bool split_scene=gpu->filtering();
#ifdef DRIVE_CITY
        split_scene=split_scene||bool(tail);
#endif
        const auto split=split_scene?c.static_track_draw_count():kNoHandle;
        unsigned scene_calls=gpu->draw(c,false,-1,0,split);
        if(!late_filter)scene_calls+=gpu->resolve_speed(filter,drawing);
        if(split_scene
#ifdef DRIVE_CITY
           &&!tail
#endif
        )scene_calls+=gpu->draw(c,false,-1,split);
#ifdef DRIVE_PREP
        prep.finish();
#endif
#ifdef DRIVE_CITY
        if(tail){
            // No reads of c after this callback. It releases the source
            // page to the simulation, including all track selections.
            const auto& actors=(*tail)();
            gpu->use_streams(actors);
            scene_calls+=gpu->draw(actors,false,-1,split);
        }
#elif defined(DRIVE_SCENE_LEAD)
        // The overlay only needs the latched viewport and its own borrowed
        // vertices. No accesses to the live scene below this point.
        if(tail)(*tail)();
#endif
        if(late_filter)scene_calls+=gpu->resolve_speed(filter,drawing);
        calls+=scene_calls;
#ifdef DRIVE_GXM_TRACE
        gpu->trace.pass(drive::GxmTrace::scene);
#endif
        if(n)overlay->draw(*gpu,race->vertices.data(),n,width,height,vertices);
        layer(back,count-back);
#ifdef DRIVE_GXM_TRACE
        gpu->trace.pass(drive::GxmTrace::hud);
#endif
        drawing.finish();
#ifdef DRIVE_FENCES
        gpu->fences.close(drive::Renderer::FenceProbe::main,scene_calls);
#endif
#ifdef DRIVE_GXM_TRACE
        gpu->trace.finish();
#endif
        const auto t1=armGetSystemTick();
        vita2d_swap_buffers();
#if defined(DRIVE_COMPARE) || defined(DRIVE_PAIR)
        if(compare){
            vita2d_wait_rendering_done();
#ifdef DRIVE_PAIR
            std::printf("VITA_WORK interval=%u reference=%u calls=%u instances=%u indices=%u aux_calls=%u aux_indices=%u\n",
                        race_frames,unsigned(first_draw),issued.calls,issued.instances,issued.indices,aux.calls,aux.indices);
            gpu->read_targets(first_draw,cube,floor,race_frames);
#endif
            const auto* pixels=static_cast<const unsigned char*>(vita2d_get_current_fb());
            if(first_draw){
                first_draw=false;
                std::memcpy(ref.data(),pixels,ref.size());
                before=calls;gpu->reference(false);continue;
            }
            unsigned delta=0,large=0,total=0,peak=0,nonzero=0;
            for(unsigned i=0;i<ref.size();i+=4){
                unsigned worst=0;
                for(unsigned k=0;k<3;++k){
                    const unsigned v=std::abs(int(ref[i+k])-int(pixels[i+k]));
                    worst=std::max(worst,v);total+=v;
                }
                nonzero+=pixels[i]||pixels[i+1]||pixels[i+2];
                delta+=worst!=0;large+=worst>8;peak=std::max(peak,worst);
            }
            std::printf("VITA_COMPARE old=%u new=%u skin=%u lit=%u changed=%u over8=%u peak=%u sum=%u\n",
                        before,calls,gpu->skinned(),nonzero,delta,large,peak,total);
#ifdef DRIVE_PAIR
            std::printf("VITA_PAIR interval=%u quads=%u particles=%u faces=%u road=%u cube_mask=%u performance_invalid=1\n",
                        race_frames,gpu->quads(),gpu->soft_slices(),gpu->capture_draws(),gpu->road_draws(),unsigned(c.cube_face_mask));
#else
            if(FILE* file=std::fopen("ux0:data/nfsu/vita-grid-08.bin","wb")){
                std::fwrite(pixels,1,ref.size(),file);std::fclose(file);
            }
#endif
        }
#endif
        if(timing){*timing={};timing->record_ms=(t1-t0)*.001;timing->submit_ms=(armGetSystemTick()-t1)*.001;}
#ifdef DRIVE_BENCH
        if(race){
#ifdef DRIVE_FENCES
            static constexpr const char* series="VITA_SERIAL";
#elif defined(DRIVE_PAIR)
            // Readback, double rendering and forced finishes perturb the
            // driver clock beyond the compared interval itself.
            static constexpr const char* series="VITA_PAIR";
#else
            static constexpr const char* series="VITA";
#endif
            const u64 t2=armGetSystemTick();
            if(race_frames++==0) {
                first=t2;
#if defined(DRIVE_PREP) && defined(DRIVE_BATCH) && !defined(DRIVE_WORLD_BATCHES)
                gpu->reset_packets();
#endif
#ifdef DRIVE_QUEUE
                queue_first=vita_queue_sequence();
#endif
                std::printf("%s_BENCH gpu=%d cpu=%d native=960x544\n",series,
                    scePowerGetGpuClockFrequency(),scePowerGetArmClockFrequency());
            } else {
                elapsed+=t2-previous;
                record+=t1-t0;swap+=t2-t1;
                max_frame=std::max(max_frame,t2-previous);
                slow+=(t2-previous)>20000;
                draws+=calls;body+=gpu->car_draws();faces+=gpu->capture_draws();
                road+=gpu->road_draws();quads+=gpu->quads();
                half_quads+=gpu->soft_quads();half_slices+=gpu->soft_slices();
                half_frames+=gpu->soft_slices()!=0;
                variants.lit+=gpu->samplers.lit;
                variants.wet+=gpu->samplers.wet;
                variants.base+=gpu->samplers.base;
                variants.local_car+=gpu->samplers.local_car;
                variants.planned+=gpu->samplers.planned;
                variants.clipped+=gpu->samplers.clipped;
                variants.pose+=gpu->samplers.pose;
                variants.reused+=gpu->samplers.reused;
                hidden+=gpu->hidden();merged+=gpu->merged();reflected+=gpu->reflected();
                joined+=gpu->joined();instanced+=gpu->instanced();
                reused_indices+=gpu->saved_indices_;
                groups+=gpu->groups();skin+=gpu->skinned();
#ifdef DRIVE_PREP
                prepared+=gpu->prepared();
#endif
#ifdef DRIVE_WORLD_BATCHES
                city+=gpu->saved_world();parts+=gpu->saved_car();
                minor+=gpu->saved_reflections();excluded+=gpu->saved_lamp();removed+=gpu->reduced_indices();
#endif
#ifdef DRIVE_CADENCE
                retained_cube+=retained;
                retained_road+=gpu->held_road();
#ifdef DRIVE_GROUND
                ground_skips+=gpu->saved_lamp();
#endif
#endif
                if((race_frames-1)%60==0){
#ifdef DRIVE_CADENCE
                    std::printf("VITA_REUSE frame=%u probe=%u road=%u lamp=%u\n",race_frames-1,retained_cube,retained_road,ground_skips);
                    retained_cube=retained_road=ground_skips=0;
#endif
#ifdef DRIVE_PREP
                    std::printf("VITA_PREP frame=%u matrices=%u\n",race_frames-1,prepared);
                    prepared=0;
#if defined(DRIVE_BATCH) && !defined(DRIVE_WORLD_BATCHES)
                    gpu->report_packets(race_frames-1);
#endif
#endif
#ifdef DRIVE_GXM_TRACE
                    gpu->trace.report(race_frames-1);
#endif
#ifdef DRIVE_FENCES
                    gpu->fences.report(race_frames-1);
#endif
                    std::printf("VITA_SOFT frame=%u active=%u quads=%u slices=%u\n",
                        race_frames-1,half_frames,half_quads,half_slices);
#ifdef DRIVE_WORLD_BATCHES
                    std::printf("VITA_CITY frame=%u static=%u car=%u small=%u lamp_filter=%u reduced_indices=%u\n",
                        race_frames-1,city,parts,minor,excluded,removed);
                    city=parts=minor=excluded=removed=0;
#endif
                    std::printf("VITA_BATCH frame=%u joined=%u instanced=%u groups=%u skin=%u reused_indices=%u\n",
                        race_frames-1,joined,instanced,groups,skin,reused_indices);
                    std::printf("VITA_PACK frame=%u hidden=%u merged=%u reflected=%u\n",race_frames-1,hidden,merged,reflected);
                    std::printf("VITA_VARIANTS frame=%u lit_only=%u wet_only=%u base_only=%u local_car=%u\n",
                        race_frames-1,variants.lit,variants.wet,variants.base,variants.local_car);
                    std::printf("VITA_COMMANDS frame=%u planned=%u clipped=%u pose=%u reused=%u\n",
                        race_frames-1,variants.planned,variants.clipped,variants.pose,variants.reused);
                    variants={};
                    hidden=merged=reflected=0;
                    joined=instanced=groups=skin=reused_indices=0;
                    half_frames=half_quads=half_slices=0;
                    std::printf("%s_WINDOW frame=%u us=%u max=%u over20=%u gpu_record=%u swap=%u draws=%u body=%u surfaces=%u cube=%u quads=%u mask=%u\n",
                        series,race_frames-1,unsigned(elapsed),unsigned(max_frame),slow,unsigned(record),unsigned(swap),
                        draws,body,road,faces,quads,face_mask);
                    slow=draws=body=faces=road=quads=0;
                    elapsed=record=swap=max_frame=0;
                }
                if(race_frames==481){
                    std::printf("%s_END frames=480 us=%u\n",series,unsigned(t2-first));
#ifdef DRIVE_QUEUE
                    vita_queue_report(queue_first);
#endif
                    vita2d_wait_rendering_done();
                    FILE* file=std::fopen("ux0:data/nfsu/vita-device.bin","wb");
                    if(file){
                        auto n=std::fwrite(vita2d_get_current_fb(),1,960*544*4,file);
                        std::fclose(file);
                        std::printf("VITA_SCREEN bytes=%u\n",unsigned(n));
                    }
                    vita_test_complete();
                }
            }
            previous=t2;
        }
#endif
        vita_presented();
#if defined(DRIVE_COMPARE) || defined(DRIVE_PAIR)
        break;
        }
#endif
    }
};
#ifdef DRIVE_TRACK_LEAD
void DekoRenderer::start_track(const RecordedCommands& c) {
    if(impl_&&impl_->gpu)impl_->gpu->start_track(c);
}
void DekoRenderer::cancel_track() noexcept {
    if(impl_&&impl_->gpu)impl_->gpu->cancel_track();
}
#endif
DekoRenderer::DekoRenderer()=default;
DekoRenderer::~DekoRenderer()=default;
bool DekoRenderer::open(const RecordedCommands& c,std::string& error,bool,size_t,bool,bool,bool,u32,const RaceHudAtlas* atlas) {
    return guard(error,[&]{
        impl_=std::make_unique<Impl>();impl_->load(c,vita_quality_,vita_fast_blur_);
        if(atlas)impl_->hud(*atlas);
    });
}
bool DekoRenderer::open_race_target(const RecordedCommands& c,std::string& error,size_t capacity,bool profile,
                                    bool sky,u32& h,const RaceHudAtlas* atlas,bool split,const FrontendUiAtlas*) {
    if(split){error="Split display not supported";return false;}
    h=0; // Logical scene size is unchanged. The native target is 960x544.
    return open(c,error,true,capacity,profile,false,sky,h,atlas);
}
bool DekoRenderer::open_frontend(const RecordedCommands& c,const FrontendUiAtlas& a,std::string& error,u32,bool,
                                 StartupJournal*,size_t) {
    return guard(error,[&]{
        impl_=std::make_unique<Impl>();
        // The atlas survives a garage swap. Put it before the replaceable
        // scene so a larger incoming car can grow into the free tail.
        impl_->ui(a.width,a.height,a.rgba,false,a.source);
        impl_->load(c);
    });
}
bool DekoRenderer::extend_frontend(const RecordedCommands& c,bool& ready,std::string& error) {
    return guard(error,[&]{ready=impl_->gpu->extend(c,impl_->world_bytes);});
}
bool DekoRenderer::replace_previews(const RecordedCommands& c,size_t prefix,std::string& error) {
    return guard(error,[&]{
        if(impl_->source==&c&&impl_->gpu) {
            try {
                if(impl_->gpu->replace_previews(c,prefix,impl_->world_bytes))return;
            }catch(const std::exception& e){
                std::printf("GARAGE fallback to full upload: %s\n",e.what());
            }
        }
        impl_->load(c);
    });
}
bool DekoRenderer::replace_frontend(const RecordedCommands& c,size_t,std::string& error) {
    return guard(error,[&]{impl_->load(c);});
}
bool DekoRenderer::set_frontend_overlay(const FrontendUiAtlas& a,std::string& error,bool) {
    return guard(error,[&]{impl_->ui(a.width,a.height,a.rgba,false,a.source,nullptr,a.loading_source);});
}
bool DekoRenderer::restore_race_overlay(const RaceHudAtlas& a,std::string& error) {
    return guard(error,[&]{impl_->hud(a);});
}
bool DekoRenderer::present_frontend(const FrontendUiFrame& ui,std::string& error,DekoPresentTiming* t) {
    return guard(error,[&]{impl_->frame(t,nullptr,&ui);});
}
bool DekoRenderer::present(std::string& error,DekoPresentTiming* t,const DekoSceneFrame*,const RaceHudFrame* hud,
                           const FrontendUiFrame* song){
    return guard(error,[&]{impl_->frame(t,hud,song);});
}
#if defined(DRIVE_CITY) || defined(DRIVE_SCENE_LEAD)
bool DekoRenderer::present_vita(std::string& error,DekoPresentTiming* t,const RaceHudFrame* hud,
                                const FrontendUiFrame* song,const VitaTail& tail){
    return guard(error,[&]{impl_->frame(t,hud,song,&tail);});
}
#endif
bool DekoRenderer::update(const RecordedCommands& c,std::string& error,DekoUpdateTiming* timing) {
    if(!impl_||!impl_->gpu){error="no resident Vita scene";return false;}
    if(timing)*timing={};
    impl_->source=&c;
    return true;
}
bool DekoRenderer::close(std::string& error){
    error.clear();
    impl_.reset();
#ifdef DRIVE_BENCH
    std::printf("VITA_CLOSE renderer released\n");
#endif
    return true;
}
std::uint64_t DekoRenderer::gpu_bytes()const noexcept{return impl_?impl_->ui_bytes+impl_->world_bytes:0;}
DekoMemoryUsage DekoRenderer::memory_usage()const noexcept{return {};}
DekoGpfifoUsage DekoRenderer::gpfifo_usage()const noexcept{return {};}
bool DekoRenderer::capture(std::vector<unsigned char>&,double&,double&,std::string& error,const RaceHudFrame*){
    error="Switch panel capture is unavailable here";return false;
}
void DekoRenderer::reset_gpu_profile(){}
const DekoGpuProfile& DekoRenderer::gpu_profile()const noexcept{
    // The shared race loop reads the final profile AFTER close(). Vita
    // has no deko query samples, so its empty report needs no live scene.
    static const DekoGpuProfile empty{};
    return empty;
}
std::uint64_t DekoRenderer::profile_storage_bytes()const noexcept{return 0;}
void DekoRenderer::set_speed_blur(const SpeedBlurFrame& frame){if(impl_)impl_->speed_blur=frame;}
void DekoRenderer::enable_speed_blur_probe(bool)noexcept{}
bool DekoRenderer::speed_blur_probe_complete()const noexcept{return false;}
void DekoRenderer::prepare_ab_trace(bool){}
void DekoRenderer::dump_ab_trace()const{}
}
