#pragma once
#include "nfsu/career.h"
#include <utility>

namespace nfsu {
enum class RaceReturn { menu, restart, intro_won, quit_tournament, restart_tournament, sweep_complete };

inline unsigned career_round(const CareerProfile& p) noexcept {
    return p.tournament.event==p.selected_event?p.tournament.round:0U;
}
using CareerMapKey=std::pair<unsigned,unsigned>;
inline CareerMapKey career_map_key(const CareerProfile& p) noexcept {
    return {p.selected_event,career_round(p)};
}

// Older saves could return to the map with standings still attached.
// Resume them before dispatching map inputs, just like a saved briefing.
inline void resume_career_tournament(CareerProfile& p) noexcept {
    if(p.page==CareerPage::map&&career_round(p))p.page=CareerPage::briefing;
}
inline bool cycle_career_difficulty(CareerProfile& p,bool previous) noexcept {
    if(p.page!=CareerPage::briefing||career_round(p))return false;
    p.difficulty=(p.difficulty+(previous?2:1))%3;
    return true;
}

class CareerTournamentLeave {
public:
    enum class Action { ordinary, ask, waiting, cancel, abandon };
    static constexpr const char* prompt="Leave tournament and lose all standings?";
    Action input(const CareerProfile& p,bool back,bool accept) noexcept {
        if(waiting_) {
            if(!back&&!accept)return Action::waiting;
            waiting_=false;
            return back?Action::cancel:Action::abandon;
        }
        if(!back||p.page!=CareerPage::briefing||!career_round(p))return Action::ordinary;
        waiting_=true;
        return Action::ask;
    }
private:
    bool waiting_=false;
};

// The only publication point for a numbered career attempt. The caller's
// store updates the live profile only after its durable write succeeds.
template<class Store>
bool publish_career_attempt(const CareerCatalog& career,const CareerProfile& profile,
    RaceReturn outcome,unsigned place,const std::array<unsigned,4>& places,int style,
    const CareerRaceReport& report,const Store& store,std::string& error) {
    auto next=profile;
    next.magazine_pending|=report.magazine_records;
    record_career_statistics(next.statistics,
        career.statistics_track_mask(profile.selected_event,career_round(profile)),report);
    if(outcome==RaceReturn::restart||outcome==RaceReturn::restart_tournament) {
        if(outcome==RaceReturn::restart_tournament)next.tournament={profile.selected_event,0,{}};
        ++next.restarts;
    }else if(!apply_career_race_result(career,next,place,places,style,error,report.finished_normally)) {
        return false;
    }
    store(next);
    return true;
}
}
