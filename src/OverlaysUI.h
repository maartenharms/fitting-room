#pragma once

#include <string>

namespace RE {
    class Actor;
}

namespace OS::OverlaysUI {
    // The overlay node the selected layer lives on, for the flash
    [[nodiscard]] const char* SelectedOverlayNode();

    // The node of a layer whose content just changed, taken once and cleared
    [[nodiscard]] std::string TakeChangedNode();

    // A stable string for the current selection, for the driver's change test.
    [[nodiscard]] std::string ShotSelectionKey();

    // The skeleton node this page wants framed, empty when it wants nothing.
    [[nodiscard]] const char* ShotNode();

    // How tight, on the driver's 0 to 1 scale.
    [[nodiscard]] float ShotCloseness();

    // Re-read the character's layers out of RaceMenu, and install the slots if this character has none
    void OnOpen(RE::Actor* a_actor);

    void Draw(RE::Actor* a_actor);
}  // namespace OS::OverlaysUI
