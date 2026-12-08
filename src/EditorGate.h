#pragma once

#include "CostMode.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace OS::EditorGate {
    // What the Lore-friendly playstyle button should set the cost to
    [[nodiscard]] inline constexpr CostMode LorePresetCostMode(bool a_seamstoneAvailable) {
        return a_seamstoneAvailable ? CostMode::kCharge : CostMode::kGold;
    }

    // What the editor hotkey should do this press.
    enum class GateAction { kIgnore, kClose, kOpen, kNeedContext, kNeedSeamstone };

    enum class PaneMode : std::uint8_t {
        kStyles  = 0,
        kPresets = 1,
        kDye     = 2,
        kRules   = 3,
        kBodyStudio = 4,
        kShape      = 5,
        kOverlays   = 6,
        kProfiles   = 7,  // the Looks page (W2); "Profiles" in code, per spec
    };

    // Whether a transition changes the preset preview suppression, and which way
    enum class PreviewSuppression { kUnchanged, kOn, kOff };

    // What switching the editor from one pane mode to another has to do.
    struct PaneTransition {
        bool               clearShowcaseSel    = false;
        bool               requestShowcaseTabs = false;
        PreviewSuppression preview             = PreviewSuppression::kUnchanged;
        bool               restageEditBuffer   = false;
        bool               armDyeDump          = false;
    };

    // Every ordered pair of modes is one click apart on the mode rail
    [[nodiscard]] inline PaneTransition PlanPaneTransition(PaneMode a_from,
                                                           PaneMode a_to) {
        PaneTransition t{};
        if (a_from == a_to) {
            return t;
        }

        switch (a_from) {
            case PaneMode::kPresets:
                t.clearShowcaseSel = true;
                t.preview          = PreviewSuppression::kOff;
                // No restage on the way into Rules: the rules-mode detector discards staging on the next frame, so
                // restaging would rebuild the character only to undo it
                t.restageEditBuffer = a_to != PaneMode::kRules;
                break;
            case PaneMode::kStyles:
            case PaneMode::kDye:
            case PaneMode::kRules:
            case PaneMode::kBodyStudio:
            // Nothing to undo on the way out of Shape, Overlays or Profiles
            case PaneMode::kOverlays:
            case PaneMode::kShape:
            case PaneMode::kProfiles:
                break;
        }

        switch (a_to) {
            case PaneMode::kPresets:
                t.clearShowcaseSel    = true;
                t.requestShowcaseTabs = true;
                t.preview             = PreviewSuppression::kOn;
                break;
            case PaneMode::kDye:
                t.armDyeDump = true;
                break;
            case PaneMode::kStyles:
            case PaneMode::kRules:
            case PaneMode::kBodyStudio:
            case PaneMode::kShape:
            case PaneMode::kOverlays:
            case PaneMode::kProfiles:
                break;
        }
        return t;
    }

    // Should leaving this page stop and ask first?
    [[nodiscard]] inline constexpr bool ShouldWarnOnLeave(bool a_dirty, PaneMode a_from,
                                                          PaneMode a_to) {
        return a_dirty && a_from != a_to;
    }

    [[nodiscard]] inline GateAction DecideGate(bool isOpen, bool wantsText,
                                               bool canOpenHere, bool seamstoneOk,
                                               bool gameWantsText) {
        if (gameWantsText) {
            return GateAction::kIgnore;
        }
        if (isOpen) {
            return wantsText ? GateAction::kIgnore : GateAction::kClose;
        }
        if (!seamstoneOk) {
            return GateAction::kNeedSeamstone;
        }
        if (!canOpenHere) {
            return GateAction::kNeedContext;
        }
        return GateAction::kOpen;
    }

    // Should the dye pane's Special fold be forced shut this frame?
    [[nodiscard]] inline constexpr bool ForceSpecialFoldClosed(bool a_visibleNow,
                                                              bool a_visibleBefore,
                                                              bool a_colourPicked) {
        // Nothing to force while it is not on screen, or the request is spent
        // on a frame that cannot use it and the reappearance slips through.
        return a_visibleNow && (!a_visibleBefore || a_colourPicked);
    }

    // Reconcile the dirty flag against what actually differs from the committed outfit
    [[nodiscard]] inline constexpr bool StillDirty(bool a_pushed,
                                                   std::uint32_t a_changedSlots,
                                                   bool a_bodyEdited, bool a_hairEdited,
                                                   bool a_dyeEdited) {
        return a_pushed &&
               (a_changedSlots > 0 || a_bodyEdited || a_hairEdited || a_dyeEdited);
    }

    // Free-form saves as you go; lore-friendly keeps its Apply button
    [[nodiscard]] inline constexpr bool ShouldAutoApply(bool a_dirty, bool a_charging,
                                                        std::uint64_t a_pendingCost,
                                                        bool          a_readOnly,
                                                        bool          a_widgetActive) {
        return a_dirty && !(a_charging && a_pendingCost > 0) && !a_readOnly &&
               !a_widgetActive;
    }

    // Whether a slot row should say its style has nothing underneath it
    [[nodiscard]] inline constexpr bool ShouldWarnNoWornGear(bool a_hasStyle,
                                                             bool a_styleResolves,
                                                             bool a_canApplyStyle) {
        return a_hasStyle && a_styleResolves && !a_canApplyStyle;
    }

    // Whether a slot row should say its style shows in the fitting room only
    [[nodiscard]] inline constexpr bool ShouldWarnPreviewOnly(bool a_hasStyle,
                                                              bool a_styleResolves,
                                                              bool a_canApplyHere,
                                                              bool a_canApplyOutside) {
        return a_hasStyle && a_styleResolves && a_canApplyHere && !a_canApplyOutside;
    }

    // The weapon side: whether a weapon row should say the character carries no weapon this mod can reach
    [[nodiscard]] inline constexpr bool ShouldWarnNoEngineWeapon(
        bool a_hasStyle, bool a_styleResolves, bool a_engineHasClass) {
        return a_hasStyle && a_styleResolves && !a_engineHasClass;
    }

    [[nodiscard]] inline constexpr bool ShouldCloseForLostHost(
        bool a_openedFromSam, bool a_samStillOpen) {
        return a_openedFromSam && !a_samStillOpen;
    }

    // Whether the editor should swallow this Escape rather than let the host menu have it
    [[nodiscard]] inline constexpr bool ShouldConsumeHostEscape(bool a_editorOpen,
                                                                bool a_openedFromSam,
                                                                bool a_wantsText) {
        return a_editorOpen && a_openedFromSam && !a_wantsText;
    }

    // Whether the editor window's own Escape handler should act on this press
    [[nodiscard]] inline constexpr bool ShouldCloseOnOwnEscape(
        bool a_flickMenuOpen, bool a_flickMenuOpenLastFrame) {
        return !a_flickMenuOpen && !a_flickMenuOpenLastFrame;
    }

    // A showcase preset may become a saved outfit only when there is a valid selection, the library has room, and
    // lore-friendly mode's collection gate is satisfied
    [[nodiscard]] inline bool CanSaveShowcase(bool a_haveSelection, bool a_libraryFull,
                                              bool a_collectionOnly,
                                              bool a_ownsEveryPiece) {
        return a_haveSelection && !a_libraryFull &&
               (!a_collectionOnly || a_ownsEveryPiece);
    }

    // Playstyle owns style visibility completely: free-form sees every installed look, lore-friendly sees collected
    // looks
    [[nodiscard]] inline constexpr bool BrowseCollectedOnly(
        bool a_loreFriendly) {
        return a_loreFriendly;
    }

    // Preset import writes into the current target library
    [[nodiscard]] inline constexpr const char* PresetSaveLabel(
        bool a_targetIsPlayer) {
        return a_targetIsPlayer ? "Save to player outfits"
                                : "Save to follower outfits";
    }
}  // namespace OS::EditorGate
