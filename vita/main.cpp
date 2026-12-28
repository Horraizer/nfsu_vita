#include "renderer.h"
#include "field.h"
#include "overlay.h"
#include "nfsu/screen_text.h"
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include "nfsu/race_gpu_scene.h"
#include "nfsu/posix_file_system.h"
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/stat.h>
#include <psp2/power.h>
#include <cstdio>
#include <cstdarg>
#include "nfsu/crash_camera.h"
#include "nfsu/race_audio.h"
#include <atomic>
#include <array>
#include <stdexcept>
#include <memory>
#include <cmath>

extern "C" {
unsigned int _newlib_heap_size_user = 224*1024*1024;
}
using namespace nfsu;
namespace {
const char* data_root="ux0:data/nfsu";
FILE* fp;
// The memory card can stall for hundreds of ms on a single flush.
struct Journal {
    static constexpr unsigned capacity=64;
    char entries[capacity][512]{};
    std::atomic<unsigned> written{0},consumed{0};
    std::atomic<bool> stopping{false};
    SceUID worker=-1;
    unsigned dropped=0;
    static int drain(SceSize,void*);
    void start(){
        if(!fp)return;
        worker=sceKernelCreateThread("DriveLog",drain,0x10000130,65536,0,0,nullptr);
        if(worker>=0 && sceKernelStartThread(worker,0,nullptr)<0){
            sceKernelDeleteThread(worker);
            worker=-1;
        }
    }
    void stop(){
        if(worker<0)return;
        stopping.store(true);
        sceKernelWaitThreadEnd(worker,nullptr,nullptr);
        sceKernelDeleteThread(worker);
        if(dropped)std::fprintf(fp,"dropped=%u\n",dropped);
    }
} journal;
int Journal::drain(SceSize,void*){
    for(;;){
        auto n=journal.consumed.load();
        if(n==journal.written.load()){
            if(journal.stopping.load() && n==journal.written.load())break;
            sceKernelDelayThread(30000);
            continue;
        }
        std::fputs(journal.entries[n%capacity],fp);
        journal.consumed.store(++n);
        if(n==journal.written.load())std::fflush(fp);
    }
    return 0;
}
void logmsg(const char* fmt,...) {
    if(!fp)return;
    auto n=journal.written.load();
    if(n-journal.consumed.load()>=journal.capacity){++journal.dropped;return;}
    auto& line=journal.entries[n%journal.capacity];
    auto offset=std::snprintf(line,sizeof line,"%llu ",(unsigned long long)sceKernelGetProcessTimeWide());
    if(offset<=0||size_t(offset)>=sizeof line-2)return;
    va_list args;
    va_start(args,fmt);
    std::vsnprintf(line+offset,sizeof line-offset-1,fmt,args);
    va_end(args);
    std::strcat(line,"\n");
    if(journal.worker>=0)journal.written.store(n+1);
    else {std::fputs(line,fp);std::fflush(fp);}
}
void require(bool ok,const std::string& why) {
    if(!ok)throw std::runtime_error(why.empty()?"unspecified error":why);
}
using Time=uint64_t;
Time now(){return sceKernelGetProcessTimeWide();}
struct Clocks {
    int cpu=scePowerGetArmClockFrequency(),gpu=scePowerGetGpuClockFrequency();
    int bus=scePowerGetBusClockFrequency(),xbar=scePowerGetGpuXbarClockFrequency();
};
struct GameClock {
    const int previous=scePowerGetGpuClockFrequency();
    bool changed=false;
    GameClock(){
        const bool request=previous>0&&previous<222;
        const int rc=request?scePowerSetGpuClockFrequency(222):0;
        const int current=scePowerGetGpuClockFrequency();
        changed=request&&rc>=0&&current==222;
        logmsg("gpu before=%d target=222 requested=%d rc=%d actual=%d",previous,int(request),rc,current);
    }
    ~GameClock(){
        if(changed&&scePowerGetGpuClockFrequency()==222)
            logmsg("gpu restore=%d rc=%d",previous,scePowerSetGpuClockFrequency(previous));
    }
};
struct Panel : TrackSliceLoadObserver {
    vita2d_texture* lines[3]{};
    unsigned page=0;
    Panel(){
        for(auto& line:lines) {
            line=vita2d_create_empty_texture(464,32);
            require(line,"text buffer");
            line->gxm_rtgt=nullptr;line->depth_UID=0;
            vita2d_texture_set_filters(line,SCE_GXM_TEXTURE_FILTER_POINT,SCE_GXM_TEXTURE_FILTER_POINT);
        }
    }
    ~Panel(){
        vita2d_wait_rendering_done();
        for(auto line:lines)vita2d_free_texture(line);
    }
    void show(const std::string& title,const std::string& msg,int y=16){
        auto* line=lines[page++%3];
        auto* ptr=static_cast<unsigned char*>(vita2d_texture_get_datap(line));
        const auto stride=vita2d_texture_get_stride(line);
        ScreenImage im{ptr,464,32,stride};
        std::memset(ptr,0,stride*32);
        const ScreenColor bg{4,9,17,207};
        fill_screen_rect(im,0,0,464,24,bg);
        fill_screen_rect(im,0,0,2,24,{24,218,255,255});
        draw_screen_text(im,8,3,title,1,{236,250,255,255},bg);
        draw_screen_text(im,8,14,msg,1,{93,217,255,255},bg);
        vita2d_draw_texture_scale(line,16,y,2.f,2.f);
    }
    void splash(const std::string& a,const std::string& b) {
        vita2d_start_drawing();
        vita2d_clear_screen();
        show(a,b,248);
        vita2d_end_drawing();
        vita2d_swap_buffers();
    }
    Time update=0;
    void checkpoint(const char* phase) override {
        if(now()-update<300000)return;
        update=now();
        splash("NFSU    /    VITA DRIVE     +     240SX",phase);
        logmsg("loading %s",phase);
    }
};
GamepadFrame live_pad(const SceCtrlData& hw,Time timestamp) {
    GamepadFrame f{};
    f.time_us=timestamp;
    auto& p=f.pads[0];
    p.connected=true;
    const auto bind=[&](unsigned mask,GamepadButton b){
        if(hw.buttons&mask)p.buttons|=gamepad_button_bit(b);
    };
    bind(SCE_CTRL_CROSS|SCE_CTRL_RTRIGGER,GamepadButton::trigger_right);
    bind(SCE_CTRL_SQUARE|SCE_CTRL_LTRIGGER,GamepadButton::trigger_left);
    bind(SCE_CTRL_CIRCLE,GamepadButton::face_south);
    bind(SCE_CTRL_TRIANGLE,GamepadButton::face_north);
    bind(SCE_CTRL_LEFT,GamepadButton::dpad_left);
    bind(SCE_CTRL_RIGHT,GamepadButton::dpad_right);
    bind(SCE_CTRL_DOWN,GamepadButton::select);
    const int axis=int(hw.lx)-128;
    p.axes[0]=std::clamp(axis*258,-int(kAxisMax),int(kAxisMax));
    return f;
}
struct Stats {
    Time start=0,sim=0,scene=0,issue=0,queue=0;
    unsigned frames=0,ticks=0,draws=0,late=0;
    Time worst=0,logic=0,effects=0,mix=0,mirror=0,overlay=0;
    unsigned refl=0,track=0,fx=0;
    void report(Time end,bool automatic,float& fps) const {
        if(!frames||end<=start)return;
        fps=frames*1000000.f/(end-start);
        const float u=.001f/frames;
        const Clocks c;
        logmsg("work step_ms=%.3f particles_ms=%.3f audio_tick_ms=%.3f mirror_ms=%.3f hud_ms=%.3f refs=%u track=%u quads=%u",
            logic*u,effects*u,mix*u,mirror*u,overlay*u,refl/frames,track/frames,fx/frames);
        logmsg("mode=%s hz=%d/%d/%d/%d frames=%u ticks=%u fps=%.2f sim=%.2f scene=%.2f draw=%.2f present=%.2f draws=%u over20ms=%u max_ms=%.2f",
            automatic?"auto":"drive",c.cpu,c.gpu,c.bus,c.xbar,frames,ticks,fps,sim*u,scene*u,issue*u,queue*u,draws/frames,late,worst*.001);
    }
};
void play(Panel& ui){
    using namespace nfsu;
    ui.splash("NFSU    /    VITA DRIVE     +     240SX","LOADING TRACK 1003   /   UX0:DATA/NFSU");
    const std::filesystem::path root(data_root);
    std::string err;
    auto world=std::make_unique<RaceGpuScene>();
    auto frame=std::make_unique<RaceGpuFrame>();
    drive::Field field;
    ui.checkpoint("starting grid");
    field.load(root);
    logmsg("grid engines=%u traffic=%u",unsigned(field.engines.size()),unsigned(field.traffic()));
    world->set_particles_enabled(true);
    world->set_start_scenes_enabled(true);
    world->set_crash_windows(true);
    world->set_silhouette_shadows(true);
    world->set_wet_road_reflections(true);
    world->set_widescreen_camera(true);
    require(world->set_original_draw_distance(true),"draw distance");
    world->set_race_visuals(true);
    require(world->load(posix_file_system(),root,err,nullptr,&ui,false,true,true,&field.car(),nullptr,1,true),err);
    field.visuals(*world);
    drive::Overlay hud;
    RaceHudAtlas atlas;
    drive::Renderer gpu;
    audio::RaceAudioService sound;
    std::string audio_note;
    auto progress=[&](const char* stage){ui.checkpoint(stage);};
    bool audio_on=false;
    unsigned previous=0;
    bool loaded=false;
    for(;;) {
        auto race=std::make_unique<RaceRun>();
        require(race->set_crash_camera(kCrashCameraDefaultIntensity,err),err);
        require(race->set_steering(live_race_steering(false),err),err);
        field.configure(*race);
        require(race->prepare_metadata(root,err),err);
        SupportedRaceSelection selected;
        require(supported_race_selection(1,0,selected),"race selection");
        RaceRun::RoadSceneLoader intro{posix_file_system(),[&](unsigned id,RaceStartClock& clock,std::string& message){
            return loaded?world->load_start_camera(posix_file_system(),root,id,selected.region,clock,message):
                world->load_road_start_scene(posix_file_system(),root,id,selected.region,clock,message);
        }};
        require(race->start(root,world->track(),err,&ui,"PLAYER",&intro),err);
        auto& session=race->session();
        world->bind_damage_layouts(session);
        RaceHudFrame instruments;
        RaceMinimapState minimap;
        world->reset_particles();
        RaceRouteDriver driver(RaceDrivingLine::event1_forward);
        if(!loaded){
            const auto& p=field.upgrades();
            audio_on=sound.start(root,audio_note,progress,{},true,field.car().car_type_name,p.engine_a,p.nitrous,
                p.tyres,field.engines,p.induction,unsigned(field.traffic()),
                session.props()?session.props()->sound_materials():0U,race->track_number(),field.sound_seed());
            logmsg("sound=%d %s",int(audio_on),audio_note.c_str());
            ui.checkpoint("instruments");
            require(load_race_hud_atlas(root,atlas,err,true,race_hud_uses_boost_atlas(session.spec()),false,race->track_number()),err);
            hud.load(kRaceHudAtlasWidth,atlas.height,atlas.rgba);
            require(world->frame(session,*frame,err),err);
            logmsg("reflect list=%u world=%u cars=%u",unsigned(frame->commands.reflection_draw_count()),
                unsigned(frame->track_draws),unsigned(frame->car_draws));
            logmsg("upload=%u",unsigned(gpu.upload(frame->commands)));
            loaded=true;
        }
        Clocks c;
        logmsg("start cpu=%d gpu=%d bus=%d xbar=%d",c.cpu,c.gpu,c.bus,c.xbar);
        bool paused=false,automatic=true;
        float fps=0;
        unsigned total=0;
        Time last=now(),credit=1000000;
        Stats stats{last};
        for(;;) {
            SceCtrlData hw{};
            hw.lx=128;
            sceCtrlPeekBufferPositive(0,&hw,1);
            unsigned pressed=hw.buttons&~previous;
            previous=hw.buttons;
            if(pressed&SCE_CTRL_SELECT){
                if(audio_on)sound.set_suspended(false);
                break;
            }
            if(pressed&SCE_CTRL_START){
                paused=!paused;
                if(audio_on)sound.set_suspended(paused);
            }
            const Time begin=now(),delta=begin-last;
            last=begin;
            if(paused){
                ui.splash("PAUSED    /    START TO RESUME    /    SELECT TO RESTART",
                    "X GAS   SQUARE BRAKE   CIRCLE HANDBRAKE   TRIANGLE CAMERA   DOWN RESET");
                stats=Stats{now()};credit=1000000;
                continue;
            }
            if(automatic&&(std::abs(int(hw.lx)-128)>35||(hw.buttons&
                (SCE_CTRL_CROSS|SCE_CTRL_SQUARE|SCE_CTRL_CIRCLE|SCE_CTRL_TRIANGLE|
                 SCE_CTRL_LEFT|SCE_CTRL_RIGHT|SCE_CTRL_RTRIGGER|SCE_CTRL_LTRIGGER)))) {
                automatic=false;
                logmsg("takeover tick=%u",unsigned(session.timing().step));
            }
            if(session.timing().outcome!=RaceOutcome::running){
                if(audio_on)sound.set_suspended(true);
                ui.splash("FINISH    /    240SX","SELECT TO RESTART");
                continue;
            }
            credit+=std::min<Time>(delta,100000)*60;
            unsigned steps=0;
            while(credit>=1000000&&steps<6&&session.timing().outcome==RaceOutcome::running) {
                GamepadFrame pad{};
                if(automatic)pad=driver.sample(session);
                else if(!session.timing().step){
                    // A new pad latches held buttons. Prime it with one neutral sample.
                    pad.pads[0].connected=true;
                    pad.time_us=begin;
                }else pad=live_pad(hw,begin);
                const auto cpu_begin=now();
                require(race->simulate(pad,err)&&race->commit(err),err);
                const auto fx_begin=now();
                world->advance_particles(session);
                const auto sound_begin=now();
                if(audio_on)sound.on_tick(audio::race_audio_snapshot(session),race->audio_world_random());
                stats.logic+=fx_begin-cpu_begin;
                stats.effects+=sound_begin-fx_begin;
                stats.mix+=now()-sound_begin;
                steps++;credit-=1000000;
            }
            const auto s=now();
            require(world->frame(session,*frame,err),err);
            const auto w=frame->commands.width,h=frame->commands.height;
            build_race_hud_frame(session,atlas,w,h,instruments,true);
            if(atlas.map.valid)require(append_race_minimap(session,atlas,w,h,minimap,instruments),"minimap");
            const auto ready=now();
            drive::DrawingPass drawing;
            const auto reflected=gpu.start(frame->commands,drawing);
            const auto render=now();
            const auto calls=reflected+gpu.draw(frame->commands);
            const auto overlay_start=now();
            hud.draw(gpu,instruments.vertices.data(),instruments.quads,w,h,gpu.overlay_vertices());
            stats.overlay+=now()-overlay_start;
            stats.mirror+=render-ready;
            stats.refl+=reflected;stats.track+=unsigned(frame->track_draws);
            stats.fx+=gpu.quads();
            const auto& car=session.car();
            const auto& v=car.velocity;
            const int speed=int(std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z)*3.6+.5);
            char title[96]{};
            std::snprintf(title,sizeof title,"%s  /  240SX  %3d KM/H    %4.1f FPS    CPU %d  GPU %d    %u DRAWS",
                automatic?"AUTO":"DRIVE",speed,fps,c.cpu,c.gpu,calls);
            if(total<65)ui.show(title,"X DRIVE    /    START PAUSE    /    SELECT RESTART",448);
            drawing.finish();
            const auto end=now();
            vita2d_swap_buffers();
            const auto done=now();
            stats.sim+=s-begin;stats.scene+=ready-s;stats.issue+=end-ready;stats.queue+=done-end;
            stats.frames++;stats.ticks+=steps;stats.draws+=calls;
            stats.late+=delta>20000;stats.worst=std::max(stats.worst,delta);
            ++total;
            if(done-stats.start>=1000000) {
                stats.report(done,automatic,fps);
                c=Clocks{};stats=Stats{done};
                if(audio_on){
                    const auto audio_stats=sound.stats();
                    logmsg("sound mix_us=%u late=%llu missed=%llu",audio_stats.thread_us,
                        (unsigned long long)audio_stats.output_late,(unsigned long long)audio_stats.ring_underruns);
                }
                logmsg("car step=%u kmh=%d x=%.1f y=%.1f",unsigned(session.timing().step),speed,car.position.x,car.position.y);
            }
#ifdef DRIVE_BENCH
            if(session.timing().step>=1200){
                stats.report(done,automatic,fps);
                logmsg("finish ticks=%u frames=%u x=%.3f y=%.3f",unsigned(session.timing().step),total,car.position.x,car.position.y);
                return;
            }
#endif
#ifdef DRIVE_CAPTURE
            if(total==100||(session.timing().step>=1050&&total>100)){
                vita2d_wait_rendering_done();
                FILE* f=std::fopen(total==100?"ux0:data/nfsu/first.bin":"ux0:data/nfsu/moving.bin","wb");
                if(f){
                    std::vector<unsigned> pixels(960*544);
                    std::memcpy(pixels.data(),vita2d_get_current_fb(),pixels.size()*4);
                    for(unsigned y=0;y<544;y++)std::fwrite(pixels.data()+960*y,4,960,f);
                    std::fclose(f);
                }
            }
            if(session.timing().step>=1050&&total>100)return;
#endif
        }
    }
}
int run(SceSize,void*) {
    GameClock gpu_clock;
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    if(vita2d_init()!=1){logmsg("GXM init failed");return 1;}
    vita2d_set_clear_color(0xff100904);
    try {
        Panel ui;
        try{play(ui);}
        catch(const std::exception& e){
            logmsg("ERROR %s",e.what());
            for(unsigned i=0;i<500;i++){
                ui.splash("LOAD FAILED   /   UX0:DATA/NFSU/VITA.LOG",std::string(e.what()).substr(0,74));
                sceKernelDelayThread(20000);
            }
        }
    }catch(const std::exception& e){logmsg("ERROR %s",e.what());}
    vita2d_fini();
    logmsg("shutdown");
    return 0;
}
}
int main() {
    sceIoMkdir("ux0:data",0777);
    sceIoMkdir(data_root,0777);
    fp=std::fopen("ux0:data/nfsu/vita.log","w");
    journal.start();
    logmsg("Vita Drive");
    auto tid=sceKernelCreateThread("NFSU Drive",run,0x10000100,4*1024*1024,0,0,nullptr);
    logmsg("thread %d",tid);
    if(tid>=0){
        if(sceKernelStartThread(tid,0,nullptr)>=0)sceKernelWaitThreadEnd(tid,nullptr,nullptr);
        sceKernelDeleteThread(tid);
    }
    journal.stop();
    if(fp)std::fclose(fp);
    return 0;
}
