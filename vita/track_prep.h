#pragma once
#include <algorithm>
#include <atomic>
#include <exception>
#include <new>
#include <optional>
#include <psp2/kernel/threadmgr.h>

namespace drive {
// One read-only prefix of one race frame. CPU 2 computes clip transforms
// while CPU 1 records the auxiliary passes. The consumer never waits for
// an individual entry. An unpublished suffix uses the existing path.
class TrackPrep {
public:
    struct Entry {
        nfsu::RecordedDrawView view;
        // A repeated placement can borrow an earlier entry's projection.
        // Both entries stay immutable until the frame join.
        float storage[16];
        const float* clip;
        // Only read when the producer published a road decision.
        float beam[16];
        bool receives=true,outside=false;
        bool road_ready=false,hidden=false,projected=false;
        bool joins_previous=false;
        unsigned short part=0;
        explicit Entry(nfsu::RecordedDrawView v):view(v),clip(storage){}
    };
private:
    static constexpr unsigned limit=2048;
    std::optional<Entry>* slots_=nullptr;
    std::atomic<unsigned> ready_{0};
    unsigned available_=0;
#ifdef DRIVE_LOOKAHEAD
    // Only CPU 1 writes requested_. A hint can arrive late; it never
    // authorizes reads. CPU 2 publishes complete blocks through ready_.
    std::atomic<unsigned> requested_{0};
    unsigned next_hint_=0;
    bool produced_[limit/32]{};
#endif
    SceUID thread_=-1,work_=-1,done_=-1;
    enum State {idle,job,quit};
    std::atomic<State> state_{idle};
    std::atomic<bool> cancel_{false};
    void* context_=nullptr;
    void (*run_)(void*,const nfsu::RecordedCommands&,Entry&,const Entry*)=nullptr;
    const nfsu::RecordedCommands* source_=nullptr;
    unsigned count_=0;
    static void wait(int sem){if(sceKernelWaitSema(sem,1,nullptr)<0)std::terminate();}
    static void post(int sem){if(sceKernelSignalSema(sem,1)<0)std::terminate();}
    void release(){
        if(work_>=0)sceKernelDeleteSema(work_);
        if(done_>=0)sceKernelDeleteSema(done_);
        work_=done_=-1;
        delete[] slots_;slots_=nullptr;
    }
    static int loop(SceSize,void* arg){
        auto& t=**static_cast<TrackPrep**>(arg);
        for(;;){
            wait(t.work_);
            if(t.state_.load(std::memory_order_acquire)==quit)return 0;
            try{
                const Entry* prev=nullptr;
                for(unsigned i=0;i<t.count_;++i){
                    if(!(i%32)){
                        if(t.cancel_.load(std::memory_order_relaxed))break;
#ifdef DRIVE_LOOKAHEAD
                        const auto demand=t.requested_.load(std::memory_order_relaxed);
                        if(demand>i){
                            // The submitter already did this work inline. Leave two
                            // more blocks for it and restart the placement cache.
                            i=(demand+95u)&~31u;
                            if(i>=t.count_)break;
                            prev=nullptr;
                        }
#endif
                    }
                    auto view=t.source_->draw_view(i);
                    if(!view.track_instance)break;
                    auto& e=t.slots_[i].emplace(view);
                    t.run_(t.context_,*t.source_,e,prev);
                    prev=&e;
                    if(i%32==31||i+1==t.count_){
#ifdef DRIVE_LOOKAHEAD
                        t.produced_[i/32]=true;
#endif
                        t.ready_.store(i+1,std::memory_order_release);
                    }
                }
            }catch(...){
                // An unprepared draw is fetched and checked by the consumer.
            }
            t.state_.store(idle,std::memory_order_release);
            post(t.done_);
        }
    }
public:
    TrackPrep()=default;
    TrackPrep(const TrackPrep&)=delete;
    TrackPrep& operator=(const TrackPrep&)=delete;
    void open(){
        slots_=new(std::nothrow) std::optional<Entry>[limit];
        if(!slots_)return;
        work_=sceKernelCreateSema("PrepWork",0,0,1,nullptr);
        done_=sceKernelCreateSema("PrepDone",0,0,1,nullptr);
        if(work_<0||done_<0){release();return;}
        // Lower priority than DriveSound. Never change affinity or clocks
        // of an existing thread.
        // Matrix batches have a deadline at the beginning of the
        // track pass. The actor page is consumed only after that pass.
#ifdef DRIVE_CITY
        constexpr auto priority=0x100000f8;
#else
        constexpr auto priority=0x10000110;
#endif
        thread_=sceKernelCreateThread("DrivePrep",loop,priority,
            64*1024,0,SCE_KERNEL_CPU_MASK_USER_2,nullptr);
        if(thread_>=0){
            auto* p=this;
            if(sceKernelStartThread(thread_,sizeof p,&p)<0){
                sceKernelDeleteThread(thread_);thread_=-1;
            }
        }
        if(thread_<0)release();
    }
    ~TrackPrep(){
        close_frame();
        if(thread_>=0){
            state_.store(quit,std::memory_order_release);
            post(work_);
            if(sceKernelWaitThreadEnd(thread_,nullptr,nullptr)<0)std::terminate();
            sceKernelDeleteThread(thread_);
        }
        release();
    }
    void start(const nfsu::RecordedCommands& c,void* ctx,void (*fn)(void*,const nfsu::RecordedCommands&,Entry&,const Entry*)){
#ifdef DRIVE_TRACK_LEAD
        // Hand off the running job to the only submission for this view.
        // source_ is cleared by close_frame(), even if c is reused.
        if(source_==&c)return;
        if(source_)close_frame();
#endif
        if(thread_<0||!c.borrowed()||!c.race_environment)return;
        count_=std::min<size_t>(limit,c.static_track_draw_count());
        if(count_<128)return;
        available_=0;ready_.store(0,std::memory_order_relaxed);
#ifdef DRIVE_LOOKAHEAD
        next_hint_=0;
        requested_.store(0,std::memory_order_relaxed);
        std::fill_n(produced_,limit/32,false);
#endif
        cancel_.store(false,std::memory_order_relaxed);
        context_=ctx;run_=fn;source_=&c;
        state_.store(job,std::memory_order_release);
        post(work_);
    }
    const Entry* get(size_t i){
        if(!source_||i>=count_)return nullptr;
        if(i>=available_)available_=ready_.load(std::memory_order_acquire);
#ifdef DRIVE_LOOKAHEAD
        if(i>=available_){
            if(i>=next_hint_){
                requested_.store(unsigned(i)+1,std::memory_order_relaxed);
                next_hint_=(unsigned(i)&~31u)+32;
            }
            return nullptr;
        }
        // A release may also cover holes skipped on the producer side.
        // Never expose old entries left in those slots by another frame.
        return produced_[i/32]?&*slots_[i]:nullptr;
#else
        return i<available_?&*slots_[i]:nullptr;
#endif
    }
    void close_frame(){
        if(!source_)return;
        cancel_.store(true,std::memory_order_relaxed);
        wait(done_);
        if(state_.load(std::memory_order_acquire)!=idle)std::terminate();
        source_=nullptr;
    }
    struct Guard {
        TrackPrep& owner;
        // Once the scene is released the producer can already be using
        // the same TrackPrep for the next camera. Never close it twice.
        bool active=true;
        void finish(){
            if(!active)return;
            owner.close_frame();
            active=false;
        }
        ~Guard(){finish();}
    };
};
}
