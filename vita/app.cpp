#ifdef NFSU_VITA_MOVERS
#include "../vita/physical_workers.h"
#endif
#include <switch.h>
#include <vita2d.h>
#include "nfsu/intro_movie.h"
#include <psp2/ime_dialog.h>
#include <psp2/io/stat.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/error.h>
#include <mutex>
#include <cstdarg>
#include <vector>
#include <psp2/touch.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <array>

extern "C" { unsigned int _newlib_heap_size_user=212*1024*1024; }
int vita_application(int,char**);
static int log_fd=-1;
// Count live loading pictures, including cancellation and early exit.
static std::atomic<unsigned> loading_screens{0};
void vita_loading_activity(bool begin) {
    if(begin)++loading_screens;
    else --loading_screens;
}
namespace {
// During gameplay and timed captures only the application supervisor
// writes log data. After timing, benchmark threads can also drain it.
constexpr unsigned log_capacity=16384;
// Extra space lets the supervisor append a loss count without a second
// write or consuming producer space.
char logs[2][log_capacity+64];
std::mutex log_lock;
unsigned filling=0,used=0,dropped=0;
void enqueue(const char* text,unsigned n){
    std::lock_guard<std::mutex> guard(log_lock);
    if(n>log_capacity-used){++dropped;return;}
    std::memcpy(logs[filling]+used,text,n);
    used+=n;
}
const char* pending=nullptr;
unsigned remaining=0;
bool drain_log(){
    while(remaining){
        const int written=sceIoWrite(log_fd,pending,remaining);
        if(written<=0)return false;
        pending+=written;remaining-=unsigned(written);
    }
    return true;
}
#ifdef DRIVE_BENCH
std::atomic<bool> capture_done{false};
std::mutex drain_lock;
#endif
void flush_log(){
#ifdef DRIVE_BENCH
    // After timing, the benchmark can tear down the whole application
    // before the next supervisor tick. Also drain on final report lines.
    std::lock_guard<std::mutex> writer(drain_lock);
#endif
    // Only one writer owns pending. Retry a failed partial write
    // at the next wakeup before releasing this buffer for reuse.
    if(!drain_log())return;
    unsigned block,n,lost;
    {
        std::lock_guard<std::mutex> guard(log_lock);
        block=filling;filling^=1;
        n=used;used=0;
        lost=dropped;dropped=0;
    }
    if(lost){
        const int size=std::snprintf(logs[block]+n,64,"VITA_LOG dropped=%u\n",lost);
        if(size>0&&size<64)n+=unsigned(size);
    }
    pending=logs[block];
    remaining=n;
    drain_log();
}
}
extern "C" int __wrap_printf(const char* fmt,...){
    va_list args;va_start(args,fmt);
    char msg[2048];
    // VitaSDK's printf consumes no argument for %zu. On ARMv7 size_t is
    // unsigned int. Translate the size fields before processing varargs.
    char spec[2048];
    size_t j=0;
    for(size_t i=0;fmt[i];i++){
        if(fmt[i]=='%'&&fmt[i+1]=='z'&&fmt[i+2]=='u'){
            if(j+2>=sizeof spec){va_end(args);return -1;}
            spec[j++]='%';spec[j++]='u';i+=2;
        }else{
            if(j+1>=sizeof spec){va_end(args);return -1;}
            spec[j++]=fmt[i];
        }
    }
    spec[j]=0;
    int n=std::vsnprintf(msg,sizeof msg,spec,args);va_end(args);
    if(log_fd>=0&&n>0){
        enqueue(msg,std::min<int>(n,sizeof msg-1));
#ifdef DRIVE_BENCH
        if(capture_done.load())flush_log();
#endif
    }
    return n;
}

