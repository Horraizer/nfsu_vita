#pragma once
// Platform interface used by the common race application.
#include "../input_edges.h"
#include <psp2/ctrl.h>
#include <psp2/power.h>
#include "../thread_exit.h"
#include <psp2/kernel/processmgr.h>
#include <cstdint>
#include <cstddef>
#include <string>
#define NFSU_DATA_PATH "ux0:data/"
#define NFSU_BUNDLE_PATH "app0:"
#ifdef DRIVE_CAPTURE
#define NFSU_USER_PATH "ux0:data/nfsu-vita-test/"
#else
#define NFSU_USER_PATH "ux0:data/"
#endif
using u8=std::uint8_t;using u16=std::uint16_t;using u32=std::uint32_t;
using s32=std::int32_t;using u64=std::uint64_t;using s64=std::int64_t;
inline bool R_FAILED(int status){return status<0;}
inline bool R_SUCCEEDED(int status){return status>=0;}
inline u64 armGetSystemTick(){return sceKernelGetProcessTimeWide();}
inline u64 armTicksToNs(u64 t){return t*1000;}
inline u64 armNsToTicks(u64 t){return t/1000;}
inline void svcSleepThread(s64 n){if(n>0)sceKernelDelayThread((n+999)/1000);}
enum { InfoType_TotalMemorySize, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE };
inline int svcGetInfo(u64*,int,int,int){return -1;}
inline int svcGetCurrentProcessorNumber(){return 0;} // Application thread pinned on core zero.
inline int threadGetCurHandle(){return sceKernelGetThreadId();}
inline int svcSetThreadCoreMask(int id,int,u64 mask){return sceKernelChangeThreadCpuAffinityMask(id,int(mask<<16));}
inline int svcSetThreadPriority(int id,int p){return sceKernelChangeThreadPriority(id,0x10000100+p-0x30);}
struct Thread { int id=-1;void (*fn)(void*)=nullptr;void* ctx=nullptr; };
inline int threadCreate(Thread* t,void(*fn)(void*),void* ctx,void*,unsigned size,int pr,int core){
    t->fn=fn;t->ctx=ctx;
    t->id=sceKernelCreateThread("GarageAssets",[](SceSize,void* p){
        Thread* job=*static_cast<Thread**>(p);job->fn(job->ctx);return 0;
    },0x10000100+pr-0x30,size,0,1<<(core+16),nullptr);
    return t->id<0?t->id:0;
}
inline int threadStart(Thread* t){return sceKernelStartThread(t->id,sizeof(t),&t);}
inline void threadWaitForExit(Thread* t){nfsu::vita_wait_for_exit(t->id);}
inline void threadClose(Thread* t){sceKernelDeleteThread(t->id);t->id=-1;}
enum AppletHookType { AppletHookType_OnResume,AppletHookType_OnFocusState };
struct AppletHookCookie { void (*handle)(AppletHookType,void*)=nullptr;void* object=nullptr; };
void appletHook(AppletHookCookie*,void(*)(AppletHookType,void*),void*);
void appletUnhook(AppletHookCookie*);
bool appletMainLoop();
enum {AppletFocusState_InFocus,AppletOperationMode_Console};
inline int appletGetOperationMode(){return 0;}
inline int appletGetFocusState(){return AppletFocusState_InFocus;}

