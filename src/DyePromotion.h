#pragma once

#include "DyeConditions.h"
#include "DyeRules.h"
#include "DyeUnlocks.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace OS {
    // The two fields promotion needs off a dye
    struct DyePromotable {
        std::string id;
        std::string rarity;
    };

    // What one promotion pass did.
    struct PromotionResult {
        // The ids gained by this call, in palette order, so a caller can tell the player what just opened up
        std::vector<std::string> gained;

        // Rarities that matched nothing, and how many dyes each covered
        std::map<std::string, std::size_t> unmatchedRarities;

        // Per-dye rule keys that no dye in the palette claims, sorted
        std::vector<std::string> unmatchedDyeRules;
    };

    [[nodiscard]] PromotionResult Promote(
        const std::vector<DyePromotable>& a_palette, const DyeRuleSet& a_rules,
        const DyeWorldState& a_world, DyeUnlockSet& a_set);

    [[nodiscard]] inline bool CanUseDye(std::string_view    a_id,
                                        const DyeUnlockSet& a_unlocked,
                                        bool                a_unlocksOn) {
        return !a_unlocksOn || a_unlocked.Has(a_id);
    }

    // Does this swatch wear the gold "you just earned this" fold?
    [[nodiscard]] inline constexpr bool ShowsNewDyeMark(bool a_unlocksOn, bool a_locked,
                                                        bool a_acknowledged) {
        return a_unlocksOn && !a_locked && !a_acknowledged;
    }

    [[nodiscard]] inline constexpr int TickIntervalFor(bool a_unlocksOn, int a_iniSeconds) {
        if (!a_unlocksOn || a_iniSeconds <= 0) {
            return 0;  // parked
        }
        // Floored at 5 so a hand-edited 1 cannot ask for the gather every
        // second; capped at ten minutes.
        const int capped = a_iniSeconds > 600 ? 600 : a_iniSeconds;
        return capped < 5 ? 5 : capped;
    }

    [[nodiscard]] inline constexpr bool AnnouncesCards(bool a_unlocksOn, bool a_cardsOn) {
        return a_unlocksOn && a_cardsOn;
    }

    // ---- a poke: one pass soon, on an engine event ----------------------------
    enum class PokeAction : std::uint8_t {
        kWait = 0,  // nothing pending, not due yet, or inside the gap
        kRun,       // run the pass now
        kDrop,      // before the baseline: the first ticks own that window
    };

    [[nodiscard]] inline constexpr PokeAction PokeActionFor(double a_now, double a_due,
                                                            double a_lastRun, bool a_armed,
                                                            double a_minGapSec) {
        if (a_due <= 0.0) {
            return PokeAction::kWait;
        }
        if (!a_armed) {
            return PokeAction::kDrop;
        }
        if (a_now < a_due || a_now - a_lastRun < a_minGapSec) {
            return PokeAction::kWait;
        }
        return PokeAction::kRun;
    }
}  // namespace OS