namespace {
AppletHookCookie* hook=nullptr;
u64 last_poll=0;
std::atomic<unsigned> frames{0},limit{9300};
#ifdef DRIVE_RADIO_PROBE
unsigned radio_frames=0;
#endif
HidNpadCommonState parse(const SceCtrlData& raw) {
    HidNpadCommonState state{};
    auto bind=[&](unsigned mask,u64 out){if(raw.buttons&mask)state.buttons|=out;};
    bind(SCE_CTRL_CROSS,HidNpadButton_A);
    bind(SCE_CTRL_CIRCLE,HidNpadButton_B);
    bind(SCE_CTRL_TRIANGLE,HidNpadButton_X);
    bind(SCE_CTRL_SQUARE,HidNpadButton_Y);
    bind(SCE_CTRL_LTRIGGER,HidNpadButton_ZL);
    bind(SCE_CTRL_RTRIGGER,HidNpadButton_ZR);
    bind(SCE_CTRL_SELECT,HidNpadButton_Minus);
    bind(SCE_CTRL_START,HidNpadButton_Plus);
    bind(SCE_CTRL_LEFT,HidNpadButton_Left);
    bind(SCE_CTRL_RIGHT,HidNpadButton_Right);
    bind(SCE_CTRL_UP,HidNpadButton_Up);
    bind(SCE_CTRL_DOWN,HidNpadButton_Down);
    auto axis=[](int x){return x<127?(x-127)*32767/127:x>128?(x-128)*32767/127:0;};
    state.analog_stick_l={axis(raw.lx),-axis(raw.ly)};
    state.analog_stick_r={axis(raw.rx),-axis(raw.ry)};
    if(state.analog_stick_l.x<-16384)state.buttons|=HidNpadButton_StickLLeft;
    if(state.analog_stick_l.x>16384)state.buttons|=HidNpadButton_StickLRight;
    if(state.analog_stick_l.y>16384)state.buttons|=HidNpadButton_StickLUp;
    if(state.analog_stick_l.y<-16384)state.buttons|=HidNpadButton_StickLDown;
    state.attributes=HidNpadAttribute_IsConnected;
    state.sampling_number=raw.timeStamp;
    return state;
}
}

