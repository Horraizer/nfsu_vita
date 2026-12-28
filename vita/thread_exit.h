#pragma once
#include <psp2/kernel/threadmgr.h>
#include <exception>

namespace nfsu {
// A failed wait does not transfer the worker's borrowed objects back to
// the owner. Match the fail-closed joins in SectionWorker and VitaMenuJob.
inline void vita_wait_for_exit(int thread,int* result=nullptr) noexcept {
    if(sceKernelWaitThreadEnd(thread,result,nullptr)<0)std::terminate();
}
} // namespace nfsu
