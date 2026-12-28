#pragma once
#include "menu_job.h"
#include <switch.h>
#include <atomic>

namespace nfsu {
// Roster construction is synchronous and owns thread-local load state.
// Only peek at START here. The caller acts on it after the grid returns.
// The job is last so it joins before its flags die, even on exceptions.
class VitaGridCancel {
    std::atomic<bool> stop_{false};
    PadState& pad_;
    bool pressed_=false;
    bool released_=false;
    VitaMenuJob watcher_;
public:
    explicit VitaGridCancel(PadState& pad)
        :pad_(pad),watcher_(2,[this,edges=pad.edges](std::string&) mutable {
            while(!stop_.load(std::memory_order_relaxed)){
                SceCtrlData raw{};
                if(sceCtrlPeekBufferPositive(0,&raw,1)>0){
                    const auto start=(raw.buttons&SCE_CTRL_START)?u64(HidNpadButton_Plus):u64(0);
                    if(!start)released_=true;
                    if(edges.update(start,HidNpadButton_Plus)){
                        pressed_=true;
                        break;
                    }
                }
                sceKernelDelayThread(8000);
            }
            return true;
        },false,32*1024){}
    // A failed grid load also returns to the menu. Consume the sampled
    // press on unwind without replacing the original exception.
    ~VitaGridCancel(){finish();}
    bool finish() noexcept {
        stop_.store(true,std::memory_order_relaxed);
        if(!watcher_.finish())return false;
        // Only the owner updates its edge history, after the watcher joins.
        // Consume START through the next valid release. Other buttons and
        // failed samples must not cause a fresh menu Back edge.
        if(pressed_||released_)
            pad_.edges.update(pressed_?u64(HidNpadButton_Plus):0,HidNpadButton_Plus);
        const bool cancel=pressed_;
        pressed_=released_=false;
        return cancel;
    }
};
} // namespace nfsu