void appletHook(AppletHookCookie* c,void(*cb)(AppletHookType,void*),void* arg){hook=c;*c={cb,arg};}
void appletUnhook(AppletHookCookie* c){if(hook==c)hook=nullptr;}
bool appletMainLoop(){
    const auto t=armGetSystemTick();
    if(hook&&last_poll&&t>last_poll+2000000)hook->handle(AppletHookType_OnResume,hook->object);
    last_poll=t;
#ifdef DRIVE_CAPTURE
    if(frames>=limit)return false;
#endif
    return true;
}
void padUpdate(PadState* pad){
    u64 valid=~u64(0);
#ifndef DRIVE_CAPTURE
    constexpr u64 touch_mask=HidNpadButton_L|HidNpadButton_R|HidNpadButton_StickL|HidNpadButton_StickR;
    SceCtrlData raw{};
    if(sceCtrlPeekBufferPositive(0,&raw,1)>0)pad->now=parse(raw);
    else {pad->now={};valid=touch_mask;}
    SceTouchData touch{};
    if(sceTouchPeek(SCE_TOUCH_PORT_FRONT,&touch,1)<=0)valid&=~touch_mask;
    else
        for(unsigned i=0;i<touch.reportNum;++i){
            const auto& p=touch.report[i];
            if(p.y<260)pad->now.buttons|=p.x<960?HidNpadButton_L:HidNpadButton_R;
            if(p.y>850)pad->now.buttons|=p.x<960?HidNpadButton_StickL:HidNpadButton_StickR;
        }
#else
    pad->now={};
    pad->now.attributes=HidNpadAttribute_IsConnected;
    // An opening movie may drop frames to stay with the audio. Send Cross
    // on the first actual poll rather than waiting for its fourth present.
    static bool boot=true;
    const unsigned phase=frames.load()%50;
    pad->now.buttons=(boot||(phase>=4&&phase<=6))?HidNpadButton_A:0;
    boot=false;
#ifdef DRIVE_RADIO_PROBE
    // Exercise the same mapping and edge detector as physical buttons.
    SceCtrlData raw{};
    raw.lx=raw.ly=raw.rx=raw.ry=128;
    if(radio_frames>=80&&radio_frames<90)raw.buttons=SCE_CTRL_RIGHT;
    if(radio_frames>=180&&radio_frames<190)raw.buttons=SCE_CTRL_LEFT;
    pad->now.buttons|=parse(raw).buttons;
#endif
#endif
    pad->down=pad->edges.update(pad->now.buttons,valid);
}
size_t hidGetNpadStatesHandheld(HidNpadIdType,HidNpadCommonState* out,size_t capacity){
#ifdef DRIVE_CAPTURE
    return 0;
#else
    SceCtrlData sample[17]{};
    int count=sceCtrlPeekBufferPositive(0,sample,std::min<size_t>(17,capacity));
    if(count<=0)return 0;
    for(int i=0;i<count;++i)out[i]=parse(sample[i]);
    std::sort(out,out+count,[](const auto& a,const auto& b){return a.sampling_number>b.sampling_number;});
    return count;
#endif
}
void framebufferClose(Framebuffer* f){
    vita2d_wait_rendering_done();
    for(auto*& t:f->texture)if(t){vita2d_free_texture(static_cast<vita2d_texture*>(t));t=nullptr;}
}
int framebufferCreate(Framebuffer* f,int,unsigned w,unsigned h,int,int){
    f->w=w;f->h=h;
    for(auto*& slot:f->texture){
        auto* t=vita2d_create_empty_texture(w,h);
        if(!t){framebufferClose(f);return -1;}
        t->gxm_rtgt=nullptr;t->depth_UID=0;slot=t;
        vita2d_texture_set_filters(t,SCE_GXM_TEXTURE_FILTER_LINEAR,SCE_GXM_TEXTURE_FILTER_LINEAR);
    }
    return 0;
}
void* framebufferBegin(Framebuffer* f,u32* stride){
    auto* t=static_cast<vita2d_texture*>(f->texture[f->index]);
    *stride=vita2d_texture_get_stride(t);
    return vita2d_texture_get_datap(t);
}
void framebufferMovie(Framebuffer* f,const nfsu::MovieFrame& frame){
    // A movie may run for minutes with no controller activity. Touch
    // the display timer only while actually presenting video.
    static u64 next_tick=0;
    const auto now=armGetSystemTick();
    if(now>=next_tick){
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
        next_tick=now+3000000;
    }
    // Reuse the existing alternating allocations. The temporary descriptor
    // views packed Y, U, V planes. Do not change the owner's RGBA descriptor.
    auto* slot=static_cast<vita2d_texture*>(f->texture[f->index]);
    const auto w=frame.width,h=frame.height;
    if(!w||!h||!frame.display_width||!frame.display_height||w%16||h%16||w>1024||h>1024||
       frame.yuv.size()!=std::size_t(w)*h*3/2||
       frame.yuv.size()>std::size_t(vita2d_texture_get_stride(slot))*f->h)
        throw std::runtime_error("movie texture dimensions");
    auto* pixels=vita2d_texture_get_datap(slot);
    vita2d_texture view=*slot;
    if(sceGxmTextureInitLinear(&view.gxm_tex,pixels,SCE_GXM_TEXTURE_FORMAT_YUV420P3_CSC0,w,h,1)<0)
        throw std::runtime_error("movie texture format");
    vita2d_texture_set_filters(&view,SCE_GXM_TEXTURE_FILTER_LINEAR,SCE_GXM_TEXTURE_FILTER_LINEAR);
    // A burst of late frames must not overwrite a surface still being read.
    vita2d_wait_rendering_done();
    std::memcpy(pixels,frame.yuv.data(),frame.yuv.size());
    const float scale=std::min(960.f/frame.display_width,544.f/frame.display_height);
    const float dw=scale*frame.display_width,dh=scale*frame.display_height;
    const auto clear=vita2d_get_clear_color();
    vita2d_set_clear_color(0xff000000);
    vita2d_start_drawing();vita2d_clear_screen();
    vita2d_draw_texture_scale(&view,(960.f-dw)*.5f,(544.f-dh)*.5f,dw/w,dh/h);
    vita2d_end_drawing();vita2d_swap_buffers();
    vita2d_set_clear_color(clear);
    f->index^=1;
    vita_presented();
}
void framebufferEnd(Framebuffer* f){
    auto* t=static_cast<vita2d_texture*>(f->texture[f->index]);
    vita2d_start_drawing();vita2d_clear_screen();
    vita2d_draw_texture_scale(t,0,0,960.f/f->w,544.f/f->h);
    vita2d_end_drawing();vita2d_swap_buffers();vita_presented();
    f->index^=1;
}
int swkbdShow(SwkbdConfig* c,char* out,size_t bytes){
#ifdef DRIVE_CAPTURE
    std::snprintf(out,bytes,"DriveTest");
    return 0;
#else
    SceWChar16 title[128]{},initial[32]{},result[32]{};
    std::copy_n(c->title.begin(),std::min<size_t>(127,c->title.size()),title);
    std::copy_n(c->initial.begin(),std::min<size_t>(c->max,c->initial.size()),initial);
    SceImeDialogParam cfg;
    sceImeDialogParamInit(&cfg);
    cfg.title=title;cfg.initialText=initial;cfg.inputTextBuffer=result;
    cfg.maxTextLength=c->max;cfg.dialogMode=SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
    if(sceImeDialogInit(&cfg)<0)return VitaImeFailed;
    while(sceImeDialogGetStatus()==SCE_COMMON_DIALOG_STATUS_RUNNING){
        vita2d_start_drawing();vita2d_clear_screen();vita2d_end_drawing();
        vita2d_common_dialog_update();vita2d_swap_buffers();
    }
    SceImeDialogResult r{};
    const auto rc=sceImeDialogGetResult(&r);sceImeDialogTerm();
    if(rc<0)return VitaImeFailed;
    if(r.button!=SCE_IME_DIALOG_BUTTON_ENTER)return VitaImeCancelled;
    size_t n=0;
    while(n<c->max&&n+1<bytes&&result[n]){
        if(result[n]>127)return VitaImeInvalid;
        out[n]=static_cast<char>(result[n]);++n;
    }
    out[n]=0;
    return n&&(!c->check||c->check(out,bytes)==SwkbdTextCheckResult_OK)?0:VitaImeInvalid;
#endif
}
#ifdef DRIVE_RADIO_PROBE
void vita_radio_frame(const char* title){
    static std::string current;
    ++radio_frames;
    if(title&&current!=title){
        current=title;
        std::printf("VITA_RADIO frame=%u song=%s\n",radio_frames,title);
    }
}
#endif
void vita_test_complete(){
#ifdef DRIVE_BENCH
    capture_done=true;
    flush_log();
    limit=frames+1;
#else
    limit=frames+120;
#endif
}
void vita_presented(){
    const unsigned frames=++::frames;
#ifdef DRIVE_BENCH
#ifdef DRIVE_MENU_BENCH
    if(frames==100){
        vita2d_wait_rendering_done();
        if(FILE* fp=std::fopen("ux0:data/nfsu/vita-menu.bin","wb")){
            std::fwrite(vita2d_get_current_fb(),1,960*544*4,fp);
            std::fclose(fp);
        }
    }
#endif
    if(frames<=24||frames==50||frames==150||frames==300||frames%500==0){
        std::printf("VITA_STEP present=%u t=%u\n",frames,unsigned(armGetSystemTick()));
    }
#endif
#if defined(DRIVE_CAPTURE) && !defined(DRIVE_BENCH)
    if(frames==8||(frames<=600&&frames%50==0)||frames==154||frames%1000==0){
        vita2d_wait_rendering_done();
        char name[100]{};
        std::snprintf(name,sizeof name,"ux0:data/nfsu/vita-%04u.bin",frames);
        int f=sceIoOpen(name,SCE_O_CREAT|SCE_O_WRONLY|SCE_O_TRUNC,0666);
        if(f>=0){
            std::vector<unsigned> copy(960*544);
            std::memcpy(copy.data(),vita2d_get_current_fb(),copy.size()*4);
            for(unsigned y=0;y<544;y++)
                if(sceIoWrite(f,copy.data()+960*y,3840)!=3840)break;
            sceIoClose(f);
        }
        std::printf("snapshot %u\n",frames);std::fflush(stdout);
    }
#endif
}

