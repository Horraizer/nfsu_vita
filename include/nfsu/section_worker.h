#pragma once

#include <atomic>
#include <cstddef>

namespace nfsu {
// Single outstanding, allocation-free traversal. The sender joins before
// touching the result, changing input data or returning from cull().
class SectionWorker {
    int thread_=-1,start_=-1,done_=-1;
    enum State { idle,ready,stop };
    std::atomic<State> state_{idle};
    void (*run_)(void*)=nullptr;
    void* context_=nullptr;
    void loop();
    bool launch(void (*run)(void*),void* context);
public:
    enum class Job { sections, road, poses, physics };
    explicit SectionWorker(Job job=Job::sections);
    SectionWorker(const SectionWorker&)=delete;
    SectionWorker& operator=(const SectionWorker&)=delete;
    ~SectionWorker();
    template<class Task> bool start(Task& task) {
        return launch([](void* p){(*static_cast<Task*>(p))();},&task);
    }
    void join();

    // The closure and every borrow must outlive this scope, including
    // early returns, draw-limit retries and exceptions on the caller.
    class Pending {
        SectionWorker* worker_=nullptr;
    public:
        template<class Task> Pending(SectionWorker* worker,Task& task) {
            if(worker && worker->start(task))worker_=worker;
        }
        Pending(const Pending&)=delete;
        Pending& operator=(const Pending&)=delete;
        bool active() const {return worker_!=nullptr;}
        void finish(){
            if(worker_)worker_->join();
            worker_=nullptr;
        }
        ~Pending(){finish();}
    };
};
}
