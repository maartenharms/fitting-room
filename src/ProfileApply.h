#pragma once

#include "ProfileCodec.h"
#include "ProfilePlan.h"

namespace RE {
    class Actor;
}

// The apply half of W1: run a profile's blocks onto the player in ProfilePlan's order
namespace OS::ProfileApply {
    // Apply a_profile to a_player, taking only the blocks a_boxes leaves on (full apply passes ProfilePlan::AllOn())
    void Apply(RE::Actor* a_player, const ProfileCodec::Profile& a_profile,
               const ProfilePlan::Participation& a_boxes);

    // Whether an Apply is between its first step and its settle refresh
    [[nodiscard]] bool InFlight();

    [[nodiscard]] bool SwitchSettling();

    void NoteLoadBoundary();
}  // namespace OS::ProfileApply
