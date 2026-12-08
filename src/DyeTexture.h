#pragma once

#include "PCH.h"

#include "DyeBlend.h"

#include <cstdint>
#include <string_view>

namespace OS::DyeTexture {
    enum class Blend {
        // Soft light, D*D + 2*T*D*(1-D)
        kSoftLight,
        // Take the tint's hue and saturation and carry the source's luminance across as the output's value
        kRecolour,
        // Metallic flake, for the envmap mask
        kFlake,
        // Metallic flake, for the normal map, and the half that actually twinkles
        kFlakeNormal,

        // o = D * T
        kMultiply,
        // o = 1 - (1-D)*(1-T)
        kScreen,
        kOverlay,

        // Photoshop's Color: hue and saturation from the dye, luminance from the garment, and unlike kRecolour it
        // preserves that luminance exactly
        kColour,
        // Photoshop's Luminosity: hue and saturation from the garment, luminance from the dye
        kLuminosity,
    };

    // The three letters a blend contributes to a cache key
    [[nodiscard]] constexpr const char* BlendTag(Blend a_blend) {
        switch (a_blend) {
            case Blend::kSoftLight:
                return "ovl";
            case Blend::kRecolour:
                return "rec";
            case Blend::kFlake:
                return "flk";
            case Blend::kFlakeNormal:
                return "fln";
            case Blend::kMultiply:
                return "mul";
            case Blend::kScreen:
                return "scr";
            case Blend::kOverlay:
                return "ovr";
            case Blend::kColour:
                return "col";
            case Blend::kLuminosity:
                return "lms";
        }
        return "ovl";  // unreachable; the switch is exhaustive and has no default
    }

    // The name a log prints, never a cache key
    [[nodiscard]] constexpr const char* BlendName(Blend a_blend) {
        switch (a_blend) {
            case Blend::kSoftLight:
                return "softlight";
            case Blend::kRecolour:
                return "recolour";
            case Blend::kFlake:
                return "flake";
            case Blend::kFlakeNormal:
                return "flakenormal";
            case Blend::kMultiply:
                return "multiply";
            case Blend::kScreen:
                return "screen";
            case Blend::kOverlay:
                return "overlay";
            case Blend::kColour:
                return "colour";
            case Blend::kLuminosity:
                return "luminosity";
        }
        return "softlight";  // unreachable; the switch is exhaustive
    }

    // The tags are asserted distinct at compile time
    namespace detail {
        inline constexpr Blend kAllBlends[]{
            Blend::kSoftLight, Blend::kRecolour, Blend::kFlake,      Blend::kFlakeNormal,
            Blend::kMultiply,  Blend::kScreen,   Blend::kOverlay,    Blend::kColour,
            Blend::kLuminosity,
        };

        [[nodiscard]] constexpr bool BlendTagsDistinct() {
            for (std::size_t i = 0; i < std::size(kAllBlends); ++i) {
                for (std::size_t j = i + 1; j < std::size(kAllBlends); ++j) {
                    if (std::string_view{ BlendTag(kAllBlends[i]) } ==
                        std::string_view{ BlendTag(kAllBlends[j]) }) {
                        return false;
                    }
                }
            }
            return true;
        }
    }  // namespace detail

    static_assert(detail::BlendTagsDistinct(),
                  "two Blend values share a cache-key tag, so one blend's cached texture "
                  "would be served for the other's request");

    // The INI spelling of a diffuse blend, resolved once per paint pass
    [[nodiscard]] inline Blend BlendFromName(std::string_view a_name) {
        if (a_name == "multiply") {
            return Blend::kMultiply;
        }
        if (a_name == "screen") {
            return Blend::kScreen;
        }
        if (a_name == "overlay") {
            return Blend::kOverlay;
        }
        // Both spellings of colour: the mod's prose is British and Photoshop's
        // menu American.
        if (a_name == "colour" || a_name == "color") {
            return Blend::kColour;
        }
        if (a_name == "luminosity") {
            return Blend::kLuminosity;
        }
        return Blend::kSoftLight;
    }

    // The blends a player may choose, in settings panel order, spelled as the INI spells them
    inline constexpr std::string_view kSelectableBlendNames[]{
        "softlight", "multiply", "screen", "overlay", "colour", "luminosity",
    };

    static_assert(std::size(DyeBlend::kChoiceNames) == std::size(kSelectableBlendNames) + 2,
                  "a player-selectable blend exists with no dye-side choice, or the other "
                  "way about, so a dye and the INI would offer different curves");

