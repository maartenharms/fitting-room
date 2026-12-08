#pragma once

namespace OS::BodyStudioLayout {
    // Pure seam for the adaptive workbench
    [[nodiscard]] inline bool UseCompact([[maybe_unused]] bool a_gamepad, float a_width,
                                         float a_fontSize) {
        // Outfit and Dye both retain their split while a controller is active; Body Studio should not jump to another
        // information architecture just because the last input event came from a pad
        return a_width < a_fontSize * 30.0f;
    }

    // The Outfits page's slot list width, so every page's list lines up with it as pages are switched
    [[nodiscard]] inline float LibraryWidth([[maybe_unused]] float a_width, float a_fontSize) {
        return a_fontSize * 13.0f;
    }
}  // namespace OS::BodyStudioLayout
