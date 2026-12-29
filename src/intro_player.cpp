#include "nfsu/intro_movie.h"
#include "nfsu/audio_output.h"
#include "nfsu/sha256.h"
#include "race_grid_identities.h"
#include <algorithm>
#include <fstream>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <stdexcept>
#include <thread>
#ifdef NFSU_VITA_MOVIES
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
#include <exception>
#endif

namespace nfsu {
namespace {
// Original North American bootflow: LS_EAlogo, LS_PSAMovie, LS_IntroFMV.
// speed.exe 0x4de1e0 / 0x6fa1a4; movie name table 0x6f9170 maps 19 to e3_title.
constexpr const char* sequence[]={"na_boot.mad","PSA.mad","e3_title.mad"};
#ifdef NFSU_VITA_MOVIES
// Absorb short card stalls and large keyframes before they miss a display
// interval. Only the producer touches the predictive chain. Audio uses the
// independent audio cursor. Join before destroying either cursor on skip.
class VitaMovieQueue {
    static constexpr unsigned depth=4;
    MovieReader& movie_;
    SceUID thread_=-1;
    std::array<MovieFrame,depth> frames_;
    std::atomic<unsigned> put_{0},take_{0};
    std::atomic<bool> stop_{false},done_{false};
    std::exception_ptr error_;
    static int run(SceSize,void* arg) {
        auto& q=**static_cast<VitaMovieQueue**>(arg);
        try {
            unsigned n=0;
            while(!q.stop_.load()) {
                if(n-q.take_.load()==depth) {sceKernelDelayThread(1000);continue;}
                if(!q.movie_.next_video(q.frames_[n%depth],0,true))break;
                q.put_=++n;
            }
        } catch(...) {q.error_=std::current_exception();}
        q.done_=true;
        return 0;
    }
public:
    explicit VitaMovieQueue(MovieReader& movie):movie_(movie) {
        thread_=sceKernelCreateThread("DriveMovie",run,0x10000100,256*1024,0,
                                      SCE_KERNEL_CPU_MASK_USER_1,nullptr);
        if(thread_<0)return;
        auto* p=this;
        if(sceKernelStartThread(thread_,sizeof p,&p)<0) {
            sceKernelDeleteThread(thread_);thread_=-1;
        }
    }
    ~VitaMovieQueue() {
        if(thread_<0)return;
        stop_=true;
        sceKernelWaitThreadEnd(thread_,nullptr,nullptr);
        sceKernelDeleteThread(thread_);
    }
    bool next(MovieFrame& out,std::uint64_t played,const IntroPoll& poll) {
        if(thread_<0)return movie_.next_video(out,played,true);
        const auto i=take_.load();
        // Prime before opening the audio port. Drain short clips normally.
        while(!done_.load()&&put_.load()<(i?i+1:depth)){
            const auto c=poll();
            if(c!=IntroControl::continue_playback)throw c;
            sceKernelDelayThread(500);
        }
        if(i==put_.load()) {
            if(error_)std::rethrow_exception(error_);
            return false;
        }
        std::swap(out,frames_[i%depth]);
        take_=i+1;
        return true;
    }
};
#endif
// These three table entries do not exist on the original GameCube disc.
// Only that edition may omit them. Verify its stored pair (both images
// are uncompressed), without accepting a missing movie as an edition flag.
bool gamecube_omission(const std::string& root,const std::string& name) {
    if(name!="04_GUM_e.mad" && name!="NASCAR.mad" && name!="THX_logo.mad")return false;
    constexpr std::size_t gc=2;
    const auto matches=[&](const char* path,std::streamoff bytes,std::string_view digest) {
        std::ifstream file(root+path,std::ios::binary|std::ios::ate);
        if(!file || file.tellg()!=bytes)return false;
        file.seekg(0);
        Sha256 hash;
        std::array<char,8192> buffer;
        while(bytes>0) {
            const auto n=std::min<std::streamoff>(bytes,buffer.size());
            if(!file.read(buffer.data(),n))return false;
            hash.update(buffer.data(),static_cast<std::size_t>(n));
            bytes-=n;
        }
        return sha256_hex(hash.finish())==digest;
    };
    return matches("/Global/GLOBALB.BUN",1034656,grid_identity::globals[gc]) &&
           matches("/FrontEnd/FrontB.lzc",3771380,grid_identity::fronts[gc]);
}

class MovieAudio {
    MovieReader& movie_;
    std::vector<std::int16_t> chunk_;
    std::size_t cursor_=0;
    std::array<std::int16_t,2> a_{},b_{};
    unsigned phase_=0;
    bool started_=false,eof_=false;
public:
    std::atomic<std::uint64_t> rendered{0};
    std::atomic<bool> finished{false};
    explicit MovieAudio(MovieReader& m):movie_(m){}
    bool sample(std::array<std::int16_t,2>& value) {
        if(cursor_==chunk_.size()) {
            if(!movie_.next_audio(chunk_)) return false;
            cursor_=0;
        }
        value={chunk_[cursor_],chunk_[cursor_+1]};cursor_+=2;return true;
    }
    void render(std::int16_t* dest,std::size_t frames) {
        if(!started_) {
            if(!sample(a_)) throw std::runtime_error("empty movie audio");
            if(!sample(b_)) {b_=a_;eof_=true;}
            started_=true;
        }
        const auto duration=(movie_.audio_frames()*48000+movie_.audio_rate()-1)/movie_.audio_rate();
        auto count=rendered.load();
        for(std::size_t i=0;i<frames;++i) {
            if(count>=duration) { dest[i*2]=dest[i*2+1]=0;finished=true;continue; }
            for(unsigned ch=0;ch<2;++ch)
                dest[i*2+ch]=static_cast<std::int16_t>((std::int64_t(a_[ch])*(48000-phase_)+std::int64_t(b_[ch])*phase_)/48000);
            ++count;
            phase_+=movie_.audio_rate();
            if(phase_>=48000) {
                phase_-=48000;a_=b_;
                if(!eof_ && !sample(b_)) {b_=a_;eof_=true;}
            }
        }
        rendered=count;
    }
};
IntroOutcome control_outcome(IntroControl c) {
    return c==IntroControl::quit?IntroOutcome::quit:IntroOutcome::skipped;
}
}
static IntroResult play_sequence(const std::string& root,const char* const* names,std::size_t count,
                                 const IntroPoll& poll,const IntroPresent& present) {
    IntroResult result;
    if(!poll||!present) {result.outcome=IntroOutcome::error;result.error="intro callbacks missing";return result;}
    try {
        for(std::size_t index=0;index<count;++index) {
            const auto* name=names[index];
            const auto initial=poll(); if(initial!=IntroControl::continue_playback) {result.outcome=control_outcome(initial);return result;}
            const std::string basename(name);
            if(gamecube_omission(root,basename)) {
                result.outcome=IntroOutcome::skipped;return result;
            }
            MovieReader movie(root+"/Movies/"+basename,
                root+"/Movies720/"+basename.substr(0,basename.size()-4)+".nfm");
            MovieFrame frame;
#ifdef NFSU_VITA_MOVIES
            VitaMovieQueue pictures(movie);
#endif
            const auto decode=[&](std::uint64_t played) {
#ifdef NFSU_VITA_MOVIES
                // Avoid converting 512x512 YUV to RGBA and scaling to a
                // 1280x720 intermediate in software on the handheld.
                return pictures.next(frame,played,poll);
#else
                (void)played;
                return movie.next_video(frame);
#endif
            };
            if(!decode(0)) throw std::runtime_error("movie contains no video");
#ifdef NFSU_VITA_MOVIES
            // The first GXM submission can create display resources. Do
            // this before starting the clock so the logo cannot run ahead.
            frame.display_width=640;frame.display_height=480;
            present(frame);
            const auto first_end=frame.timestamp_units+frame.duration_units;
            bool video=decode(0);
            std::uint64_t video_end=first_end;
#else
            bool video=true;
            std::uint64_t video_end=0;
#endif
            MovieAudio pcm(movie);
            // Join the output worker before inspecting decoder state on
            // the presentation thread. A broken device permits silent
            // playback. Corrupt media is still a playback error.
            std::atomic<bool> decode_error{false};
            audio::Output output;
            std::string error;
            bool audible=output.start([&](std::int16_t* dest,std::size_t frames){
                try {pcm.render(dest,frames);}
                catch(...){decode_error=true;throw;}
            },error);
            if(!audible)output.stop();
            const auto ticks=[](){
                return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count());
            };
            constexpr std::uint64_t ticks_per_second=1000000;
            auto origin=ticks();
            std::uint64_t resume=0;
            unsigned no_progress_polls=0;
            std::uint64_t last_clock=0;
            const auto audio_end=(movie.audio_frames()*48000+movie.audio_rate()-1)/movie.audio_rate();
            for(;;) {
                const auto c=poll();
                if(c!=IntroControl::continue_playback) {result.outcome=control_outcome(c);output.stop();return result;}
                auto clock=last_clock;
                if(audible){
                    // A suspended app has no active polls. Keep device
                    // time as master until a real failure or active stall.
                    if(output.error().empty()){
#ifdef NFSU_VITA_MOVIES
                        clock=std::max(clock,output.movie_position());
#else
                        clock=std::max(clock,output.stats().played_frames);
#endif
                        if(clock!=last_clock)no_progress_polls=0;
                        else ++no_progress_polls;
                    }else no_progress_polls=2001;
                    if(no_progress_polls>2000){
                        output.stop();
                        audible=false;resume=clock;origin=ticks();
                    }
                }
                if(decode_error.load())throw std::runtime_error("movie audio decode failed");
                if(!audible){
                    clock=resume+(ticks()-origin)*48000/ticks_per_second;
                    // Continue validating the original audio stream, using
                    // bounded work so a skip or quit still gets polled.
                    if(!pcm.finished && pcm.rendered.load()<=clock){
                        std::array<std::int16_t,2048> discard;
                        pcm.render(discard.data(),1024);
                    }
                }
                last_clock=clock;
                if(video && clock*65535>=frame.timestamp_units*48) {
                    // Still decode every predictive frame when presentation is
                    // late; only presentation can be dropped safely.
                    // All three original Movie objects use Size 640x480.
                    // The MAD samples are non-square; native type7 rendering
                    // uses FNG geometry, not the encoded texture aspect.
                    frame.display_width=640;frame.display_height=480;
                    if(clock*65535<(frame.timestamp_units+frame.duration_units)*48) present(frame);
                    video_end=frame.timestamp_units+frame.duration_units;
                    video=decode(clock);
                    continue;
                }
                if(!video && pcm.finished && clock>=audio_end && clock*65535>=video_end*48) {
                    output.stop();
                    if(decode_error.load())throw std::runtime_error("movie audio decode failed");
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            ++result.movies_completed;
        }
    } catch(IntroControl c) {result.outcome=control_outcome(c);}
    catch(const std::exception& e) {result.outcome=IntroOutcome::error;result.error=e.what();}
    return result;
}
IntroResult play_career_movie(const std::string& root,const std::string& name,
                              const IntroPoll& poll,const IntroPresent& present) {
    if(name.size()<5 || name.size()>32 || name.substr(name.size()-4)!=".mad" ||
       name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.")!=std::string::npos ||
       name.find("..")!=std::string::npos) {
        IntroResult result;result.outcome=IntroOutcome::error;result.error="invalid career movie basename";return result;
    }
    const char* names[]={name.c_str()};return play_sequence(root,names,1,poll,present);
}
IntroResult play_original_intro(const std::string& root,const IntroPoll& poll,const IntroPresent& present) {
    return play_sequence(root,sequence,std::size(sequence),poll,present);
}
IntroResult play_underground_prologue(const std::string& root,const IntroPoll& poll,const IntroPresent& present) {
    // Original MU_UG_NewCareerFMV replaces the authored placeholder "carsel"
    // with this event0 string. It is separate from the boot e3_title movie.
    constexpr const char* movie[]={kUndergroundPrologueMovie};
    return play_sequence(root,movie,1,poll,present);
}
IntroResult play_underground_epilogue(const std::string& root,const IntroPoll& poll,const IntroPresent& present) {
    // UG0 victory bypasses PostRaceResults/StyleAnimator (49E14D/49E0C9),
    // then selects MU_UG_NewCareerExtroFMV (4AB78B..4AB7AE). Its constructor
    // formats event0+0xC4 with %s_S for the fresh-career branch (4E880A).
    constexpr const char* movie[]={"02_FAN_s.mad"};
    return play_sequence(root,movie,1,poll,present);
}
} // namespace nfsu
