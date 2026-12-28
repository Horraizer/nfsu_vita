#include "menu_job.h"
#include <psp2/kernel/threadmgr.h>
#include <exception>
#include <utility>

namespace nfsu {

VitaMenuJob::VitaMenuJob(unsigned core,std::function<bool(std::string&)> work,bool synchronous_fallback,unsigned stack):work_(std::move(work)) {
    const auto entry=[](SceSize,void* arg) -> int {
        (*static_cast<VitaMenuJob**>(arg))->run();
        return 0;
    };
    thread_=sceKernelCreateThread("MenuAssets",entry,0x10000102,stack,0,1<<(16+core),nullptr);
    auto* self=this;
    if(thread_>=0&&sceKernelStartThread(thread_,sizeof self,&self)>=0)return;
    if(thread_>=0)sceKernelDeleteThread(thread_);
    thread_=-1;
    if(synchronous_fallback)run();
    else done_.store(true,std::memory_order_release);
}

void VitaMenuJob::join() noexcept {
    if(thread_<0)return;
    // Captures include references to the caller's scene and catalog.
    // Never continue destruction if the kernel cannot confirm exit.
    if(sceKernelWaitThreadEnd(thread_,nullptr,nullptr)<0)std::terminate();
    sceKernelDeleteThread(thread_);
    thread_=-1;
}

} // namespace nfsu
