#include "nfsu/section_worker.h"
#include "physical_workers.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <exception>
#include <cstdio>

namespace nfsu {
namespace {
void post(int gate) {
    if(sceKernelSignalSema(gate,1)<0)std::terminate();
}
void take(int gate) {
    if(sceKernelWaitSema(gate,1,nullptr)<0)std::terminate();
}
}

int VitaMoverBatch::thread_id(){return sceKernelGetThreadId();}
std::uint64_t VitaMoverBatch::clock_us(){return sceKernelGetProcessTimeWide();}

void VitaMoverBatch::before_shared_state(){
    auto* b=active_;
    if(!b)return;
    const bool worker=sceKernelGetThreadId()!=b->owner_;
    if(worker==b->first_on_worker_)return;
    while(!b->first_done_.load(std::memory_order_acquire))
        sceKernelDelayThread(50);
}

SectionWorker::SectionWorker(Job job){
    start_=sceKernelCreateSema("SectionsStart",0,0,1,nullptr);
    done_=sceKernelCreateSema("SectionsDone",0,0,1,nullptr);
    const auto release=[&]{
        if(start_>=0)sceKernelDeleteSema(start_);
        if(done_>=0)sceKernelDeleteSema(done_);
        start_=done_=-1;
    };
    if(start_<0||done_<0){release();return;}
    auto entry=[](SceSize,void* arg)->int{
        (*static_cast<SectionWorker**>(arg))->loop();return 0;
    };
    // While GXM consumes page N on CPU1, section and road jobs for
    // page N+1 may run on CPU2, below audio priority.
#ifdef DRIVE_CITY
    constexpr auto core=SCE_KERNEL_CPU_MASK_USER_2;
#else
    const auto core=(job==Job::poses||job==Job::physics)?SCE_KERNEL_CPU_MASK_USER_2:SCE_KERNEL_CPU_MASK_USER_1;
#endif
    const bool road=job==Job::road;
    const bool movers=job==Job::physics;
    const auto* label=movers?"DrivePhysics":job==Job::poses?"DrivePoses":road?"DriveRoad":"DriveSections";
    // The bounded physics and pose jobs run above DriveSound.
    // Its caller is waiting for the result on another core. Letting a
    // whole 1024-frame mix go first stalls both cores at that join.
    // Pose work starts after the producer takes the mixer lock, so
    // it cannot preempt the mixer while the producer waits for it.
    const auto create=[&](int priority){
        return sceKernelCreateThread(label,entry,priority,
            movers?1024*1024:64*1024,0,core,nullptr);
    };
    const int normal=road?0x10000110:0x10000100;
    const bool poses=job==Job::poses;
    thread_=create(movers?0x100000e0:poses?0x100000e8:normal);
    if((movers||poses) && thread_<0)thread_=create(normal);
    if(thread_>=0){
        auto* self=this;
        if(sceKernelStartThread(thread_,sizeof self,&self)<0){
            sceKernelDeleteThread(thread_);thread_=-1;
        }
    }
    if(thread_<0)release();
    std::printf("VITA_%s worker=%d\n",movers?"MOVERS":job==Job::poses?"POSES":road?"ROAD":"SECTIONS",int(thread_>=0));
}
void SectionWorker::loop(){
    for(;;){
        take(start_);
        if(state_.load(std::memory_order_acquire)==stop)return;
        run_(context_);
        state_.store(idle,std::memory_order_release);
        post(done_);
    }
}
bool SectionWorker::launch(void (*run)(void*),void* context){
    if(thread_<0)return false;
    run_=run;context_=context;
    state_.store(ready,std::memory_order_release);
    post(start_);
    return true;
}
void SectionWorker::join(){
    take(done_);
    if(state_.load(std::memory_order_acquire)!=idle)std::terminate();
}
SectionWorker::~SectionWorker(){
    if(thread_>=0){
        state_.store(stop,std::memory_order_release);
        post(start_);
        if(sceKernelWaitThreadEnd(thread_,nullptr,nullptr)<0)std::terminate();
        sceKernelDeleteThread(thread_);
    }
    if(start_>=0)sceKernelDeleteSema(start_);
    if(done_>=0)sceKernelDeleteSema(done_);
}
}
