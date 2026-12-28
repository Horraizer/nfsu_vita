#pragma once

namespace nfsu {
class RaceSession;
struct RaceRivalPlans;

// RaceRun synchronously installs the stock human and rival road callbacks.
// A public advance_planned call may provide arbitrary callbacks that read
// or write other actors. Never dispatch those calls to the physics worker.
class VitaBuiltinPlans {
    inline static const VitaBuiltinPlans* active_=nullptr;
    const VitaBuiltinPlans* previous_=active_;
    const RaceSession* session_;
    const RaceRivalPlans* plans_;
public:
    VitaBuiltinPlans(const RaceSession* session,const RaceRivalPlans* plans)
        :session_(session),plans_(plans){active_=this;}
    VitaBuiltinPlans(const VitaBuiltinPlans&)=delete;
    ~VitaBuiltinPlans(){active_=previous_;}
    static bool match(const RaceSession* session,const RaceRivalPlans* plans){
        // A held grid has no rival plan. It still needs the exact
        // session installed by RaceRun; public callers have no scope.
        return active_&&active_->session_==session&&active_->plans_==plans;
    }
};
} // namespace nfsu
