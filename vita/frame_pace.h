#pragma once
#include "nfsu/race_run.h"
#include <cstdint>

namespace nfsu {
// A late wake should shorten the next sleep. After an isolated stall,
// advance whole missed refreshes and credit the fractional refresh.
// Subtracting a fixed half refresh from a long interval could give
// the wheel solver 2.5 ticks even after exactly three display periods.
// Sum of delivered intervals plus carry equals elapsed wall time.
class VitaFramePace {
    static constexpr auto period=(1000000ULL+RaceLiveClock::display_hz-1)/RaceLiveClock::display_hz;
    std::uint64_t carry_=0;
    bool overloaded_=false;
    bool quality_=false;
public:
    explicit VitaFramePace(bool quality=false) noexcept :quality_(quality) {}
    void reset() noexcept { carry_=0;overloaded_=false; }
    std::uint64_t wait_ns(std::uint64_t elapsed_ns) const noexcept {
        if(quality_) {
            constexpr auto frame_ns=2000000000ULL/RaceLiveClock::display_hz;
            const auto spent=elapsed_ns+carry_*1000;
            return spent<frame_ns?frame_ns-spent:0;
        }
        return RaceLiveClock::wait_ns(elapsed_ns+carry_*1000);
    }
    std::uint64_t take(std::uint64_t elapsed_us) noexcept {
        const auto available=elapsed_us+carry_;
        if(quality_) {
            // Pace two refreshes and only credit small scheduling slips.
            // Larger stalls still reach the measured simulation clock.
            constexpr auto frame=2000000ULL/RaceLiveClock::display_hz;
            carry_=available>frame&&available-frame<2000?available-frame:0;
            return available-carry_;
        }
        const auto late=available>period ? available-period : 0;
        // Keep continuous overload on measured time. Alternating single
        // and double frames on a consistently slow display causes judder.
        // Measure the fraction against the display rate itself. Three
        // refreshes are 50000 us, while three rounded periods are 50001.
        // Keep a nearly complete refresh if RaceLiveClock rounds it up.
        constexpr auto hz=RaceLiveClock::display_hz;
        constexpr auto half_unit=1000000ULL/(2*3600);
        if(!overloaded_ && available>=2*period-half_unit) {
            const auto fraction=((available%1000000)*hz)%1000000;
            carry_=(fraction+hz/2)/hz;
            if(carry_>=period-half_unit)carry_=0;
        } else carry_=late>period/2 ? period/2 : late;
        overloaded_=late>period/2;
        return available-carry_;
    }
};
}
