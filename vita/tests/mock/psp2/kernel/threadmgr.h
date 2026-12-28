#pragma once
#include <cassert>
#include <thread>
using SceSize=unsigned;
namespace mock {
inline std::thread job;
inline int (*entry)(SceSize,void*)=nullptr;
inline bool start_ok=true,wait_ok=true;
inline unsigned joins=0,deleted=0;
}
inline int sceKernelCreateThread(const char*,int (*entry)(SceSize,void*),int,unsigned,int,int,void*){
    assert(!mock::job.joinable());
    mock::entry=entry;
    return 1;
}
inline int sceKernelStartThread(int,SceSize bytes,void* arg){
    if(!mock::start_ok)return -1;
    assert(bytes==sizeof(void*));
    auto self=*static_cast<nfsu::VitaMenuJob**>(arg);
    mock::job=std::thread([self,bytes]() mutable {mock::entry(bytes,&self);});
    return 0;
}
inline int sceKernelWaitThreadEnd(int,void*,void*){
    if(!mock::wait_ok)return -1;
    mock::job.join();
    ++mock::joins;
    return 0;
}
inline int sceKernelDeleteThread(int){
    assert(!mock::job.joinable());
    ++mock::deleted;
    return 0;
}
inline void sceKernelDelayThread(unsigned us){
    assert(us==8000);
    std::this_thread::yield();
}