    [[nodiscard]] constexpr bool BlendChoiceNamesMatch() {
        for (std::size_t i = 0; i < std::size(kSelectableBlendNames); ++i) {
            if (DyeBlend::kChoiceNames[i + 1] != kSelectableBlendNames[i]) {
                return false;
            }
        }
        return DyeBlend::kChoiceNames[0].empty();
    }

    static_assert(BlendChoiceNamesMatch(),
                  "a dye's blend spelling and the INI's have diverged, so the same word "
                  "would mean two different curves depending on where it was written");

    // What a stored choice resolves to on this surface
    [[nodiscard]] constexpr Blend ResolveDyeBlend(std::uint8_t a_choice, Blend a_fallback) {
        switch (DyeBlend::ChoiceFromByte(a_choice)) {
            case DyeBlend::Choice::kSoftLight:
                return Blend::kSoftLight;
            case DyeBlend::Choice::kMultiply:
                return Blend::kMultiply;
            case DyeBlend::Choice::kScreen:
                return Blend::kScreen;
            case DyeBlend::Choice::kOverlay:
                return Blend::kOverlay;
            case DyeBlend::Choice::kColour:
                return Blend::kColour;
            case DyeBlend::Choice::kLuminosity:
                return Blend::kLuminosity;
            case DyeBlend::Choice::kRecolour:
                return Blend::kRecolour;
            case DyeBlend::Choice::kDefault:
                break;
        }
        // The default arm is the enumerator, not a `default:` label, so
        // widening Choice is a compile error at every site.
        return a_fallback;
    }

    // The ramp a dye asks for, if it asks for one
    struct Ramp {
        std::uint8_t mode{ 0 };
        bool         secondSet{ false };
        std::uint8_t r2{ 0 };
        std::uint8_t g2{ 0 };
        std::uint8_t b2{ 0 };
        // The dye's gloss, carried because an iridescent cubemap build bakes it into the marker mip's alpha as
        // roughness. 128 is neutral, as in DyeMaterial
        std::uint8_t gloss{ 128 };
        // Where metal starts on the piece, the channel's own byte, read only on
        // a region build: the kSplit arm copies it into MaskDye.
        std::uint8_t cut{ 128 };
    };

    struct MaskDye {
        bool         irisSet{ true };
        bool         scleraSet{ false };
        std::uint8_t r{ 0 };
        std::uint8_t g{ 0 };
        std::uint8_t b{ 0 };
        // The per-eye split (heterochromia)
        bool         splitSet{ false };
        std::uint8_t r2{ 0 };
        std::uint8_t g2{ 0 };
        std::uint8_t b2{ 0 };
        // The metal split: the mask as a region, not an iris
        bool         region{ false };
        bool         red{ false };
        std::uint8_t cut{ 128 };
    };

    RE::NiPointer<RE::NiSourceTexture> Acquire(RE::NiSourceTexture* a_source, const RE::NiColor& a_tint,
                                 RE::ActorHandle a_waiter, Blend a_blend = Blend::kSoftLight,
                                 const Ramp& a_ramp = {}, bool a_previewOnly = false,
                                 std::uint32_t a_capPx = 0,
                                 RE::NiSourceTexture* a_mask = nullptr,
                                 const MaskDye& a_maskDye = {},
                                 // The authored path, for a texture that arrives without a name (armour diffuses arrive
                                 // resident and nameless, which collapsed the key)
                                 const char* a_sourceHint = nullptr,
                                 const char* a_maskHint   = nullptr);

    // Build up to a few queued textures
    void Pump();

    // Install the Present hook if it is not up yet
    void EnsurePresent();

    struct Stats {
        std::size_t held{ 0 };      // textures in the cache
        std::size_t queued{ 0 };    // builds still owed
        std::size_t hits{ 0 };
        std::size_t misses{ 0 };
        std::size_t refused{ 0 };   // sources the layout control rejected
        std::size_t failed{ 0 };    // builds that could not allocate
        // Queued builds replaced by a newer colour before they ran
        std::size_t superseded{ 0 };
        std::size_t evicted{ 0 };
        std::size_t previewBuilds{ 0 };
        std::size_t commitBuilds{ 0 };
        std::size_t retired{ 0 };
        std::uint64_t bytes{ 0 };   // VRAM held, mip chain included
    };
    [[nodiscard]] Stats GetStats();

    void LogStats(const char* a_where);
}  // namespace OS::DyeTexture
