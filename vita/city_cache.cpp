#include "city_cache.h"
#include <psp2/io/stat.h>
#include <mutex>
#include <cstdio>

namespace nfsu::city_cache {
namespace {
bool identify(const Path& source,Key& key) {
    const auto path=source.string();
    SceIoStat info{};
    if(sceIoGetstat(path.c_str(),&info)<0||info.st_size<4096||
       std::uint64_t(info.st_size)>std::numeric_limits<Word>::max())return false;
    key.length=static_cast<Word>(info.st_size);
    key.stamp=checksum(reinterpret_cast<const unsigned char*>(path.data()),path.size());
    for(const auto& time:{info.st_ctime,info.st_mtime}) {
        key.stamp=checksum(reinterpret_cast<const unsigned char*>(&time),sizeof(time),key.stamp);
    }
    std::ifstream input(source,std::ios::binary);
    return input&&sample(input,key);
}

}

void prepare(Index& index,const Path& source) {
    static Session session;
    static std::mutex lock;
    Key key{};
    bool valid=false;
    try {
        valid=identify(source,key);
        if(valid) {
            std::lock_guard<std::mutex> guard(lock);
            if(session.find(source,key,index)) {
#ifdef DRIVE_BENCH
                std::printf("VITA_CITY reuse=%s entries=%u\n",source.filename().string().c_str(),unsigned(index.entries.size()));
#endif
                return;
            }
        }
    } catch(...) {valid=false;}
    index.prepare(source);
    if(!valid||index.entries.empty()||index.length!=key.length)return;
    // Keep the validated live directory even if there is no room for a copy.
    try {
        Key after{};
        if(!identify(source,after)||after.length!=key.length||after.stamp!=key.stamp||
           after.samples!=key.samples)return;
        std::lock_guard<std::mutex> guard(lock);
        [[maybe_unused]] const bool stored=session.keep(key,index);
#ifdef DRIVE_BENCH
        std::printf("VITA_CITY stored=%u entries=%u bytes=%u\n",unsigned(stored),
                    unsigned(index.entries.size()),unsigned(session.bytes()));
#endif
    } catch(...) {}
}
} // namespace nfsu::city_cache
