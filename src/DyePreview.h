#pragma once

#include "DyeFlash.h"  // Key: a stripe named the way the editor names one
#include "Outfit.h"

#include <cstdint>

namespace OS::DyePreview {
    inline constexpr double kArmDelaySeconds = 0.18;

    struct State {
        bool          armed{ false };
        std::uint32_t actorId{ 0 };  // FormID of the actor the editor is dressing
        DyeFlash::Key key{};         // the ringed stripe
        DyeChannel    channel{};
    };

    // What one frame's hover does to the debounce
    enum class Hover {
        kClear,   // no candidate: whatever is armed or pending comes down
        kKeep,    // armed candidate unchanged, or pending still inside the dwell
        kRepend,  // a new candidate starts its dwell
        kArm      // the pending candidate dwelt long enough
    };

    [[nodiscard]] constexpr Hover Decide(bool a_hasCandidate, bool a_sameAsArmed,
                                         bool a_sameAsPending, double a_now,
                                         double a_pendingSince, double a_delay) {
        if (!a_hasCandidate) {
            return Hover::kClear;
        }
        if (a_sameAsArmed) {
            return Hover::kKeep;
        }
        if (!a_sameAsPending) {
            return Hover::kRepend;
        }
        if (a_now - a_pendingSince >= a_delay) {
            return Hover::kArm;
        }
        return Hover::kKeep;
    }

    enum class Teardown {
        kUnhovered,     // the mouse left the swatch
        kCommitted,
        kEditorClosed,  // the editor went away under it
        kTargetChanged  // the editor is dressing somebody else now
    };

    // Does the armed preview name this node walk?
    [[nodiscard]] constexpr bool Hits(const State& a_s, DyeTarget a_target,
                                      std::uint32_t a_viaSlot, WeaponClass a_cls,
                                      WeaponHand a_hand) {
        if (!a_s.armed || a_s.key.target != a_target) {
            return false;
        }
        if (a_s.key.channel >= kDyeChannelCount) {
            return false;
        }
        switch (a_target) {
            case DyeTarget::kArmour:
                return a_s.key.slotBit == a_viaSlot;
            case DyeTarget::kWeapon:
                return a_s.key.weaponClass == a_cls && a_s.key.weaponHand == a_hand;
            case DyeTarget::kEyes:
            case DyeTarget::kHair:
                // Hair is facegen-painted actor-base state the walk never touches; a preview that wrote it would be the
                // staged-write bug in different clothes
                return false;
            case DyeTarget::kHeadPart:
                return false;
        }
        return false;
    }

    // The substitution itself: the staged slot dye with the previewed channel in place of the staged one, when the key
    // names this walk
    [[nodiscard]] constexpr SlotDye WithPreview(SlotDye a_dye, const State& a_s,
                                                DyeTarget a_target, std::uint32_t a_viaSlot,
                                                WeaponClass a_cls, WeaponHand a_hand) {
        if (Hits(a_s, a_target, a_viaSlot, a_cls, a_hand)) {
            a_dye.channels[a_s.key.channel] = a_s.channel;
        }
        return a_dye;
    }
}  // namespace OS::DyePreview
