#pragma once

#include "nfsu/section_worker.h"
#include <cstdint>
#include <array>
#include <atomic>
#include <exception>
#include <string>

namespace nfsu {

// Only the main Vita game thread dispatches physics. Independent racers
// use their own sessions, ground caches and telemetry. The two groups
// are contiguous in physical (upper X / registration) order. If the
// later group consumes the shared gearbox RNG or enters road placement,
// it must first let the earlier group finish, including all callbacks.
// Neither group can wait on its own work.
class VitaMoverPool {
    SectionWorker worker_{SectionWorker::Job::physics};
public:
    inline static SectionWorker* worker=nullptr;
    VitaMoverPool(){worker=&worker_;}
    ~VitaMoverPool(){worker=nullptr;}
};

class VitaMoverBatch {
    inline static VitaMoverBatch* active_=nullptr;
    std::atomic<bool> first_done_{false};
    // Implement the Vita primitives beside the native section worker.
    // Common physics only needs the ordering barrier.
    static int thread_id();
    int owner_=0;
    bool first_on_worker_=false,launched_=false;
    SectionWorker* worker_=nullptr;
    std::exception_ptr exception_;
    std::array<unsigned,2> selected_{};
    unsigned count_=0;
    void complete(bool worker){
        if(worker==first_on_worker_)first_done_.store(true,std::memory_order_release);
    }
public:
    std::string failure;
    bool success=true;
    std::uint64_t updates=0,elapsed=0;
    VitaMoverBatch()=default;
    VitaMoverBatch(const VitaMoverBatch&)=delete;
    static std::uint64_t clock_us();
    static void before_shared_state();
    template<class Steps,class Fn>
    void start(const Steps& steps,unsigned n,std::size_t props,Fn& task){
        worker_=VitaMoverPool::worker;
        if(!worker_||active_)return;
        std::array<unsigned,4> cars{};
        unsigned player=0,total=0;
        for(unsigned i=0;i<n;++i)if(steps[i].prop==props&&steps[i].actor<4){
            if(!steps[i].actor)player=total;
            cars[total++]=steps[i].actor;
        }
        if(total<2)return;
        count_=total/2;
        first_on_worker_=player>=count_;
        const auto start=first_on_worker_?0:total-count_;
        for(unsigned i=0;i<count_;++i)selected_[i]=cars[start+i];
        owner_=thread_id();
        active_=this;
        launched_=worker_->start(task);
        if(!launched_){active_=nullptr;count_=0;}
    }
    // No racer is delegated. The owner retains the entire ordered
    // stream of shared-state operations, so no ordering barrier is needed.
    template<class Fn>
    void start_isolated(Fn& task){
        worker_=VitaMoverPool::worker;
        if(!worker_||active_)return;
        launched_=worker_->start(task);
    }
    bool launched() const {return launched_;}
    bool owns(unsigned actor)const{
        return count_&&(selected_[0]==actor||(count_==2&&selected_[1]==actor));
    }
    template<class Advance>
    void run(Advance& advance)noexcept{
        const auto begin=clock_us();
        try{
            for(unsigned i=0;i<count_;++i)if(!advance(selected_[i]-1,failure,updates)){
                success=false;break;
            }
        }catch(...){exception_=std::current_exception();}
        elapsed=clock_us()-begin;
        complete(true);
    }
    void join(){
        if(!launched_)return;
        complete(false);
        worker_->join();
        launched_=false;
        active_=nullptr;
    }
    void check(){if(exception_)std::rethrow_exception(exception_);}
    ~VitaMoverBatch(){join();}
};
} // namespace nfsu
