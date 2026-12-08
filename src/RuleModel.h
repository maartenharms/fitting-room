#pragma once

#include "Outfit.h"  // SlotEntry, StyleRefKey - reused verbatim

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace OS::Rules {
    // A load-order-independent form reference
    struct FormKey {
        std::string   modName;
        std::uint32_t localFormID{ 0 };

        [[nodiscard]] bool Empty() const { return modName.empty() && localFormID == 0; }
        friend bool operator==(const FormKey&, const FormKey&) = default;
        friend auto operator<=>(const FormKey&, const FormKey&) = default;
    };

    enum class ConditionKind : std::uint8_t {
        kLocation = 0,
        kCell,
        kInterior,
        kWeather,
        kTimeOfDay,
        kCombat,
        kSneaking,
        kSwimming,
        kMounted,
        kWornSlot,
        kAdvanced,
        kDialogue,
        kRegion,
        kVampire,
        // The only condition whose arrival and departure come from different places, and that is what shapes everything
        // about it
        kCasting,
    };

    enum class WeatherFlag : std::uint8_t { kRaining = 0, kSnowing = 1 };

    struct Condition {
        ConditionKind kind{ ConditionKind::kInterior };
        bool          negate{ false };
        // Joined to the next clause by or
        bool          orNext{ false };

        FormKey       form;                              // kLocation, kCell, kRegion
        WeatherFlag   weather{ WeatherFlag::kRaining };   // kWeather
        float         startHour{ 0.0f };                 // kTimeOfDay
        float         endHour{ 0.0f };                   // kTimeOfDay
        std::uint32_t slotBit{ 0 };                      // kWornSlot
        std::string   advancedText;                      // kAdvanced

        friend bool operator==(const Condition&, const Condition&) = default;
    };

    // What a rule puts on the character
    enum class BaseKind : std::uint8_t { kKeep = 0, kRealGear = 1, kOutfit = 2 };

    struct Base {
        BaseKind    kind{ BaseKind::kKeep };
        std::string outfitName;  // kOutfit only

        friend bool operator==(const Base&, const Base&) = default;
    };

    using Overlay = std::map<std::uint32_t, SlotEntry>;  // slot bit -> entry

    struct Rule {
        std::string            id;
        std::string            name;
        bool                   enabled{ true };
        int                    priority{ 0 };
        Base                   base;
        Overlay                overlay;
        std::vector<Condition> conditions;

        // Set by the loader, not serialized: a rule whose Advanced text will
        // not parse, or whose form refs are gone, is kept but never wins.
        bool        invalid{ false };
        std::string invalidReason;

        // Set by the store for pack rules; empty for the save's own rules.
        std::string packName;
    };

    using RuleSet = std::vector<Rule>;  // already in merged evaluation order

    struct WorldSnapshot {
        std::vector<FormKey> locationKeywords;  // current location + parents
        std::vector<FormKey> regions;           // every region the player's cell is in
        FormKey              cell;
        bool                 interior{ false };
        // The vanilla dialogue menu is up
        bool                 inDialogue{ false };
        bool                 vampire{ false };
        bool                 raining{ false };
        bool                 snowing{ false };
        float                gameHour{ 0.0f };
        bool                 inCombat{ false };
        // The player cast something within the hold window
        bool                 casting{ false };
        bool                 sneaking{ false };
        bool                 swimming{ false };
        bool                 mounted{ false };
        std::uint32_t        wornSlotMask{ 0 };
        // Advanced results, resolved engine-side before the pure evaluation.
        // Key is (rule id, clause index within that rule's condition list).
        std::map<std::pair<std::string, std::size_t>, bool> advanced;
        double                                             nowSeconds{ 0.0 };
    };

    enum class Outcome : std::uint8_t {
        kNoChange = 0,  // the derived target already is the applied state
        kApply,
        kSuppressed,    // dwell window still open
        kPaused,        // user pinned a look
    };

    struct Decision {
        Outcome     outcome{ Outcome::kNoChange };
        std::string ruleId;   // kApply/kSuppressed; empty = the no-rule target
        Base        base;     // kApply/kSuppressed
        Overlay     overlay;  // kApply/kSuppressed
        float       dwellRemaining{ 0.0f };  // kSuppressed
        std::string pinnedName;              // kPaused; empty = real gear

        std::string matchedRuleId;

        std::vector<std::string> activeRuleIds;

        Overlay                              activeOverlay;
        std::map<std::uint32_t, std::string> overlaySource;  // slot bit -> rule id
    };

    // Per slot, an overlay entry beats the base outfit's entry
    [[nodiscard]] inline Outfit Compose(const Outfit& a_base, const Overlay& a_overlay) {
        Outfit out = a_base;
        for (const auto& [bit, entry] : a_overlay) {
            if (bit >= kBitCount) {
                continue;
            }
            if (entry.kind == SlotEntry::Kind::kStyle) {
                out.SetStyle(bit, entry.style);
            } else if (entry.kind == SlotEntry::Kind::kHide) {
                out.SetHide(bit);
            }
        }
        return out;
    }

    inline void ToggleOverlayHide(Overlay& a_overlay, std::uint32_t a_bit) {
        if (a_bit >= kBitCount) {
            return;
        }
        const auto it = a_overlay.find(a_bit);
        if (it == a_overlay.end()) {
            a_overlay[a_bit] = SlotEntry{ SlotEntry::Kind::kHide, {} };
            return;
        }
        if (it->second.kind != SlotEntry::Kind::kHide) {
            it->second = SlotEntry{ SlotEntry::Kind::kHide, it->second.style };
            return;
        }
        if (!it->second.style.Empty()) {
            it->second = SlotEntry{ SlotEntry::Kind::kStyle, it->second.style };
        } else {
            a_overlay.erase(it);
        }
    }

    // Overlay equality, hand-written on purpose
    [[nodiscard]] inline bool SameEntry(const SlotEntry& a, const SlotEntry& b) {
        return !SlotDiffers(a, b);
    }

    [[nodiscard]] inline bool SameOverlay(const Overlay& a, const Overlay& b) {
        if (a.size() != b.size()) {
            return false;
        }
        for (const auto& [bit, entry] : a) {
            const auto it = b.find(bit);
            if (it == b.end() || !SameEntry(entry, it->second)) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] inline bool Matches(const Condition& a_c, const WorldSnapshot& a_s,
                                       const std::string& a_ruleId, std::size_t a_index) {
        bool hit = false;
        switch (a_c.kind) {
        case ConditionKind::kLocation:
            // Guarded like kCell: an unset form must never match, not even a blank keyword entry
            if (!a_c.form.Empty()) {
                for (const auto& k : a_s.locationKeywords) {
                    if (k == a_c.form) {
                        hit = true;
                        break;
                    }
                }
            }
            break;
        case ConditionKind::kCell:
            hit = !a_c.form.Empty() && a_s.cell == a_c.form;
            break;
        case ConditionKind::kRegion:
            if (!a_c.form.Empty()) {
                for (const auto& r : a_s.regions) {
                    if (r == a_c.form) {
                        hit = true;
                        break;
                    }
                }
            }
            break;
        case ConditionKind::kDialogue:
            hit = a_s.inDialogue;
            break;
        case ConditionKind::kVampire:
            hit = a_s.vampire;
            break;
        case ConditionKind::kInterior:
            hit = a_s.interior;
            break;
        case ConditionKind::kWeather:
            hit = a_c.weather == WeatherFlag::kRaining ? a_s.raining : a_s.snowing;
            break;
        case ConditionKind::kTimeOfDay:
            // Inclusive start, exclusive end. start > end wraps midnight, so
            // 22 to 6 is the union of [22,24) and [0,6).
            hit = a_c.startHour <= a_c.endHour
                      ? (a_s.gameHour >= a_c.startHour && a_s.gameHour < a_c.endHour)
                      : (a_s.gameHour >= a_c.startHour || a_s.gameHour < a_c.endHour);
            break;
        case ConditionKind::kCombat:
            hit = a_s.inCombat;
            break;
        case ConditionKind::kCasting:
            hit = a_s.casting;
            break;
        case ConditionKind::kSneaking:
            hit = a_s.sneaking;
            break;
        case ConditionKind::kSwimming:
            hit = a_s.swimming;
            break;
        case ConditionKind::kMounted:
            hit = a_s.mounted;
            break;
        case ConditionKind::kWornSlot:
            hit = a_c.slotBit < kBitCount &&
                  (a_s.wornSlotMask & (1u << a_c.slotBit)) != 0;
            break;
        case ConditionKind::kAdvanced: {
            const auto it = a_s.advanced.find({ a_ruleId, a_index });
            hit           = it != a_s.advanced.end() && it->second;
            break;
        }
        }
        return a_c.negate ? !hit : hit;
    }

    [[nodiscard]] inline bool AllMatch(const Rule& a_rule, const WorldSnapshot& a_s) {
        const std::size_t n = a_rule.conditions.size();
        bool groupHit = false;
        for (std::size_t i = 0; i < n; ++i) {
            groupHit = groupHit || Matches(a_rule.conditions[i], a_s, a_rule.id, i);
            const bool groupEnds = !a_rule.conditions[i].orNext || i + 1 == n;
            if (groupEnds) {
                if (!groupHit) {
                    return false;
                }
                groupHit = false;
            }
        }
        return true;
    }

    // Takes a clause out without widening the group it was in
    inline void EraseCondition(Rule& a_rule, std::size_t a_index) {
        if (a_index >= a_rule.conditions.size()) {
            return;
        }
        const bool joinedNext = a_rule.conditions[a_index].orNext;
        a_rule.conditions.erase(a_rule.conditions.begin() +
                                static_cast<std::ptrdiff_t>(a_index));
        if (!joinedNext && a_index > 0) {
            a_rule.conditions[a_index - 1].orNext = false;
        }
    }

    struct Target {
        std::string ruleId;
        Base        base;
        Overlay     overlay;

        friend bool operator==(const Target& a, const Target& b) {
            return a.ruleId == b.ruleId && a.base == b.base &&
                   SameOverlay(a.overlay, b.overlay);
        }
    };

    // Rewrites every rule in a_rules whose kOutfit base names a_from to name a_to instead, and returns how many changed
    [[nodiscard]] inline std::size_t RenameBasesIn(RuleSet& a_rules, const std::string& a_from,
                                                    const std::string& a_to) {
        if (a_from.empty() || a_from == a_to) {
            return 0;
        }
        std::size_t changed = 0;
        for (auto& rule : a_rules) {
            if (rule.base.kind == BaseKind::kOutfit && rule.base.outfitName == a_from) {
                rule.base.outfitName = a_to;
                ++changed;
            }
        }
        return changed;
    }

    [[nodiscard]] inline constexpr const char* RuleStateWord(bool a_enabled, bool a_isWinner) {
        if (!a_enabled) {
            return "Off";
        }
        return a_isWinner ? "Active" : "Waiting";
    }
}  // namespace OS::Rules
