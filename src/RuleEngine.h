#pragma once

#include "RuleModel.h"

#include <string>
#include <string_view>

namespace OS::Rules {
    class RuleEngine {
    public:
        // Derive the target for this snapshot and compare it to what is applied
        [[nodiscard]] Decision Evaluate(const RuleSet& a_rules, const WorldSnapshot& a_snapshot);

        // The caller accepted a decision and is requesting the refresh. Opens
        // the dwell window and records the new applied target.
        void NoteApplied(const Decision& a_decision, double a_nowSeconds);

        void SetPinned(std::string a_outfitName);
        void ClearPin();
        [[nodiscard]] bool IsPinned() const { return pinned_; }

        // What this engine last dressed the player in. kKeep means it has applied nothing, kRealGear that it took their
        // outfit off, kOutfit that it named one
        [[nodiscard]] Base AppliedBase() const {
            return hasApplied_ ? applied_.base : Base{};
        }

        void RenamePin(std::string_view a_from, std::string_view a_to);

        // Post-load reconstruction: the co-save knows which rule was applied, but the overlay it produced was never
        // persisted
        void ResetForLoad();

        // Forgets what this engine last applied and clears the dwell clock, forcing the next Evaluate to re-derive
        // instead of comparing equal against stale applied_ state and reporting kNoChange forever
        void ForgetApplied();

        void SetMinDwellSeconds(float a_seconds) { minDwell_ = a_seconds; }

        void BypassDwellOnce() { bypassUserEdit_ = true; }

    private:
        Target applied_{};
        bool   hasApplied_{ false };
        double appliedAt_{ 0.0 };
        float  minDwell_{ 5.0f };
        bool   pinned_{ false };
        std::string pinnedName_;
        bool   prevInCombat_{ false };
        bool   prevSneaking_{ false };
        bool   prevSwimming_{ false };
        bool   prevMounted_{ false };
        bool   prevInDialogue_{ false };
        // Not a live "is casting" read
        bool   prevCasting_{ false };
        bool   hasPrevState_{ false };

        // A player action has happened and the character has not been re-dressed for it yet
        bool bypassCombat_{ false };
        bool bypassSneaking_{ false };
        bool bypassSwimming_{ false };
        bool bypassMounted_{ false };
        bool bypassDialogue_{ false };
        bool bypassCasting_{ false };

        bool bypassUserEdit_{ false };
    };

    // ---- one apply pass when the editor closes -----------------------------
    [[nodiscard]] inline constexpr bool ShouldApplyOnEditorExit(bool a_engineEnabled,
                                                                bool a_outfitsChanged) {
        return !a_engineEnabled && a_outfitsChanged;
    }

    // ---- and whether the pin comes off, which is a separate question --------
    [[nodiscard]] inline constexpr bool ShouldClearPinOnEditorExit(bool a_outfitsChanged,
                                                                   bool a_leftOnRulesPick) {
        return a_outfitsChanged || a_leftOnRulesPick;
    }

    // ---- is there anything for a pin to hold off -----------------------------
    [[nodiscard]] inline bool AnyRuleCanApply(const RuleSet& a_rules) {
        for (const auto& r : a_rules) {
            if (r.enabled && !r.invalid) {
                return true;
            }
        }
        return false;
    }
}  // namespace OS::Rules
