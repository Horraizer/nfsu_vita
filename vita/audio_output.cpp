#include "nfsu/audio_output.h"
#include <psp2/audioout.h>
#include <psp2/kernel/cpu.h>
#include "thread_exit.h"
#include <psp2/kernel/processmgr.h>
#include <array>
#include <atomic>
#include <utility>

namespace nfsu::audio {
struct Output::Impl {
    static constexpr int frames=1024;
    int port=-1;
    SceUID thread=-1;
    std::atomic<bool> stopping{false};
    std::atomic<int> failure{0};
    std::atomic<unsigned> blocks{0},late{0},work_us{0},queued{0};
    Render render;
    alignas(64) std::array<std::int16_t,2*frames> samples[3]{};
    static int worker(SceSize,void* arg){
        auto& self=**static_cast<Impl**>(arg);
        while(!self.stopping.load()){
            auto& buf=self.samples[self.blocks.load()%3];
            const auto start=sceKernelGetProcessTimeWide();
            try {self.render(buf.data(),frames);}
            catch(...){self.failure=-1;break;}
            const auto cost=sceKernelGetProcessTimeWide()-start;
            self.work_us=unsigned(cost);
            if(cost>frames*1000000ULL/48000)++self.late;
            const auto rc=sceAudioOutOutput(self.port,buf.data());
            if(rc<0){self.failure=rc;break;}
            ++self.blocks;
            const int pending=sceAudioOutGetRestSample(self.port);
            self.queued=pending>0?unsigned(pending):0;
        }
        sceAudioOutOutput(self.port,nullptr);
        return 0;
    }
};
Output::Output():impl_(std::make_unique<Impl>()){}
Output::~Output(){stop();}
bool Output::start(Render render,std::string& error){
    auto& p=*impl_;
    if(!render||p.thread>=0){error="invalid Vita audio start";return false;}
    p.port=sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN,Impl::frames,48000,SCE_AUDIO_OUT_MODE_STEREO);
    if(p.port<0){error="sceAudioOutOpenPort "+std::to_string(p.port);return false;}
    p.stopping=false;p.failure=0;p.blocks=0;p.late=0;p.queued=0;p.work_us=0;
    p.render=std::move(render);
    // CPU2: joined physics (0xe0), poses (0xe8), output (0xf0), decode (0x100).
    // On systems that reject this class keep the previous output priority.
    const auto create=[](int priority){
        return sceKernelCreateThread("DriveSound",Impl::worker,priority,
            256*1024,0,SCE_KERNEL_CPU_MASK_USER_2,nullptr);
    };
    p.thread=create(0x100000f0);
    if(p.thread<0)p.thread=create(0x100000e0);
    auto* ctx=&p;
    int rc=p.thread<0?p.thread:sceKernelStartThread(p.thread,sizeof(ctx),&ctx);
    if(rc<0){
        error="Vita audio thread "+std::to_string(rc);
        if(p.thread>=0)sceKernelDeleteThread(p.thread);
        p.thread=-1;
        stop();
        return false;
    }
    error.clear();
    return true;
}
void Output::stop(){
    auto& p=*impl_;
    p.stopping=true;
    if(p.thread>=0){
        vita_wait_for_exit(p.thread);
        sceKernelDeleteThread(p.thread);
        p.thread=-1;
    }
    if(p.port>=0){sceAudioOutReleasePort(p.port);p.port=-1;}
    p.render={};
}
std::string Output::error()const{
    const int code=impl_->failure;
    return code<0?"Vita output failed "+std::to_string(code):"";
}
std::uint64_t Output::movie_position()const noexcept {
    const auto& p=*impl_;
    unsigned blocks=p.blocks.load();
    for(int pass=0;pass<2;++pass){
        const int pending=p.port<0?-1:sceAudioOutGetRestSample(p.port);
        const unsigned confirmed=p.blocks.load();
        if(pending>=0&&confirmed==blocks){
            const auto sent=std::uint64_t(blocks)*Impl::frames;
            return sent>unsigned(pending)?sent-unsigned(pending):0;
        }
        blocks=confirmed;
    }
    // The last submitted buffer may still be queued. Never combine a
    // new block count with a pending count from an earlier submission.
    return blocks>1?std::uint64_t(blocks-1)*Impl::frames:0;
}
Output::Stats Output::stats()const noexcept {
    auto& p=*impl_;
    auto sent=std::uint64_t(p.blocks.load())*Impl::frames;
    auto pending=p.queued.load();
    return {p.late.load(),sent>pending?sent-pending:0,pending,p.work_us.load()};
}
} // namespace nfsu::audio
