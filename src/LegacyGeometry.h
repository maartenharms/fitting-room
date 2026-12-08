#pragma once

#include "PCH.h"

#include <cstddef>
#include <cstdint>

namespace OS::LegacyGeometry {
    // The four `NiGeometry` members, SE and AE alike.
    inline constexpr std::ptrdiff_t kAlphaProperty  = 0x110;
    inline constexpr std::ptrdiff_t kShaderProperty = 0x118;
    inline constexpr std::ptrdiff_t kModelData      = 0x120;
    inline constexpr std::ptrdiff_t kSkinInstance   = 0x128;

    // `NiTriShapeData`, which CommonLib does not carry at all
    inline constexpr std::ptrdiff_t kNumTrianglePoints = 0x70;  // std::uint32_t
    inline constexpr std::ptrdiff_t kTriangles         = 0x78;  // std::uint16_t*

    [[nodiscard]] inline bool LayoutIsMeasured() noexcept {
        return !REL::Module::IsVR();
    }

    template <class T>
    [[nodiscard]] inline T* MemberPtr(const void* a_object, std::ptrdiff_t a_offset) noexcept {
        if (!a_object || !LayoutIsMeasured()) {
            return nullptr;
        }
        return *reinterpret_cast<T* const*>(reinterpret_cast<const std::byte*>(a_object) +
                                            a_offset);
    }

    [[nodiscard]] inline RE::NiGeometryData* ModelData(const RE::NiGeometry* a_geometry) noexcept {
        return MemberPtr<RE::NiGeometryData>(a_geometry, kModelData);
    }

    [[nodiscard]] inline RE::NiSkinInstance* SkinInstance(
        const RE::NiGeometry* a_geometry) noexcept {
        return MemberPtr<RE::NiSkinInstance>(a_geometry, kSkinInstance);
    }

    // The 3rd stream ref
    [[nodiscard]] inline RE::NiProperty* ShaderProperty(
        const RE::NiGeometry* a_geometry) noexcept {
        return MemberPtr<RE::NiProperty>(a_geometry, kShaderProperty);
    }

    // The 4th stream ref, the alpha property.
    [[nodiscard]] inline RE::NiProperty* AlphaProperty(
        const RE::NiGeometry* a_geometry) noexcept {
        return MemberPtr<RE::NiProperty>(a_geometry, kAlphaProperty);
    }

    // The index buffer of a `NiTriShapeData`
    [[nodiscard]] inline std::uint32_t NumTrianglePoints(
        const RE::NiGeometryData* a_data) noexcept {
        if (!a_data || !LayoutIsMeasured()) {
            return 0;
        }
        return *reinterpret_cast<const std::uint32_t*>(
            reinterpret_cast<const std::byte*>(a_data) + kNumTrianglePoints);
    }

    [[nodiscard]] inline const std::uint16_t* Triangles(
        const RE::NiGeometryData* a_data) noexcept {
        return MemberPtr<const std::uint16_t>(a_data, kTriangles);
    }
}  // namespace OS::LegacyGeometry
