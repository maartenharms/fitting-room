#pragma once

#include "Outfit.h"  // DyeTarget, WeaponClass, WeaponHand, ChannelForShapeIndex

#include <cmath>  // the burst curve
#include <cstddef>
#include <cstdint>

namespace OS::DyeFlash {
    // How long the whole burst lasts
    inline constexpr double kHoldSeconds = 1.05;

    // A burst, not a hold, and that is the point
    inline constexpr int kBurstPulses = 3;

    // The overlays page takes one pulse, not three, because players asked for a single flash
    inline constexpr int kSinglePulse = 1;

    inline constexpr double kOnePulseSeconds = kHoldSeconds / kBurstPulses;

    inline constexpr float kLitEmissiveMult = 6.0f;

    // The trough is zero, not the original value, and that is what makes the blink read as a blink
    inline constexpr float kDarkEmissiveMult = 0.0f;

    // Where in the burst a given moment sits, as a multiplier to write
    [[nodiscard]] inline float BurstMultAt(double a_elapsed, double a_hold,
                                           int a_pulses = kBurstPulses) {
        if (a_hold <= 0.0 || a_elapsed <= 0.0 || a_elapsed >= a_hold || a_pulses < 1) {
            return kDarkEmissiveMult;
        }
        const double phase = (a_elapsed / a_hold) * static_cast<double>(a_pulses);
        const double f     = phase - std::floor(phase);
        // 0 at f=0, 1 at f=0.5, 0 at f=1.
        const double shape = 0.5 - 0.5 * std::cos(f * 2.0 * 3.14159265358979323846);
        return static_cast<float>(shape * static_cast<double>(kLitEmissiveMult));
    }

    struct Key {
        DyeTarget     target{ DyeTarget::kArmour };
        std::uint32_t slotBit{ 0 };                       // kArmour only
        WeaponClass   weaponClass{ WeaponClass::Sword };  // kWeapon only
        WeaponHand    weaponHand{ WeaponHand::Both };     // kWeapon only
        std::size_t   channel{ 0 };
    };

    [[nodiscard]] inline constexpr bool operator==(const Key& a_l, const Key& a_r) {
        return a_l.target == a_r.target && a_l.slotBit == a_r.slotBit &&
               a_l.weaponClass == a_r.weaponClass && a_l.weaponHand == a_r.weaponHand &&
               a_l.channel == a_r.channel;
    }

    enum class Teardown {
        kNotArmed,       // nothing is lit, nothing to do
        kHold,           // lit and it stays lit
        kEditorClosed,   // the editor went away under it
        kTargetChanged,  // the editor is dressing somebody else now
        kSuperseded,     // a different stripe was clicked
        kExpired         // the hold elapsed
    };

    // Order is deliberate and it is not "SOONEST FIRST"
    [[nodiscard]] inline constexpr Teardown Classify(bool a_armed, bool a_editorOpen,
                                                     bool a_targetSame, bool a_superseded,
                                                     double a_now, double a_until) {
        if (!a_armed) {
            return Teardown::kNotArmed;
        }
        if (!a_editorOpen) {
            return Teardown::kEditorClosed;
        }
        if (!a_targetSame) {
            return Teardown::kTargetChanged;
        }
        if (a_superseded) {
            return Teardown::kSuperseded;
        }
        if (a_now >= a_until) {
            return Teardown::kExpired;
        }
        return Teardown::kHold;
    }

    // A switch with no default, on purpose. /we4062 is on, so a new Teardown enumerator fails the build here rather
    // than falling through to "keep it lit"
    [[nodiscard]] inline constexpr bool EndsIt(Teardown a_t) {
        switch (a_t) {
            case Teardown::kNotArmed:
            case Teardown::kHold:
                return false;
            case Teardown::kEditorClosed:
            case Teardown::kTargetChanged:
            case Teardown::kSuperseded:
            case Teardown::kExpired:
                return true;
        }
        return true;  // unreachable; ends it, because that is the safe answer
    }

    // ---- what a stripe actually owns ---------------------------------------
    [[nodiscard]] inline constexpr std::size_t ShapesOwnedByChannel(std::size_t a_channel,
                                                                    std::size_t a_shapeCount) {
        if (a_channel >= kDyeChannelCount) {
            return 0;
        }
        if (a_channel == kDyeChannelCount - 1) {
            return a_shapeCount > a_channel ? a_shapeCount - a_channel : 0;
        }
        return a_channel < a_shapeCount ? 1 : 0;
    }

    // Nothing to light: a stripe past the end of what this garment has
    [[nodiscard]] inline constexpr bool OwnsNothing(std::size_t a_channel,
                                                    std::size_t a_shapeCount) {
        return ShapesOwnedByChannel(a_channel, a_shapeCount) == 0;
    }

    // Whether a click should arm anything at all
    [[nodiscard]] inline constexpr bool WorthFlashing(std::size_t a_channel,
                                                      std::size_t a_shapeCount) {
        return !OwnsNothing(a_channel, a_shapeCount);
    }
}  // namespace OS::DyeFlash
