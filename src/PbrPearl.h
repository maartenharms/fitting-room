#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace OS::PbrPearl {
    // ---- Community Shaders' PBR material, the shipped layout ---------------

    inline constexpr std::string_view kMaterialRttiName{
        ".?AVBSLightingShaderMaterialPBR@@"
    };

    // C++-side pbrFlags bits, out of ApplyTextureSetData's disassembly.
    inline constexpr std::uint32_t kSubsurface{ 1u << 0 };
    inline constexpr std::uint32_t kTwoLayer{ 1u << 1 };
    inline constexpr std::uint32_t kColoredCoat{ 1u << 2 };
    inline constexpr std::uint32_t kFuzz{ 1u << 5 };

    inline constexpr std::ptrdiff_t kPbrFlagsOffset{ 0xA4 };        // uint32
    inline constexpr std::ptrdiff_t kCoatColorOffset{ 0x38 };       // float3, shared with subsurface
    inline constexpr std::ptrdiff_t kRoughnessScaleOffset{ 0x8C };  // float
    inline constexpr std::ptrdiff_t kFuzzColorOffset{ 0xB0 };       // float3
    inline constexpr std::ptrdiff_t kFuzzWeightOffset{ 0xBC };      // float

    // ---- which features a pearl can actually land on -----------------------
    struct Writes {
        bool fuzz{ false };
        bool coat{ false };

        [[nodiscard]] constexpr bool Any() const { return fuzz || coat; }
    };

    [[nodiscard]] constexpr Writes PlanFor(std::uint32_t a_pbrFlags,
                                           bool          a_hasPearlColour) {
        if (!a_hasPearlColour) {
            return {};
        }
        Writes w{};
        w.fuzz = (a_pbrFlags & kFuzz) != 0;
        w.coat = (a_pbrFlags & kTwoLayer) != 0 && (a_pbrFlags & kColoredCoat) != 0;
        return w;
    }

    // ---- the arithmetic of the three writes --------------------------------

    // The dye's stop bytes are sRGB, the way every swatch and diffuse build treats them
    [[nodiscard]] inline float SrgbToLinear(std::uint8_t a_byte) {
        const float c = static_cast<float>(a_byte) / 255.0f;
        return c <= 0.04045f ? c / 12.92f
                             : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }

    // The fuzz takes the stop's hue at full energy, never its darkness
    inline constexpr float kFuzzHueEpsilon{ 1.0f / 512.0f };

    [[nodiscard]] constexpr float FuzzEnergyScale(float a_maxChannel) {
        return a_maxChannel > kFuzzHueEpsilon ? 1.0f / a_maxChannel : 0.0f;
    }

    [[nodiscard]] constexpr float FuzzWeightFor(float        a_shipped,
                                                std::uint8_t a_strength,
                                                float        a_target) {
        const float target = std::clamp(a_target, 0.0f, 1.0f);
        if (a_shipped >= target) {
            return a_shipped;
        }
        const float s = static_cast<float>(a_strength) / 255.0f;
        return a_shipped + (target - a_shipped) * s;
    }

    // The dye's gloss, on the PBR path
    [[nodiscard]] inline float RoughnessScaleFor(float        a_shipped,
                                                 std::uint8_t a_gloss) {
        const float factor =
            std::exp2((static_cast<int>(a_gloss) - 128) / 64.0f);
        return std::clamp(a_shipped / factor, 0.05f, 4.0f);
    }

    // ---- the RTTI gate ------------------------------------------------------
    [[nodiscard]] inline const char* MsvcRttiName(const void* a_object) {
        if (!a_object) {
            return nullptr;
        }
        const auto* const vtbl =
            *static_cast<const std::uintptr_t* const*>(a_object);
        if (!vtbl) {
            return nullptr;
        }
        const auto* const col =
            reinterpret_cast<const std::uint32_t*>(vtbl[-1]);
        if (!col || col[0] != 1) {
            return nullptr;
        }
        const auto base = reinterpret_cast<std::uintptr_t>(col) - col[5];
        const auto* const name =
            reinterpret_cast<const char*>(base + col[3] + 0x10);
        return name;
    }

    [[nodiscard]] inline bool IsTruePbrMaterial(const void* a_object) {
        const char* const name = MsvcRttiName(a_object);
        return name && kMaterialRttiName == name;
    }
}  // namespace OS::PbrPearl
