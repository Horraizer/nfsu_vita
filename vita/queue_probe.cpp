// Opt-in diagnostic. The display callback runs after the new surface
// becomes available, and can itself wait for the next refresh. Never
// wait, log, allocate or change the swap policy inside the wrappers.
#include <psp2/gxm.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <algorithm>
#include <atomic>
#include <cstdio>

namespace {
constexpr unsigned capacity=2048;
struct Sample {
    unsigned request=0,enter=0,leave=0,refresh=0,waits=0;
};
Sample stamps[capacity];
std::atomic<int> display_tid{-1};
unsigned display_index=capacity;
std::atomic<unsigned> submitted{0},finished{0};
std::atomic<bool> invalid{false};
SceGxmDisplayQueueCallback* callback=nullptr;
unsigned now(){return unsigned(sceKernelGetProcessTimeWide());}
void display(const void* data){
    const auto i=finished.load(std::memory_order_relaxed);
    display_index=i;
    display_tid.store(sceKernelGetThreadId(),std::memory_order_release);
    const unsigned before=now();
    callback(data);
    display_tid.store(-1,std::memory_order_release);
    if(i<capacity){
        stamps[i].enter=before;
        stamps[i].leave=now();
    }
    finished.store(i+1,std::memory_order_release);
}
}

// Only the library callback performs a display wait during this
// benchmark. Attribute calls by thread to exclude any other waiter.
extern "C" int __real_sceDisplayWaitVblankStart();
extern "C" int __wrap_sceDisplayWaitVblankStart(){
    if(display_tid.load(std::memory_order_acquire)!=sceKernelGetThreadId())
        return __real_sceDisplayWaitVblankStart();
    const auto before=now();
    const int rc=__real_sceDisplayWaitVblankStart();
    if(display_index<capacity){
        auto& s=stamps[display_index];
        s.refresh+=now()-before;
        ++s.waits;
        if(rc<0)invalid.store(true);
    }
    return rc;
}

extern "C" int __real_sceGxmInitialize(const SceGxmInitializeParams*);
extern "C" int __wrap_sceGxmInitialize(const SceGxmInitializeParams* params){
    if(!params||!params->displayQueueCallback)return __real_sceGxmInitialize(params);
    auto copy=*params;
    callback=params->displayQueueCallback;
    copy.displayQueueCallback=display;
    return __real_sceGxmInitialize(&copy);
}
extern "C" int __real_sceGxmDisplayQueueAddEntry(SceGxmSyncObject*,SceGxmSyncObject*,const void*);
extern "C" int __wrap_sceGxmDisplayQueueAddEntry(SceGxmSyncObject* oldfb,SceGxmSyncObject* fb,const void* data){
    // Single presentation producer, single FIFO consumer.
    const auto i=submitted.load(std::memory_order_relaxed);
    if(i<capacity)stamps[i].request=now();
    const int rc=__real_sceGxmDisplayQueueAddEntry(oldfb,fb,data);
    if(rc<0)invalid.store(true);
    submitted.store(i+1,std::memory_order_release);
    return rc;
}
unsigned vita_queue_sequence(){return submitted.load(std::memory_order_acquire);}
void vita_queue_report(unsigned first){
    // After VITA_END only. Refuse to pair if a menu swap intervened.
    const auto last=vita_queue_sequence();
    if(!first || last>capacity || last-first!=480 || sceGxmDisplayQueueFinish()<0 ||
       invalid.load() || finished.load(std::memory_order_acquire)!=last){
        std::printf("VITA_QUEUE invalid first=%u last=%u done=%u\n",first,last,finished.load());
        return;
    }
    for(unsigned base=first;base<last;base+=60){
        unsigned refresh=0,waits=0;
        unsigned elapsed=0,backlog=0,after=0,inside=0,shorts=0,mid=0,longs=0;
        for(unsigned i=base;i<base+60;++i){
            const auto& x=stamps[i];
            const auto prev=stamps[i-1].leave;
            const unsigned interval=x.leave-prev;
            elapsed+=interval;
            if(interval<25000)++shorts;
            else if(interval<42000)++mid;
            else ++longs;
            const unsigned delay=x.enter-x.request;
            const unsigned tail=std::min(delay,x.enter-prev);
            backlog+=delay-tail;
            after+=tail;
            inside+=x.leave-x.enter;
            refresh+=x.refresh;waits+=x.waits;
        }
        std::printf("VITA_QUEUE f=%u us=%u lt25=%u lt42=%u ge42=%u prior=%u tail=%u callback=%u refresh=%u waits=%u\n",
            base+60-first,elapsed,shorts,mid,longs,backlog,after,inside,refresh,waits);
    }
}