namespace {
int run(SceSize,void*){
    // Request an application clock only through the user-mode power API.
    // Keep existing higher settings and leave an external override alone.
    const int cpu=scePowerGetArmClockFrequency();
#ifdef DRIVE_KEEP_CPU
    const bool cpu_changed=false;
#else
    const bool cpu_changed=cpu>0&&cpu<444&&scePowerSetArmClockFrequency(444)>=0;
#endif
    const int gpu=scePowerGetGpuClockFrequency();
    const bool restore=gpu>0&&gpu<222&&scePowerSetGpuClockFrequency(222)>=0;
    int rc=1;
#ifdef DRIVE_MSAA
    const int started=vita2d_init_advanced_with_msaa(1024*1024,SCE_GXM_MULTISAMPLE_2X);
    std::printf("VITA_MSAA samples=%u\n",2u);
#else
    const int started=vita2d_init();
#endif
    if(started==1){
        vita2d_set_clear_color(0xff100904);
        sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT,SCE_TOUCH_SAMPLING_STATE_START);
        char program[]="vita";
#if defined(DRIVE_BENCH) && !defined(DRIVE_MENU_BENCH)
        char live[]="--live";
        char* args[]={program,live,nullptr};
#else
        char* args[]={program,nullptr};
#endif
#ifdef NFSU_VITA_MOVERS
        nfsu::VitaMoverPool movers;
#endif
        try{ rc=vita_application(int(sizeof(args)/sizeof(*args))-1,args); }
        catch(const std::exception& e){ std::printf("ERROR %s\n",e.what()); }
        sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT,SCE_TOUCH_SAMPLING_STATE_STOP);
        vita2d_fini();
    }
    if(restore&&scePowerGetGpuClockFrequency()==222)scePowerSetGpuClockFrequency(gpu);
    if(cpu_changed&&scePowerGetArmClockFrequency()==444)scePowerSetArmClockFrequency(cpu);
    std::printf("VITA_CLOCK exit cpu=%d initial=%d gpu=%d initial=%d\n",
        scePowerGetArmClockFrequency(),cpu,scePowerGetGpuClockFrequency(),gpu);
    std::printf("shutdown rc=%d frames=%u\n",rc,frames.load());std::fflush(stdout);
    return rc;
}
}
int main(){
    sceIoMkdir("ux0:data",0777);sceIoMkdir("ux0:data/nfsu",0777);
#ifdef DRIVE_CAPTURE
    sceIoMkdir("ux0:data/nfsu-vita-test",0777);
#endif
    sceIoMkdir(NFSU_USER_PATH "nfsu-saves",0777);
    log_fd=sceIoOpen("ux0:data/nfsu/vita-game.log",SCE_O_WRONLY|SCE_O_CREAT|SCE_O_TRUNC,0666);
    const auto id=sceKernelCreateThread("Vita Drive",run,0x10000100,6*1024*1024,0,1<<16,nullptr);
    if(id<0)return 1;
    int result=1;
    if(sceKernelStartThread(id,0,nullptr)>=0){
#ifdef DRIVE_BENCH
        auto next_report=armGetSystemTick()+3000000;
        sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
#else
        u64 next_load_tick=0;
#endif
        for(;;){
            unsigned timeout=500000;
            const int rc=sceKernelWaitThreadEnd(id,&result,&timeout);
            flush_log();
            if(!rc)break;
            if(unsigned(rc)!=unsigned(SCE_KERNEL_ERROR_WAIT_TIMEOUT)){
                nfsu::vita_wait_for_exit(id,&result);break;
            }
#ifndef DRIVE_BENCH
            if(loading_screens.load()!=0 && armGetSystemTick()>=next_load_tick){
                sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
                next_load_tick=armGetSystemTick()+3000000;
            }
#else
            if(armGetSystemTick()<next_report)continue;
            next_report=armGetSystemTick()+3000000;
            sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
            SceKernelThreadInfo t{};t.size=sizeof t;
            if(sceKernelGetThreadInfo(id,&t)<0){nfsu::vita_wait_for_exit(id,&result);break;}
            std::printf("VITA_LIVE t=%u run=%u status=%x wait=%u gpu=%d cpu=%d\n",
                unsigned(armGetSystemTick()),unsigned(t.runClocks),unsigned(t.status),unsigned(t.waitType),
                scePowerGetGpuClockFrequency(),scePowerGetArmClockFrequency());
#endif
        }
    }
    flush_log();
    sceKernelDeleteThread(id);
    if(log_fd>=0)sceIoClose(log_fd);
    return result;
}
