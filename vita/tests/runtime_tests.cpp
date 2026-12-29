// From the repo root, with an existing out directory:
// g++ -std=c++17 -O2 -Wall -Wextra -Werror -pthread -Iinclude -Ivita/tests/mock -Ivita vita/tests/runtime_tests.cpp vita/menu_job.cpp -o out/vita_runtime_tests
#include "texture_plan.h"
#include "upload_split.h"
#include "drawing_pass.h"
#include "overlay_geometry.h"
#include "grid_cancel.h"
#include "thread_exit.h"
#include "prompt.h"
#include <cstdlib>
#include "failure_ui.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <new>
#include <vector>
#ifdef NDEBUG
#error These tests require assertions
#endif

namespace {
using Format=nfsu::TextureUploadFormat;
using Bytes=std::vector<unsigned char>;

// Exercise the shared compact-source contract even with the stock Vita
// headers. The native validator lives in the shared GPU upload library.
struct CompactImage { Bytes blocks; };
struct Resource : nfsu::UploadResource { const CompactImage* indexed_source=nullptr; };
bool has_upload_source(const Resource& r){
    return !r.data&&r.texture.format==Format::rgba8&&r.indexed_source&&
           r.indexed_source->blocks.size()==1024+r.bytes/4;
}

template<class F> void must_throw(F f){
    try{f();}catch(const std::runtime_error&){return;}
    assert(false);
}

void texture(Format fmt,unsigned w,unsigned h,unsigned mips,bool road,
             unsigned expected_levels,std::size_t expected_bytes,bool linear=false){
    const unsigned unit=fmt==Format::rgba8?4:fmt==Format::dxt1?8:16;
    const unsigned side=unit==4?1:4;
    const unsigned width=(w+side-1)/side,height=(h+side-1)/side;
    Bytes src;
    for(unsigned i=0;i<mips;++i)
        src.resize(src.size()+std::max(1u,width>>i)*std::max(1u,height>>i)*unit);
    for(std::size_t i=0;i<src.size();++i)src[i]=static_cast<unsigned char>((i*31+i/256)%251);
    Resource r{};
    r.kind=nfsu::UploadResourceKind::texture;
    r.texture.width=w;r.texture.height=h;r.texture.format=fmt;r.texture.mip_count=mips;
    r.data=src.data();r.bytes=r.texture.bytes=src.size();
    const auto layout=drive::plan_texture(r,road);
    assert(layout.bytes==expected_bytes&&layout.levels==expected_levels&&layout.linear==linear);
    assert(layout.span()==((expected_bytes+63)/64)*64);
    Bytes dst(layout.span()+64,255);
    layout.copy(dst.data(),src.data());
    assert(std::all_of(dst.begin()+expected_bytes,dst.end(),[](unsigned char b){return b==255;}));
    std::size_t pos=0;
    for(unsigned i=0;i<expected_levels;++i){
        const unsigned cols=width>>i,rows=height>>i,n=std::min(cols,rows);
        for(unsigned y=0;y<rows;++y)for(unsigned x=0;x<cols;++x){
            unsigned offset=(x/n+y/n)*n*n;
            for(unsigned bit=1;bit<n;bit*=2)
                offset+=((x&bit)*2+(y&bit))*bit;
            const auto from=pos+unit*(y*cols+x),to=linear?from:pos+unit*offset;
            assert(to+unit<=expected_bytes&&std::memcmp(src.data()+from,dst.data()+to,unit)==0);
        }
        pos+=unit*cols*rows;
    }
    assert(pos==expected_bytes);
    --r.bytes;
    must_throw([&]{drive::plan_texture(r,road);});
    r.bytes=r.texture.bytes=expected_bytes-1;
    must_throw([&]{drive::plan_texture(r,road);});
}

void indexed_texture(unsigned w,unsigned h,unsigned levels,bool road){
    CompactImage image;
    auto& data=image.blocks;
    data.resize(1024);
    for(unsigned i=0;i<1024;++i)data[i]=static_cast<unsigned char>(i*17+i/19);
    Bytes pixels;
    for(unsigned mip=0;mip<levels;++mip){
        const unsigned count=std::max(1u,w>>mip)*std::max(1u,h>>mip);
        for(unsigned j=0;j<count;++j){
            const unsigned index=(mip*37+j*11+j/17)&255;
            data.push_back(static_cast<unsigned char>(index));
            for(auto c:{2u,1u,0u,3u})pixels.push_back(data[4*index+c]);
        }
    }
    Resource r{};
    r.kind=nfsu::UploadResourceKind::texture;
    r.texture.width=w;r.texture.height=h;r.texture.mip_count=levels;
    r.texture.format=Format::rgba8;
    r.bytes=r.texture.bytes=pixels.size();
    r.data=pixels.data();
    const auto plain=drive::plan_texture(r,road);
    Bytes reference(plain.span()+64,0x5a),actual=reference;
    plain.copy(reference.data(),r.data);
    r.indexed_source=&image;
    must_throw([&]{drive::plan_texture(r,road);});
    r.data=nullptr;
    const auto indexed=drive::plan_texture(r,road);
    assert(indexed.bytes==plain.bytes&&indexed.levels==plain.levels&&indexed.linear==plain.linear);
    indexed.copy(actual.data(),nullptr);
    assert(actual==reference);
    data.pop_back();
    must_throw([&]{drive::plan_texture(r,road);});
    r.indexed_source=nullptr;
    must_throw([&]{drive::plan_texture(r,road);});
}

void textures(){
    indexed_texture(4,16,1,false);
    indexed_texture(64,32,7,false);
    indexed_texture(32,64,7,true);
    indexed_texture(256,256,9,true);
    indexed_texture(24,16,1,true);
    texture(Format::rgba8,64,64,7,false,1,16384);
    texture(Format::rgba8,64,64,7,true,4,21760);
    texture(Format::rgba8,256,256,9,true,5,349184);
    texture(Format::rgba8,16,32,6,true,2,2560);
    texture(Format::rgba8,512,576,1,true,1,512*576*4,true);
    texture(Format::dxt1,64,64,7,false,1,2048);
    texture(Format::dxt1,64,64,7,true,4,2720);
    texture(Format::dxt3,64,32,6,true,3,2688);
    texture(Format::dxt3,64,32,2,true,2,2560);
    texture(Format::dxt1,4,4,1,true,1,8);
    // A road chain and a single level of the same source straddle a
    // 256 KiB page. The split must use their respective actual spans.
    Bytes src(400000);
    Resource r{};
    r.kind=nfsu::UploadResourceKind::texture;
    r.data=src.data();r.bytes=r.texture.bytes=src.size();
    r.texture.width=r.texture.height=256;r.texture.mip_count=9;
    const auto road=drive::plan_texture(r,true),flat=drive::plan_texture(r,false);
    constexpr auto page=256u*1024;
    const auto total=1024+flat.span()+road.span();
    const bool ok=drive::split_upload(2,total,4*page,0,
        [&](std::size_t i){return i?flat.span():road.span();},
        [&](auto first,auto main,auto ext,bool phys){
            assert(first==1&&!phys&&main==2*page&&ext==page);
            return true;
        });
    assert(ok);
    r.texture.width=250;
    must_throw([&]{drive::plan_texture(r,true);});
    r.texture.width=256;
    r.texture.format=Format::unsupported;
    must_throw([&]{drive::plan_texture(r,true);});
}

void input(){
    constexpr u64 cross=1,start=HidNpadButton_Plus,touch=64;
    drive::InputEdges edges;
    for(auto key:{cross,start}){
        assert(edges.update(key,~u64(0))==key);
        assert(!edges.update(0,touch));
        assert(!edges.update(key,~u64(0)));
        assert(!edges.update(0,~u64(0)));
        assert(edges.update(key,~u64(0))==key);
        assert(edges.update(touch,touch)==touch);
        assert(!edges.update(key,~touch));
        assert(!edges.update(key|touch,~u64(0)));
        assert(!edges.update(0,~u64(0)));
    }
}

void grid(){
    using namespace mock;
    PadState pad{};
    const auto check=[&](bool held,std::vector<int> sequence,bool expected){
        pad.edges.held=1|(held?HidNpadButton_Plus:0);
        samples=sequence;polls=0;
        const auto before=joins;
        nfsu::VitaGridCancel watch(pad);
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        while(polls<samples.size()&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
        assert(polls>=samples.size());
        assert(watch.finish()==expected);
        assert(pad.edges.held&1);
        if(expected){
            constexpr u64 start=HidNpadButton_Plus;
            assert(!watch.finish());
            assert(!pad.edges.update(0,0));
            assert(pad.edges.update(start|1|2,~u64(0))==2);
            assert(!pad.edges.update(0,~u64(0)));
            assert(pad.edges.update(start,~u64(0))==start);
        }
        assert(joins==before+1&&deleted==joins);
    };
    check(false,{0,-1,SCE_CTRL_START},true);
    check(true,{SCE_CTRL_START,-1,SCE_CTRL_START},false);
    check(true,{0,SCE_CTRL_START},true);
    check(false,{0,-1,0},false);
    check(true,{-1,0},false);
    assert(pad.edges.update(HidNpadButton_Plus,HidNpadButton_Plus)==HidNpadButton_Plus);
    // A complete tap while a synchronous solo traffic loader is blocked.
    samples={0,SCE_CTRL_START};polls=0;pad.edges.held=0;
    nfsu::VitaGridCancel solo(pad);
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while(polls<2&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
    assert(polls>=2&&solo.finish());
    assert(!pad.edges.update(0,~u64(0))&&!solo.finish());
    // Allocation failure in a grid loader bypasses the explicit finish.
    // Preserve the error and consume only the last valid START state.
    const auto unwind=[&](bool held,std::vector<int> sequence,bool latched){
        constexpr u64 start=HidNpadButton_Plus;
        pad.edges.held=1|(held?start:0);
        const auto before=joins;
        samples=sequence;polls=0;
        try{
            nfsu::VitaGridCancel watch(pad);
            const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(2);
            while(polls<samples.size()&&std::chrono::steady_clock::now()<limit)std::this_thread::yield();
            assert(polls>=samples.size());
            throw std::bad_alloc();
        }catch(const std::bad_alloc&){}
        assert(!job.joinable()&&joins==before+1&&deleted==joins);
        assert(!pad.edges.update(0,0));
        assert(pad.edges.held==(1|(latched?start:0)));
        assert(pad.edges.update(start|1|2,~u64(0))==(2|(latched?0:start)));
        assert(!pad.edges.update(0,~u64(0)));
        assert(pad.edges.update(start,~u64(0))==start);
    };
    unwind(false,{0,-1,SCE_CTRL_START},true);
    unwind(true,{SCE_CTRL_START,-1},true);
    unwind(true,{-1,0,-1},false);
    unwind(false,{-1},false);
    samples.clear();
    start_ok=false;
    nfsu::VitaGridCancel no_worker(pad);
    assert(!no_worker.finish()&&!job.joinable()&&deleted==joins+1);
}

void graphics(){
    struct V {float x,y,z,u,v;unsigned char color[4];};
    nfsu::TrackVertex src[4]{};
    assert(!drive::overlay_gradient(src));
    for(int i=0;i<4;++i){
        src[i].px=(i==1||i==2)?1280.f:0.f;
        src[i].py=i>=2?720.f:0.f;
        src[i].color[3]=i>=2?200:0;
        src[i].color[0]=static_cast<unsigned char>(100+i);
        src[i].u=513.f/1024;src[i].v=1.f/512;
        src[i].pz=i>=2?2.f:1.f;
    }
    assert(drive::overlay_gradient(src));
    V out[4]{};
    for(bool route:{false,true}){
        drive::overlay_quad(out,src,1280,720,route,1024,512);
        for(int i=0;i<4;++i){
            assert(!std::memcmp(out[i].color,src[i].color,4));
            assert(out[i].x/out[i].z==(src[i].px?1.f:-1.f));
            assert(out[i].y/out[i].z==(src[i].py?-1.f:1.f));
            assert(out[i].z==(route?1.f/src[i].pz:1.f));
            assert(out[i].u==(route?0.f:src[i].u)&&out[i].v==(route?0.f:src[i].v));
        }
    }
    src[2].pz=0;
    must_throw([&]{drive::overlay_quad(out,src,1280,720,true,1024,512);});
    // Vary the failure point over intermediate targets and the backbuffer.
    vita2d_texture target;
    for(unsigned fail=0;fail<=6;++fail){
        mock::reset=0;
        bool swapped=false;
        try{
            drive::DrawingPass pass;
            for(unsigned i=0;i<6;++i){
                pass.begin(i<5?&target:nullptr);
                if(i==fail)throw std::runtime_error("uniform");
                pass.finish();
            }
            swapped=true;
        }catch(const std::runtime_error&){}
        assert(mock::begins==mock::ends&&!mock::active);
        assert(swapped==(fail==6)&&mock::reset==(fail==6?0u:31u));
    }
}

void failure(){
    struct Screen{
        bool loading=true;
        int shown=0;
        void end_loading(){loading=false;}
        void show(const std::vector<std::string>& lines){
            assert(!loading&&lines.size()==38&&lines.back().find("START")!=std::string::npos);
            ++shown;
        }
    } screen;
    PadState pad;
    std::vector<std::string> lines(100,"error");
    assert(nfsu::vita_failure(screen,pad,lines)==1&&screen.shown==1);
#ifdef DRIVE_CAPTURE
    assert(!mock::ui_polls&&!mock::sleeps);
#else
    assert(mock::ui_polls==3&&mock::sleeps==2);
#endif
}
}
int main(int argc,char** argv){
    if(argc==2&&std::string(argv[1])=="--join-failure"){
        // The mock worker still owns the borrowed data. A failed kernel
        // wait must not fall through to deletion or callback teardown.
        std::set_terminate([]{
            if(!mock::job.joinable()||mock::joins||mock::deleted)std::_Exit(2);
            std::puts("PASS failed wait stopped before releasing live worker resources");
            std::fflush(stdout);std::_Exit(0);
        });
        mock::wait_ok=false;
        mock::job=std::thread([]{for(;;)std::this_thread::yield();});
        nfsu::vita_wait_for_exit(1);
        std::_Exit(1);
    }
    for(auto name:{"A:Test","B:1","A^Test","L/R:","X: Back"})
        assert(vita_prompt(name,true)==name);
    assert(vita_prompt("A: OK   B: Back")=="\1: OK   \2: Back");
    textures();input();grid();graphics();failure();
    std::puts("PASS Vita host: mip layout and bytes, input, grid joins, overlay vertices, drawing unwind, failure UI");
}
