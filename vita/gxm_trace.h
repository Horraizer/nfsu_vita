#pragma once
#ifdef DRIVE_GXM_TRACE
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <cstdio>
#include <cstring>

namespace drive {
// Use independent populations for pass totals and draw-level sampling.
// A timestamp charges the preceding span. The detailed population pays
// for the timer calls. Never compare its elapsed time with an untraced VPK.
class GxmTrace {
public:
    enum Pass { aliases, cube, mirror, particles, begin, scene, hud, end, passes };
    enum Step { select, classify, batch, bind, stream, uniforms, body,
                draw, skin, composite, steps };
private:
    unsigned pass_us_[passes]{},step_us_[steps]{},hits_[steps]{};
    unsigned stamp_=0,last_=0,plain_=0,sampled_=0,ns_=0,plain_us_=0,run_us_=0;
    unsigned start_=0,thread_=0,busy_wall_=0,previous_=0,pairs_=0;
    bool detail_=false,active_=false;
    SceUID worker_=-1;
    static unsigned running(SceUID tid){
        SceKernelThreadInfo info{};
        info.size=sizeof info;
        // A synchronous presentation also runs simulation on the caller.
        // Only the dedicated worker has an idle wait between submissions.
        if(sceKernelGetThreadInfo(tid,&info)<0||std::strcmp(info.name,"DriveGXM"))return 0;
        return unsigned(info.runClocks);
    }
public:
    void frame(unsigned interval){
        active_=interval!=0;
        detail_=active_&&interval%12==6;
        if(!active_){thread_=0;return;}
        // The OS can defer charging runClocks until a context switch.
        // Compare consecutive worker wakeups, spanning the semaphore
        // sleep. CPU includes bookkeeping and the prior buffer swap.
        const SceUID tid=sceKernelGetThreadId();
        const unsigned current=running(tid);
        if(tid==worker_&&thread_&&current){
            run_us_+=current-thread_;
            busy_wall_+=previous_;
            ++pairs_;
        }
        thread_=current;worker_=tid;
        start_=stamp_=last_=sceKernelGetProcessTimeLow();
    }
    void mark(Step step){
        if(!detail_)return;
        const unsigned now=sceKernelGetProcessTimeLow();
        step_us_[step]+=now-last_;
        ++hits_[step];
        last_=now;
    }
    void pass(Pass id){
        if(!active_)return;
        const unsigned now=sceKernelGetProcessTimeLow();
        if(!detail_)pass_us_[id]+=now-stamp_;
        last_=stamp_=now;
    }
    void finish(){
        if(!active_)return;
        pass(end);
        previous_=stamp_-start_;
        if(detail_){++ns_;sampled_+=previous_;}
        else{++plain_;plain_us_+=previous_;}
    }
    void report(unsigned frame){
        std::printf("VITA_BUSY f=%u n=%u record=%u thread=%u\n",frame,pairs_,busy_wall_,run_us_);
        std::printf("VITA_PASS f=%u n=%u us=%u aliases=%u cube=%u mirror=%u particles=%u begin=%u scene=%u hud=%u end=%u\n",
            frame,plain_,plain_us_,pass_us_[aliases],pass_us_[cube],pass_us_[mirror],
            pass_us_[particles],pass_us_[begin],pass_us_[scene],pass_us_[hud],pass_us_[end]);
        std::printf("VITA_DETAIL f=%u n=%u us=%u select=%u classify=%u batch=%u bind=%u stream=%u uniforms=%u body=%u draw=%u skin=%u composite=%u\n",
            frame,ns_,sampled_,step_us_[select],step_us_[classify],step_us_[batch],step_us_[bind],
            step_us_[stream],step_us_[uniforms],step_us_[body],step_us_[draw],step_us_[skin],step_us_[composite]);
        std::printf("VITA_HITS f=%u select=%u classify=%u batch=%u bind=%u stream=%u uniforms=%u body=%u draw=%u skin=%u composite=%u\n",
            frame,hits_[select],hits_[classify],hits_[batch],hits_[bind],hits_[stream],
            hits_[uniforms],hits_[body],hits_[draw],hits_[skin],hits_[composite]);
        *this=GxmTrace{};
    }
};
}
#define VITA_STEP(id) trace.mark(drive::GxmTrace::id)
#define VITA_PASS(id) trace.pass(drive::GxmTrace::id)
#else
#define VITA_STEP(id) ((void)0)
#define VITA_PASS(id) ((void)0)
#endif
