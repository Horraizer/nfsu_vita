#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <new>
#include <memory>
#include <string>
#include <vector>

namespace nfsu {
class GridCarBank;
struct VehicleTrackCourse;
struct TrackSlice;
class TrackSliceLoadObserver;

// One synchronous race load, on the loading thread only. The data files
// are immutable. No per-load images or live handles survive an unwind.
struct VitaRaceLoad {
    using Path = std::filesystem::path;
    using Bytes = std::vector<unsigned char>;
    struct Image {
        Path path;
        Bytes bytes;
        std::uint64_t stored = 0,unused = 0;
        bool compressed = false;
        unsigned hits = 0;
    };
    struct Chunk {
        std::uint32_t id;
        std::uint64_t at,end;
        std::uint32_t mesh_hash = 0;
    };
    struct CityIndex {
        Path path;
        std::uint64_t length=0;
        std::vector<Chunk> entries;
        void prepare(const Path& file);
    };
    Image front,global,track;
    // Only between this load's compact grid and its consumer. The road
    // and player must have the same identity as the producing grid.
    std::shared_ptr<GridCarBank> grid_bank;
    Path grid_root;
    std::string player_type;
    std::shared_ptr<VehicleTrackCourse> grid_course;
    unsigned grid_event=0,grid_round=0;

    // Only this run can claim the precomputed course and scenery.
    std::function<bool(TrackSlice&,TrackSliceLoadObserver*)> early_scene;
    std::function<void()> await_city;
    Path stream;
    std::uint64_t length = 0;
    std::vector<Chunk> chunks;
    // Only these two chunk types are consulted by load_camera(). Keep
    // their original order, including duplicate and adjacent scene headers.
    struct CameraIndex {
        Path path;
        std::uint64_t length=0;
        std::vector<Chunk> entries;
        void collect(const VitaRaceLoad& full) {
            if(full.chunks.empty())return;
            try {
                for(const auto& c:full.chunks)if(c.id==0x34035||c.id==0xe34010) {
                    if(entries.size()==1024){entries.clear();return;}
                    entries.push_back(c);
                }
                path=full.stream;length=full.length;
            } catch(const std::bad_alloc&) { entries.clear(); }
        }
    };
    const CameraIndex* finish=nullptr;
    // A synchronous crowd traversal performs hundreds of short reads
    // against the same immutable stream. Close it at the load boundary.
    Path opened;
    std::ifstream reader;
    bool read(const Path& path,std::uint64_t at,unsigned char* dst,std::size_t count) {
        if(at>std::uint64_t(std::numeric_limits<std::streamoff>::max())||
           count>std::size_t(std::numeric_limits<std::streamsize>::max()))return false;
        reader.clear();
        if(!reader.is_open()||path!=opened) {
            if(reader.is_open())reader.close();
            opened=path;
            reader.open(path,std::ios::binary);
        }
        if(!reader.seekg(static_cast<std::streamoff>(at)))return false;
        return !count||bool(reader.read(reinterpret_cast<char*>(dst),static_cast<std::streamsize>(count)));
    }
    unsigned stream_hits = 0;
    inline static thread_local VitaRaceLoad* active = nullptr;
    VitaRaceLoad* previous = active;

    VitaRaceLoad() { active=this; }
    VitaRaceLoad(const VitaRaceLoad&)=delete;
    VitaRaceLoad& operator=(const VitaRaceLoad&)=delete;
    ~VitaRaceLoad() { release(); }
    void release_images(bool keep_track=false) {
        Bytes().swap(front.bytes);
        Bytes().swap(global.bytes);
        if(!keep_track)Bytes().swap(track.bytes);
        grid_bank.reset();grid_course.reset();
    }
    void release() {
        if(active!=this)return;
        active=previous;
        if(reader.is_open())reader.close();
        release_images();
        std::vector<Chunk>().swap(chunks);
    }
    // The Vita filesystem is case-insensitive. Compare full paths so
    // that a different data root cannot reuse an image of the same size.
    static bool equal(const std::string& a,const std::string& b) {
        if(a.size()!=b.size())return false;
        const auto fold=[](char c){return c>='a'&&c<='z'?char(c-32):c;};
        for(std::size_t i=0;i<a.size();++i)if(fold(a[i])!=fold(b[i]))return false;
        return true;
    }
    Image* select(const Path& path) {
        const auto name=path.filename().string();
        if(equal(name,"FRONTB.LZC"))return &front;
        if(equal(name,"GLOBALB.BUN"))return &global;
        if(name.size()==14&&equal(name.substr(0,6),"TRACKB")&&equal(name.substr(10),".LZC"))return &track;
        return nullptr;
    }
    bool indexed(const Path& path,std::uint64_t size) const {
        return !chunks.empty() && size==length && stream==path;
    }
};

} // namespace nfsu
