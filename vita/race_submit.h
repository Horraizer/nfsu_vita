#pragma once
#include "deko_renderer.h"
#include <psp2/kernel/cpu.h>
#include "thread_exit.h"
#include <atomic>
#include <cstdlib>
#include <stdexcept>
#include <cstdio>
#ifdef DRIVE_CITY
#include "frame_page.h"
#include "nfsu/section_worker.h"
#endif

namespace nfsu {
// One in-flight presentation. The renderer borrows the HUD and song
// card until drain. With two scene pages it releases dynamic scene inputs
// after static encoding, without queuing another frame of input lag.
class VitaRaceSubmit {
    DekoRenderer& renderer_;
    SceUID thread_=-1,work_=-1,done_=-1;
#ifdef DRIVE_CITY
    VitaFramePage page_;
    std::unique_ptr<SectionWorker> copier_;
    SceUID copied_=-1;
    const RecordedCommands* live_=nullptr;
    bool copying_=false;
    std::atomic<bool> captured_{false};
#endif
#ifdef DRIVE_SCENE_LEAD
    // One token per borrowed scene. Only the owner changes pending_.
    // A failed present before release must also wake the owner.
    SceUID scene_gate_=-1;
    bool pending_=false;
    std::atomic<bool> reusable_{false};
    void record_scene(){
        bool released=false;
        const auto release=[&]{
            reusable_.store(true,std::memory_order_release);
            released=true;
            signal(scene_gate_);
        };
        try{
            ok_=renderer_.present_vita(failure_,&measured_,hud_,card_,release);
        }catch(const std::exception& e){
            ok_=false;failure_=e.what();
        }
        if(!released){
            reusable_.store(false,std::memory_order_release);
            signal(scene_gate_);
        }
    }
#endif
    // Both threads are native kernel threads. The semaphores carry wakeups;
    // the atomic transitions publish the borrowed inputs and finished result.
    enum State { idle,ready,stop };
    std::atomic<State> state_{idle};
    bool ok_=true;
    const RaceHudFrame* hud_=nullptr;
    const FrontendUiFrame* card_=nullptr;
    std::string failure_;
    DekoPresentTiming measured_{};
    u64 completed_=0;
    bool issued_=false;
#ifdef DRIVE_BENCH
    unsigned sent_=0,waits_=0;
#ifdef DRIVE_CITY
    u64 copied_us_=0,page_wait_us_=0;
    unsigned copies_=0;
#endif
    u64 stall_=0;
#endif
    static void signal(SceUID gate){
        // A valid one-slot semaphore cannot overflow with this handoff.
        if(sceKernelSignalSema(gate,1)<0)std::terminate();
    }
    static void wait(SceUID gate){
        if(sceKernelWaitSema(gate,1,nullptr)<0)std::terminate();
    }
    static int worker(SceSize,void* arg){
        auto& self=**static_cast<VitaRaceSubmit**>(arg);
#ifdef DRIVE_BENCH
        std::printf("VITA_PIPE worker id=%d\n",int(sceKernelGetThreadId()));
        bool first=true;
#endif
        for(;;){
            wait(self.work_);
            if(self.state_.load(std::memory_order_acquire)==stop)return 0;
#ifdef DRIVE_BENCH
            if(first)std::printf("VITA_PIPE draw start_us=%u\n",unsigned(armGetSystemTick()));
#endif
            self.ok_=true;
#ifdef DRIVE_CITY
            if(self.live_)self.parallel_frame();
            else
#elif defined(DRIVE_SCENE_LEAD)
            if(self.pending_)self.record_scene();
            else
#endif
                self.ok_=self.renderer_.present(self.failure_,&self.measured_,nullptr,self.hud_,self.card_);
            self.completed_=armGetSystemTick();
#ifdef DRIVE_BENCH
            if(first)std::printf("VITA_PIPE draw end_us=%u\n",unsigned(self.completed_));
            first=false;
#endif
            self.state_.store(idle,std::memory_order_release);
            signal(self.done_);
        }
    }
#ifdef DRIVE_CITY
    void parallel_frame(){
        // CPU2 snapshots the mutable tail while CPU1 consumes the original
        // cube, puddle, particle atlas and static track lists. The scene
        // owner is released only after BOTH readers finish.
        const RecordedCommands* tail=nullptr;
        auto capture=[&]{
#ifdef DRIVE_BENCH
            const auto begin=armGetSystemTick();
#endif
            try{tail=&page_.capture(*live_);}catch(...){tail=nullptr;}
#ifdef DRIVE_BENCH
            copied_us_+=armGetSystemTick()-begin;
            ++copies_;
#endif
        };
        bool sent=false;
        const auto publish=[&](bool ok){
            captured_.store(ok,std::memory_order_release);
            signal(copied_);sent=true;
        };
        try{
            SectionWorker::Pending job(copier_.get(),capture);
            if(!job.active())capture();
            auto release=[&]()->const RecordedCommands&{
                job.finish();
                // The main GXM scene is already open. If the copy ran
                // out of memory, draw the original tail and keep both
                // pages pinned until present returns. Never skip EndScene.
                if(!tail)return *live_;
                publish(true);
                return *tail;
            };
            ok_=renderer_.update(*live_,failure_)&&
                renderer_.present_vita(failure_,&measured_,hud_,card_,release);
        }catch(const std::exception& e){
            ok_=false;failure_=e.what();
        }
        if(!sent)publish(false);
    }
#endif
    void join_job(){
        if(!issued_)return;
#if defined(DRIVE_CITY) || defined(DRIVE_SCENE_LEAD)
        begin_scene();
#endif
#ifdef DRIVE_BENCH
        const auto start=armGetSystemTick();
        if(state_.load(std::memory_order_relaxed)==ready)++waits_;
#endif
        wait(done_);
        if(state_.load(std::memory_order_acquire)!=idle)std::terminate();
        issued_=false;
#ifdef DRIVE_BENCH
        stall_+=armGetSystemTick()-start;
#endif
    }
public:
    VitaRaceSubmit(DekoRenderer& renderer,bool active):renderer_(renderer){
        if(!active)return;
#ifdef DRIVE_CITY
        copier_=std::make_unique<SectionWorker>(SectionWorker::Job::road);
        copied_=sceKernelCreateSema("VitaSceneCopy",0,0,1,nullptr);
#endif
#ifdef DRIVE_SCENE_LEAD
        scene_gate_=sceKernelCreateSema("VitaSceneRead",0,0,1,nullptr);
#endif
        work_=sceKernelCreateSema("VitaGxmWork",0,0,1,nullptr);
        done_=sceKernelCreateSema("VitaGxmDone",0,0,1,nullptr);
        if(work_>=0&&done_>=0)
            thread_=sceKernelCreateThread("DriveGXM",worker,0x10000100,256*1024,0,
                                      SCE_KERNEL_CPU_MASK_USER_1,nullptr);
        if(thread_>=0){
            auto* p=this;
            if(sceKernelStartThread(thread_,sizeof p,&p)<0){
                sceKernelDeleteThread(thread_);thread_=-1;
            }
        }
        std::printf("VITA_PIPE render_thread=%d\n",int(thread_>=0));
    }
#ifdef DRIVE_TRACK_LEAD
    void start_track(const RecordedCommands& c) {
        // A released scene has no remaining readers of the track job.
        if(thread_<0)return;
#ifdef DRIVE_SCENE_LEAD
        if(issued_&&(pending_||!reusable_.load(std::memory_order_acquire)))return;
#else
        if(issued_)return;
#endif
        renderer_.start_track(c);
    }
#endif
    ~VitaRaceSubmit(){
        if(thread_>=0){
            join_job();
            state_.store(stop,std::memory_order_release);
            signal(work_);
            vita_wait_for_exit(thread_);
            sceKernelDeleteThread(thread_);
        }
#ifdef DRIVE_CITY
        if(copied_>=0)sceKernelDeleteSema(copied_);
#endif
#ifdef DRIVE_TRACK_LEAD
        // Includes exceptions after publication but before present().
        renderer_.cancel_track();
#endif
#ifdef DRIVE_SCENE_LEAD
        if(scene_gate_>=0)sceKernelDeleteSema(scene_gate_);
#endif
        if(work_>=0)sceKernelDeleteSema(work_);
        if(done_>=0)sceKernelDeleteSema(done_);
#ifdef DRIVE_BENCH
#ifdef DRIVE_CITY
        std::printf("VITA_PAGES copied=%u us=%llu wait_us=%llu\n",copies_,
                    (unsigned long long)copied_us_,(unsigned long long)page_wait_us_);
#endif
        std::printf("VITA_PIPE submitted=%u waits=%u stall_us=%u\n",sent_,waits_,unsigned(stall_));
#endif
    }
    u64 drain(DekoPresentTiming& timing){
        if(!issued_)return 0;
        join_job();
        if(!ok_)throw std::runtime_error(failure_);
#ifdef DRIVE_CITY
        // The mutable page is current again even if no step is due.
        if(live_&&!renderer_.update(*live_,failure_))throw std::runtime_error(failure_);
        live_=nullptr;
#endif
        timing=measured_;
        return completed_;
    }
    bool queued() const {return issued_;}
#ifdef DRIVE_SCENE_LEAD
    bool begin_scene(){
        if(!pending_)return false;
#ifdef DRIVE_BENCH
        const auto start=armGetSystemTick();
#endif
        wait(scene_gate_);
#ifdef DRIVE_BENCH
        stall_+=armGetSystemTick()-start;
#endif
        pending_=false;
        return reusable_.load(std::memory_order_acquire);
    }
#elif defined(DRIVE_CITY)
    bool begin_scene(){
        if(!copying_)return false;
#ifdef DRIVE_BENCH
        const auto begin=armGetSystemTick();
#endif
        wait(copied_);
#ifdef DRIVE_BENCH
        const auto elapsed=armGetSystemTick()-begin;
        page_wait_us_+=elapsed;stall_+=elapsed;
#endif
        copying_=false;
        return captured_.load(std::memory_order_acquire);
    }
#endif
    bool present(const RecordedCommands& commands,bool overlap,std::string& error,DekoPresentTiming& timing,
                 const RaceHudFrame* hud,const FrontendUiFrame* card){
        if(thread_<0||!overlap){
#ifdef DRIVE_CITY
            if(!renderer_.update(commands,error))return false;
#endif
            return renderer_.present(error,&timing,nullptr,hud,card);
        }
        if(issued_)throw std::logic_error("Vita frame was not consumed");
#ifdef DRIVE_CITY
        copying_=copied_>=0&&commands.borrowed()&&commands.race_environment;
        live_=copying_?&commands:nullptr;
        if(!copying_&&!renderer_.update(commands,error))return false;
#else
        (void)commands;
#endif
#ifdef DRIVE_SCENE_LEAD
        reusable_.store(false,std::memory_order_relaxed);
        pending_=scene_gate_>=0&&commands.borrowed()&&commands.race_environment;
#endif
        timing={};
        issued_=true;
        hud_=hud;card_=card;
        state_.store(ready,std::memory_order_release);
        signal(work_);
#ifdef DRIVE_BENCH
        ++sent_;
#endif
        return true;
    }
};
}
