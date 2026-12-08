#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace OS {
    inline constexpr std::size_t kNoColorMatch = static_cast<std::size_t>(-1);

    [[nodiscard]] inline std::size_t NearestColorIndex(
        std::uint8_t a_r, std::uint8_t a_g, std::uint8_t a_b,
        std::span<const std::uint8_t> a_candidates) {
        if (a_candidates.empty() || a_candidates.size() % 3 != 0) {
            return kNoColorMatch;
        }
        const std::size_t count = a_candidates.size() / 3;

        std::size_t   best     = kNoColorMatch;
        std::uint64_t bestDist = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const std::int64_t cr = a_candidates[3 * i + 0];
            const std::int64_t cg = a_candidates[3 * i + 1];
            const std::int64_t cb = a_candidates[3 * i + 2];

            const std::int64_t rmean = (static_cast<std::int64_t>(a_r) + cr) / 2;
            const std::int64_t dr    = static_cast<std::int64_t>(a_r) - cr;
            const std::int64_t dg    = static_cast<std::int64_t>(a_g) - cg;
            const std::int64_t db    = static_cast<std::int64_t>(a_b) - cb;

            // Integer arithmetic throughout: no float, no rounding surprises, and
            // the tie test stays exact.
            const std::uint64_t dist = static_cast<std::uint64_t>(
                (((512 + rmean) * dr * dr) >> 8) + 4 * dg * dg +
                (((767 - rmean) * db * db) >> 8));

            if (best == kNoColorMatch || dist < bestDist) {
                best     = i;
                bestDist = dist;  // strict <, so the lowest index keeps a tie
            }
        }
        return best;
    }
}  // namespace OS
