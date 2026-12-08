#pragma once

#include "EditorGate.h"  // PaneMode

#include <imgui.h>  // ImVec2, for the anchors a card points at

#include <cstdint>

namespace OS::Tutorial {
    // What a card can point at
    enum class Anchor : std::uint8_t {
        kNone = 0,
        kRail,         // the page switcher down the left edge
        kOutfitTabs,   // the saved-outfit tab strip
        kAddOutfitTab, // the "+" at the end of that strip, on its own
        kSlotRow,      // the slot list
        kTargetName,   // who is being dressed; a control, though it reads as a label
        kApply,
        kDyeTiles,     // the garment tiles, left half of the dye page
        kDyePalette,   // the colours, right half of the dye page
        kPresetList,   // the preset browser's results
        kPresetTabs,   // Discovered / Curated / Exported, above that list
        kShapeSliders, // the slider surface on the Shape page
        kBodyLibrary,  // the preset list on the left of Body Studio
        kNewRuleButton,    // "+ New Rule" in the Rules toolbar, always drawn
        kRuleStarters,     // the "start from one of these" row on an empty Rules page
        kRuleList,         // the cards themselves, once there is one to point at
        // The first editable row's buttons, not every row's
        kRuleAddCondition, // "+ Condition" on that card
        kRuleAddEffect,    // "+ Effect" on that card
        kOverlayLayers,    // the location accordions and their layer rows
        kOverlayTextures,  // the texture card grid on the right
        kMakeupSections,   // the makeup accordions at the bottom of the left pane
        kLooksLibrary,     // the saved-looks list down the left of the Looks page
        kLooksParts,       // the per-part checkbox column beside a selected look
        kLooksSave,
        kMenuStudioSettings, // the gear on Menu Studio's button strip, which Menu Studio draws
        kRailSettings,       // FR's own gear on the rail, drawn when Menu Studio's strip isn't
        kCount
    };

    // Record where a control is, for the frame it was drawn on
    void PublishAnchor(Anchor a_anchor, const ImVec2& a_min, const ImVec2& a_max);

    // What a card can ask the player to actually do
    enum class Action : std::uint8_t {
        kNone = 0,
        kSelectedSlot,      // clicked a slot row in the list
        kOpenedRoster,      // clicked the who-is-being-dressed control
        kSelectedDyeStripe, // ringed a piece on a dye tile
        kPickedDyeColour,   // painted the ringed piece from the palette
        kTriedPreset,       // clicked a preset, which only previews it
        kMovedShapeSlider,  // dragged a body or proportion slider
        kPickedBodyPreset,  // opened a body preset in the workbench
        kOpenedPage,        // chose a page on the rail
        kMadeRule,          // pressed a starter or + New Rule, so a rule exists
        // The two halves of the sentence on a card, asked for one at a time
        kAddedCondition,    // put a When clause on a rule
        kAddedEffect,       // put a Then effect on a rule
        kSelectedOverlayLayer, // clicked a layer row on the Overlays page
        kPickedOverlayTexture, // clicked a texture card for the selected layer
        // Selecting, not applying, and that is the only honest ask on this Page
        kSelectedLook,         // clicked a saved look in the Looks library
        kCount
    };

    // Tell the tutorial the player just did something. A no-op unless a step is
    // waiting for exactly this, so call sites need no guard of their own.
    void NotifyAction(Action a_action);

    // Something about this session that decides whether a step can be asked at all
    enum class Requires : std::uint8_t {
        kNone = 0,
        kOtherTargets,  // someone besides the player to dress, so the roster draws
        // kEmptyRuleList lived here and is gone
        kSavedLooks,    // at least one saved look in the library, so one can be picked
        kCount
    };

    // State a session fact
    void SetRequirement(Requires a_requirement, bool a_met);

    // Call from the layout, not at window scope
    void DrawBanner();

    // Whether the editor should show the rail and nothing else
    [[nodiscard]] bool ShowRailOnly();

    // Called from the editor's open reset
    void OnEditorOpened();

    // Call at window scope, once per frame, and nowhere else
    void Draw(EditorGate::PaneMode a_mode, bool a_pageReady);

    // Put every tutorial back. For the settings panel's replay button.
    void ResetAll();
}  // namespace OS::Tutorial
