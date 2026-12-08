#pragma once

#include <cstdint>

namespace OS::HeadPartLadder {
    enum class Wear : std::uint8_t {
        kOutfit,   // the outfit named one and it is usable
        kDefault,  // the outfit named none; the character default is usable
        kOwn,      // neither, so restore whatever they had before we touched it
    };

    // What each rung offers
    struct Rungs {
        bool outfitNames{ false };
        bool outfitUsable{ false };
        bool defaultNames{ false };
        bool defaultUsable{ false };
    };

    struct Verdict {
        Wear wear{ Wear::kOwn };
        // A default was stored and lost anyway
        bool defaultPassedOver{ false };
    };

    [[nodiscard]] inline constexpr Verdict Choose(const Rungs& a_r) {
        // The outfit wins even over a usable default, unchanged: it is the more specific statement
        if (a_r.outfitNames && a_r.outfitUsable) {
            return { Wear::kOutfit, false };
        }
        if (a_r.defaultNames && a_r.defaultUsable) {
            return { Wear::kDefault, false };
        }
        // Reported only when a default actually lost
        return { Wear::kOwn, a_r.defaultNames && !a_r.defaultUsable };
    }
}  // namespace OS::HeadPartLadder
