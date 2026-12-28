#pragma once
#include "input_edges.h"
#include "menu_job.h"
#include <psp2/kernel/threadmgr.h>
#include <vector>
using u64=std::uint64_t;
constexpr u64 HidNpadButton_Plus=1ULL<<10;
constexpr int SCE_CTRL_START=8;
struct PadState {drive::InputEdges edges;u64 down=0;};
struct SceCtrlData {int buttons=0;};
namespace mock {
inline std::vector<int> samples;
inline std::atomic<unsigned> polls{0};
inline unsigned ui_polls=0,sleeps=0;
}
inline int sceCtrlPeekBufferPositive(int,SceCtrlData* data,int){
    const unsigned i=mock::polls++;
    if(i>=mock::samples.size())return 0;
    data->buttons=mock::samples[i];
    return data->buttons<0?-1:1;
}
inline bool appletMainLoop(){return mock::ui_polls<5;}
inline void padUpdate(PadState* pad){pad->down=++mock::ui_polls==3?HidNpadButton_Plus:0;}
inline u64 padGetButtonsDown(const PadState* pad){return pad->down;}
inline void svcSleepThread(std::int64_t ns){assert(ns>0);++mock::sleeps;}
