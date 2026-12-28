#pragma once

#include "race_load.h"
#include <array>
#include <istream>

namespace nfsu::city_cache {
using Index = VitaRaceLoad::CityIndex;
using Chunks = std::vector<VitaRaceLoad::Chunk>;
using Word = std::uint32_t;
using Path = VitaRaceLoad::Path;

void prepare(Index& index,const Path& source);

struct Key {
    Word length,stamp,samples;
};
inline Word checksum(const unsigned char* data,std::size_t n,Word h=2166136261U) {
    for(std::size_t i=0;i<n;++i)h=(h^data[i])*16777619U;
    return h;
}

// Additional change detection on resume. Never reuse an index from a
// previous application session, even if path, stat and all samples match.
inline bool sample(std::istream& input,Key& key) {
    std::array<unsigned char,4096> block;
    if(key.length<block.size())return false;
    Word h=2166136261U;
    for(unsigned i=0;i<=8;++i) {
        const auto offset=(std::uint64_t(key.length)-block.size())*i/8;
        if(!input.seekg(static_cast<std::streamoff>(offset))||
           !input.read(reinterpret_cast<char*>(block.data()),block.size()))return false;
        h=checksum(block.data(),block.size(),h);
    }
    key.samples=h;
    return true;
}

// As for the live grid, treat the data installation as read-only while
// the game is running. Own no files or externally supplied offset tables.
// A restart always re-reads the BUN. Keep a small bounded copy of the
// validated directory only, separate from all the per-load image buffers.
class Session {
    struct Record {Word id,size,hash;};
    struct Slot {
        Path file;
        Key key{};
        std::vector<Record> records;
    };
    std::array<Slot,5> slots_{};
    std::size_t replace_=0;
public:
    static constexpr std::size_t budget=1152*1024;
    std::size_t bytes() const {
        std::size_t n=0;
        for(const auto& s:slots_)n+=s.records.capacity()*sizeof(Record);
        return n;
    }
    bool find(const Path& file,const Key& key,Index& index) const {
        for(const auto& s:slots_) {
            if(s.records.empty()||file!=s.file||key.length!=s.key.length||
               key.stamp!=s.key.stamp||key.samples!=s.key.samples)continue;
            Chunks chunks;
            chunks.reserve(s.records.size());
            // file_chunks emits parents first. After a container header
            // the next header starts at its payload. After a leaf or its
            // parent's last child it starts at the previous leaf's end.
            std::uint64_t pos=0;
            for(const auto& r:s.records) {
                const auto at=pos+8,end=at+r.size;
                chunks.push_back({r.id,at,end,r.hash});
                pos=(r.id&0x80000000U)?at:end;
            }
            index.path=file;
            index.length=key.length;
            index.entries.swap(chunks);
            return true;
        }
        return false;
    }
    bool keep(const Key& key,const Index& index) {
        if(index.path.empty()||index.entries.empty()||index.entries.size()>65536||
           index.length!=key.length)return false;
        Slot candidate;
        candidate.file=index.path;
        candidate.key=key;
        candidate.records.reserve(index.entries.size());
        std::uint64_t pos=0;
        for(const auto& c:index.entries) {
            if(c.at!=pos+8||c.end<c.at||c.end>key.length)return false;
            candidate.records.push_back({c.id,static_cast<Word>(c.end-c.at),c.mesh_hash});
            pos=(c.id&0x80000000U)?c.at:c.end;
        }
        if(pos!=key.length)return false;
        for(auto& s:slots_)if(s.file==index.path)s=Slot{};
        const auto needed=candidate.records.capacity()*sizeof(Record);
        if(needed>budget)return false;
        while(bytes()+needed>budget) {
            slots_[replace_]=Slot{};
            replace_=(replace_+1)%slots_.size();
        }
        for(auto& s:slots_)if(s.records.empty()) {
            s=std::move(candidate);
            return true;
        }
        slots_[replace_]=std::move(candidate);
        replace_=(replace_+1)%slots_.size();
        return true;
    }
};
} // namespace nfsu::city_cache
