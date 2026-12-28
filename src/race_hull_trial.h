#pragma once
#include "nfsu/race_contacts.h"

namespace nfsu::contact_detail {
// Internal midpoint queries use the same immutable hulls as a successful
// endpoint query. No other state participates in witness selection.
struct TrialPose {
    VehicleVec3 position;
    PlayerRigidMatrix axes;
};
bool trial_hulls(const TrialPose&,const VehicleSpec&,const RaceContactBox&,
    const TrialPose&,const VehicleSpec&,const RaceContactBox&,RaceHullQuery&,RaceHullCache&);
bool trial_polygon(const TrialPose&,const VehicleSpec&,const RaceContactBox&,
    const std::array<ContactVector,4>&,const ContactVector&,bool,RaceHullQuery&,RaceHullCache&);
}
