#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace OS::FaceGen {
    struct DynVertex {
        float x, y, z, w;
    };

    // The layout is CHECKSUMMED at runtime, not assumed
    constexpr std::size_t kFodPtrOffset   = 0x18;
    constexpr std::size_t kFodCountOffset = 0x20;

    // Three floats per vertex
    constexpr std::size_t kFodFloatsPerVertex = 3;

    struct FodView {
        float*        verts = nullptr;
        std::uint32_t count = 0;
        [[nodiscard]] explicit operator bool() const { return verts && count; }
    };

    inline FodView ResolveFod(const RE::BSGeometry* a_geom, std::uint16_t a_verts) {
        FodView v;
        if (!a_geom || a_verts == 0) {
            return v;
        }
        static const RE::BSFixedString key{ "FOD" };
        const auto* const              xd = a_geom->GetExtraData(key);
        if (!xd) {
            return v;
        }
        const auto* const raw = reinterpret_cast<const std::byte*>(xd);
        std::uintptr_t    ptr = 0;
        std::uint32_t     cnt = 0;
        std::memcpy(&ptr, raw + kFodPtrOffset, sizeof(ptr));
        std::memcpy(&cnt, raw + kFodCountOffset, sizeof(cnt));
        if (cnt != a_verts || ptr < 0x10000 || ptr > 0x7FFFFFFFFFFFULL) {
            return v;
        }
        v.verts = reinterpret_cast<float*>(ptr);
        v.count = cnt;
        return v;
    }
}  // namespace OS::FaceGen