enum { JOYSTICK_MAX=32767, HidNpadAttribute_IsConnected=1 };
enum { HidNpadStyleTag_NpadHandheld=2,HidNpadStyleTag_NpadGc=32,HidNpadStyleTag_NpadJoyRight=16,HidNpadStyleTag_NpadFullKey=1 };
enum HidNpadIdType { HidNpadIdType_No1,HidNpadIdType_Handheld=32 };
enum : u64 {
    HidNpadButton_A=1ULL<<0,
    HidNpadButton_B=1ULL<<1,
    HidNpadButton_X=1ULL<<2,
    HidNpadButton_Y=1ULL<<3,
    HidNpadButton_StickL=1ULL<<4,
    HidNpadButton_StickR=1ULL<<5,
    HidNpadButton_L=1ULL<<6,
    HidNpadButton_R=1ULL<<7,
    HidNpadButton_ZL=1ULL<<8,
    HidNpadButton_ZR=1ULL<<9,
    HidNpadButton_Plus=1ULL<<10,
    HidNpadButton_Minus=1ULL<<11,
    HidNpadButton_Left=1ULL<<12,
    HidNpadButton_Up=1ULL<<13,
    HidNpadButton_Right=1ULL<<14,
    HidNpadButton_Down=1ULL<<15,
    HidNpadButton_StickLLeft=1ULL<<16,
    HidNpadButton_StickLUp=1ULL<<17,
    HidNpadButton_StickLRight=1ULL<<18,
    HidNpadButton_StickLDown=1ULL<<19
};
struct HidAnalogStickState { s32 x=0,y=0; };
struct HidNpadCommonState {
    u64 sampling_number=0,buttons=0;
    HidAnalogStickState analog_stick_l,analog_stick_r;
    u32 attributes=0;
};
struct PadState { HidNpadCommonState now{}; u64 down=0; drive::InputEdges edges; };
void padUpdate(PadState*);
#ifdef DRIVE_RADIO_PROBE
void vita_radio_frame(const char*);
#endif
size_t hidGetNpadStatesHandheld(HidNpadIdType,HidNpadCommonState*,size_t);
inline void padConfigureInput(int,u32){sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);}
inline void padInitializeDefault(PadState* p){*p={};}
inline bool padIsConnected(const PadState* p){return p->now.attributes!=0;}
inline bool padIsHandheld(const PadState*){return true;}
inline u32 padGetStyleSet(const PadState*){return HidNpadStyleTag_NpadHandheld;}
inline u64 padGetButtonsDown(const PadState* p){return p->down;}
inline u64 padGetButtons(const PadState* p){return p->now.buttons;}
inline HidAnalogStickState padGetStickPos(const PadState* p,int i){return i?p->now.analog_stick_r:p->now.analog_stick_l;}

struct Framebuffer { void* texture[2]{};unsigned index=0,w=0,h=0; };
enum {PIXEL_FORMAT_RGBA_8888};
inline int nwindowGetDefault(){return 0;}
int framebufferCreate(Framebuffer*,int,unsigned,unsigned,int,int);
inline int framebufferMakeLinear(Framebuffer*){return 0;}
void framebufferClose(Framebuffer*);
void* framebufferBegin(Framebuffer*,u32*);
void framebufferEnd(Framebuffer*);
namespace nfsu {struct MovieFrame;}
void framebufferMovie(Framebuffer*,const nfsu::MovieFrame&);
void vita_loading_activity(bool begin);
enum {VitaImeCancelled=-1,VitaImeFailed=-2,VitaImeInvalid=-3};
enum SwkbdTextCheckResult {SwkbdTextCheckResult_OK,SwkbdTextCheckResult_Bad};
struct SwkbdConfig {
    std::string title,initial;
    unsigned max=12;
    SwkbdTextCheckResult(*check)(char*,size_t)=nullptr;
};
inline int swkbdCreate(SwkbdConfig*,int){return 0;}
inline void swkbdConfigMakePresetDefault(SwkbdConfig*){}
inline void swkbdConfigSetHeaderText(SwkbdConfig* c,const char* v){c->title=v;}
inline void swkbdConfigSetSubText(SwkbdConfig*,const char*){}
inline void swkbdConfigSetGuideText(SwkbdConfig*,const char*){}
inline void swkbdConfigSetInitialText(SwkbdConfig* c,const char* v){c->initial=v;}
inline void swkbdConfigSetOkButtonText(SwkbdConfig*,const char*){}
inline void swkbdConfigSetStringLenMin(SwkbdConfig*,int){}
inline void swkbdConfigSetStringLenMax(SwkbdConfig* c,int n){c->max=n;}
inline void swkbdConfigSetTextCheckCallback(SwkbdConfig* c,SwkbdTextCheckResult(*fn)(char*,size_t)){c->check=fn;}
int swkbdShow(SwkbdConfig*,char*,size_t);
inline void swkbdClose(SwkbdConfig*){}
void vita_presented();
void vita_test_complete();
