#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace OS::DyeBlend {
    // The order is the wire, the JSON and the stepper at once
    enum class Choice : std::uint8_t {
        kDefault = 0,  // whatever the surface's own setting resolves to
        kSoftLight,
        kMultiply,
        kScreen,
        kOverlay,
        kColour,
        kLuminosity,
        // Appended past the six, and eye-facing only
        kRecolour,
    };

    inline constexpr std::size_t kChoiceCount = 8;

    // An unknown byte defers, it is not the last enumerator
    [[nodiscard]] constexpr Choice ChoiceFromByte(std::uint8_t a_raw) {
        return a_raw < static_cast<std::uint8_t>(kChoiceCount) ? static_cast<Choice>(a_raw)
                                                               : Choice::kDefault;
    }

    // The JSON and INI spelling of each choice, indexed by the byte
    inline constexpr std::string_view kChoiceNames[]{
        "", "softlight", "multiply", "screen", "overlay", "colour", "luminosity",
        // Spellable so a saved dye survives a pack round trip
        "recolour",
    };

    static_assert(std::size(kChoiceNames) == kChoiceCount,
                  "a Choice exists with no spelling, so a dye could carry a blend that "
                  "cannot be written back to its own pack file");

    // An unknown spelling defers, never refuses
    [[nodiscard]] constexpr Choice ChoiceFromName(std::string_view a_name) {
        // Both spellings of colour, because DyeTexture::BlendFromName takes both
        if (a_name == "color") {
            return Choice::kColour;
        }
        for (std::size_t i = 1; i < kChoiceCount; ++i) {
            if (kChoiceNames[i] == a_name) {
                return static_cast<Choice>(i);
            }
        }
        return Choice::kDefault;
    }

    // Empty for kDefault, which is the signal to write no key at all.
    [[nodiscard]] constexpr std::string_view NameForChoice(Choice a_choice) {
        const auto i = static_cast<std::size_t>(a_choice);
        return i < kChoiceCount ? kChoiceNames[i] : std::string_view{};
    }

    // What an INI spelling of the install-wide [Dye] sDyeBlend resolves to, as a Choice
    [[nodiscard]] constexpr Choice ChoiceFromIniName(std::string_view a_name) {
        const auto c = ChoiceFromName(a_name);
        return c == Choice::kDefault || c == Choice::kRecolour ? Choice::kSoftLight : c;
    }
}  // namespace OS::DyeBlend
