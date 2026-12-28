#pragma once

#include <atomic>
#include <functional>
#include <string>

namespace nfsu {

// Only for CPU-side work. A job never owns the live scene or GPU.
// Declare it after all referenced data so unwind also waits for the worker.
class VitaMenuJob {
    std::function<bool(std::string&)> work_;
    std::string error_;
    int thread_=-1;
    std::atomic<bool> done_{false};
    bool ok_=false;
    void run() noexcept {
        try {ok_=work_(error_);}
        catch(...) {ok_=false;error_.clear();}
        done_.store(true,std::memory_order_release);
    }
    void join() noexcept;
public:
    VitaMenuJob(const VitaMenuJob&)=delete;
    VitaMenuJob& operator=(const VitaMenuJob&)=delete;
    VitaMenuJob(unsigned core,std::function<bool(std::string&)> work,bool synchronous_fallback=true,
                unsigned stack=1024*1024);
    ~VitaMenuJob(){join();}
    bool ready() const {return done_.load(std::memory_order_acquire);}
    // Watchers can finish while unwinding, without allocating an error.
    bool finish() noexcept {join();return ok_;}
    bool finish(std::string& error) {
        if(!finish())error=error_.empty()?"menu asset load failed":error_;
        return ok_;
    }
};

} // namespace nfsu
