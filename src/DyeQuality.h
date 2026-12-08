#pragma once

#include <cstdint>

namespace OS::DyeQuality {
    enum class Quality {
        kPreview,
        kCommit,
    };

    // Which source mip a build reads, and what size that makes its destination.
    struct Level {
        std::uint32_t mip{ 0 };
        std::uint32_t width{ 0 };
        std::uint32_t height{ 0 };
    };

    // Reading a lower mip is free and exact, which is the single most useful fact in the spec
    [[nodiscard]] constexpr Level PickLevel(std::uint32_t a_srcW, std::uint32_t a_srcH,
                                            std::uint32_t a_mipLevels,
                                            std::uint32_t a_capPx) {
        const std::uint32_t levels = a_mipLevels == 0 ? 1u : a_mipLevels;
        std::uint32_t       mip    = 0;
        if (a_capPx != 0) {
            while (mip + 1 < levels &&
                   ((a_srcW >> mip) > a_capPx || (a_srcH >> mip) > a_capPx)) {
                ++mip;
            }
        }
        Level out;
        out.mip    = mip;
        out.width  = a_srcW >> mip;
        out.height = a_srcH >> mip;
        // A mip chain bottoms out at one texel and never at none.
        if (out.width == 0) {
            out.width = 1;
        }
        if (out.height == 0) {
            out.height = 1;
        }
        return out;
    }

    // 4 bytes per texel at mip 0, and a full chain is 4/3 of that
    [[nodiscard]] constexpr std::uint64_t ChainBytes(std::uint32_t a_w, std::uint32_t a_h,
                                                     std::uint32_t a_slices) {
        return (static_cast<std::uint64_t>(a_w) * a_h * 4ull * 4ull * a_slices) / 3ull;
    }

    // Has this texture's colour stopped changing for long enough to be worth a full build
    [[nodiscard]] constexpr bool HasSettled(std::uint64_t a_nowMs, std::uint64_t a_changedAtMs,
                                            std::uint32_t a_settleMs) {
        return a_nowMs >= a_changedAtMs && (a_nowMs - a_changedAtMs) >= a_settleMs;
    }

    // The preview must exist first
    [[nodiscard]] constexpr bool ShouldUpgrade(bool a_previewBuilt, bool a_commitBuilt,
                                               bool a_commitQueued, bool a_settled,
                                               bool a_previewOnly) {
        return a_settled && !a_previewOnly && a_previewBuilt && !a_commitBuilt &&
               !a_commitQueued;
    }
}  // namespace OS::DyeQuality
