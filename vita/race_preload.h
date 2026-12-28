#pragma once

#include "menu_job.h"
#include "race_load.h"
#include "nfsu/posix_file_system.h"
#include "nfsu/race_events.h"
#include "nfsu/track_slice.h"
#include "nfsu/vehicle_track.h"

#include <psp2/kernel/threadmgr.h>
#include <malloc.h>
#include <atomic>
#include <cstdio>
#include <memory>
#include <utility>

namespace nfsu {

// Only immutable tables and course data cross threads before the join.
// Never construct a roster or advance RNG while browsing the map.
class VitaRacePrep final : private TrackSliceLoadObserver {
    using Path=std::filesystem::path;
    const Path root_;
    const unsigned event_,round_;
    const bool grid_,zones_;
    std::atomic<bool> cancel_{false},entered_{false},published_{false},waiting_{false};
    std::shared_ptr<VehicleTrackCourse> course_;
    TrackSlice slice_;
    VitaRaceLoad::Image front_,global_,track_;
    unsigned calls_=0;
    struct Abandon {};
    void checkpoint(const char*) override {
        if(cancelled())throw Abandon{};
        if((calls_++&63U)!=0)return;
        // A live menu or movie can still own its large frame buffers.
        // Defer optional work until the actual load has released them.
        while(!entered_.load(std::memory_order_acquire)&&mallinfo().uordblks>96U*1024*1024){
            if(cancelled())throw Abandon{};
            sceKernelDelayThread(8000);
        }
        // When a roster decode and a section merge coincide, let the
        // foreground release its scratch before continuing. Never wait
        // before publishing the inputs needed by that foreground job.
        if(published_.load(std::memory_order_relaxed)&&!waiting_.load(std::memory_order_acquire)&&
           mallinfo().uordblks>132U*1024*1024){
            while(!waiting_.load(std::memory_order_acquire)&&mallinfo().uordblks>124U*1024*1024){
                if(cancelled())throw Abandon{};
                sceKernelDelayThread(4000);
            }
        }
    }
    void tables_ready() override {
        auto& local=*VitaRaceLoad::active;
        if(grid_){
            front_=std::move(local.front);
            global_=std::move(local.global);
            track_=std::move(local.track);
        }else local.release_images(true);
        published_.store(true,std::memory_order_release);
    }
    bool prepare(std::string& error) {
        VitaRaceLoad local;
        checkpoint("begin");
        if(grid_){
            SupportedRaceSelection selected;
            if(!supported_race_selection(event_,round_,selected))return false;
            course_=std::make_shared<VehicleTrackCourse>();
            if(!load_vehicle_track_course(root_/"Tracks"/track_bundle_file_name(selected.slot.track),
                selected.slot.laps,selected.slot.direction,selected.lap_skip,0,*course_,error))return false;
        }
        checkpoint("course");
        if(!load_track_slice(posix_file_system(),root_,slice_,error,nullptr,this,
                event_,true,round_,zones_?TrackStreamSet::zones:TrackStreamSet::permanent,
                course_?&course_->world:nullptr))return false;
        if(!grid_)track_=std::move(local.track);
        return true;
    }

    std::unique_ptr<VitaMenuJob> job_;
    VitaRacePrep(const Path& root,unsigned event,unsigned round,bool grid,bool zones)
        :root_(root),event_(event),round_(round),grid_(grid),zones_(zones){}
public:
    ~VitaRacePrep(){cancel();job_.reset();}
    void cancel(){cancel_.store(true,std::memory_order_relaxed);}
    bool cancelled() const {return cancel_.load(std::memory_order_relaxed);}
    bool ready()const{return job_->ready();}
    bool matches(const Path& root,unsigned event,unsigned round,bool grid,bool zones) const {
        return !cancelled()&&event_==event&&round_==round&&grid_==grid&&zones_==zones&&root_==root;
    }
    static std::unique_ptr<VitaRacePrep> start(const std::string& root,unsigned event,
                                              unsigned round,bool grid,bool zones) noexcept {
        try {
            std::unique_ptr<VitaRacePrep> prep(new VitaRacePrep(root,event,round,grid,zones));
            prep->job_=std::make_unique<VitaMenuJob>(1,[self=prep.get()](std::string& error){
                return self->prepare(error);
            },false);
            return prep;
        }catch(...){return {};}
    }
    template<class Poll> void take_grid(VitaRaceLoad& cache,Poll poll) {
        if(!grid_)return;
        while(!ready()&&!published_.load(std::memory_order_acquire)){
            poll();
            sceKernelDelayThread(8000);
        }
        if(!published_.load(std::memory_order_acquire)){
            // Only a finished worker can leave this loop without publishing.
            // Drop a partial course before the normal grid builds its own.
            course_.reset();
            return;
        }
        cache.front=std::move(front_);
        cache.global=std::move(global_);
        cache.track=std::move(track_);
        cache.grid_course=course_;
    }
    void attach(VitaRaceLoad& cache) {
        entered_.store(true,std::memory_order_release);
        cache.grid_root=root_;cache.grid_event=event_;cache.grid_round=round_;
        cache.early_scene=[this,&cache](TrackSlice& dest,TrackSliceLoadObserver* progress) {
            waiting_.store(true,std::memory_order_release);
            while(!ready()){
                if(progress)progress->checkpoint("preparing track");
                sceKernelDelayThread(8000);
            }
            std::string ignored;
            const bool ok=job_->finish(ignored)&&slice_.event_number==event_&&slice_.race_index==round_&&
                (!grid_||cache.grid_course==course_);
#ifdef DRIVE_BENCH
            std::printf("VITA_PREP event=%u round=%u grid=%d hit=%d checks=%u\n",
                        event_,round_,grid_,ok,calls_);
            if(!ok)std::printf("VITA_PREP issue=%s event=%u match=%d\n",
                               ignored.c_str(),slice_.event_number,int(cache.grid_course==course_));
#endif
            course_.reset();
            if(!ok){
                slice_={};track_={};front_={};global_={};
                return false;
            }
            if(!grid_&&cache.track.bytes.empty())cache.track=std::move(track_);
            dest=std::move(slice_);
            return true;
        };
    }
};
} // namespace nfsu
