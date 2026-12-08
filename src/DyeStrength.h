#pragma once

#include "Outfit.h"

#include <cstdint>

namespace OS {
    // How much of a dye lands. 255 is the colour as chosen, 0 is the neutral, and everything between is the colour
    // walked toward it
    [[nodiscard]] inline constexpr std::uint8_t ApplyDyeStrength(
        std::uint8_t a_component, std::uint8_t a_strength) {
        const int delta  = static_cast<int>(a_component) - static_cast<int>(kDyeNeutral);
        const int scaled = delta * static_cast<int>(a_strength);
        const int moved = scaled >= 0 ? (scaled + 127) / 255 : -((-scaled + 127) / 255);
        return static_cast<std::uint8_t>(kDyeNeutral + moved);
    }

    [[nodiscard]] inline constexpr int DyeStrengthToPercent(std::uint8_t a_strength) {
        return (static_cast<int>(a_strength) * 100 + 127) / 255;
    }

    // Clamps rather than asserting: the slider is bounded, but a translation file or a future caller is not, and a
    // percentage out of range should pin to an endpoint instead of wrapping through the cast
    [[nodiscard]] inline constexpr std::uint8_t DyeStrengthFromPercent(int a_percent) {
        const int p = a_percent < 0 ? 0 : (a_percent > 100 ? 100 : a_percent);
        return static_cast<std::uint8_t>((p * 255 + 50) / 100);
    }

    namespace detail {
        [[nodiscard]] inline constexpr bool DyePercentRoundTrips() {
            for (int p = 0; p <= 100; ++p) {
                if (DyeStrengthToPercent(DyeStrengthFromPercent(p)) != p) {
                    return false;
                }
            }
            return true;
        }
    }  // namespace detail

    static_assert(detail::DyePercentRoundTrips(),
                  "a percentage must survive the byte and read back as itself, or "
                  "the slider handle walks away from the cursor");
    // The endpoints are the two the player will look at hardest, so they are
    // named as well as covered by the loop.
    static_assert(DyeStrengthFromPercent(100) == 255, "full strength is the byte the picker stores");
    static_assert(DyeStrengthFromPercent(0) == 0);
    static_assert(DyeStrengthToPercent(255) == 100, "a channel at full reads as 100%, never 99");
    static_assert(DyeStrengthToPercent(0) == 0);
}  // namespace OS
