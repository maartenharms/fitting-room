#pragma once

#include "PreviewGrid.h"  // TextureSwapEntry (pure)

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace OS::PresetScene {
    // One piece's contribution, taken verbatim off the catalog item the fit walk already resolved
    struct Piece {
        std::vector<std::string>                                modelPaths;
        std::vector<std::vector<PreviewGrid::TextureSwapEntry>> swaps;
        std::uint32_t                                           slotMask{ 0 };
    };

    struct Composed {
        std::vector<std::string>                                modelPaths;
        std::vector<std::vector<PreviewGrid::TextureSwapEntry>> swaps;
        std::uint32_t                                           slotMask{ 0 };
        // Pieces that contributed at least one model, and pieces the outfit named that resolved to nothing
        std::size_t resolved{ 0 };
        std::size_t missing{ 0 };
    };

    [[nodiscard]] inline Composed Compose(const std::vector<Piece>& a_pieces) {
        Composed out;
        // Whether any piece carried a swap
        bool anySwaps = false;
        for (const auto& piece : a_pieces) {
            for (const auto& list : piece.swaps) {
                if (!list.empty()) {
                    anySwaps = true;
                    break;
                }
            }
            if (anySwaps) {
                break;
            }
        }

        for (const auto& piece : a_pieces) {
            if (piece.modelPaths.empty()) {
                ++out.missing;
                continue;
            }
            ++out.resolved;
            out.slotMask |= piece.slotMask;
            for (std::size_t i = 0; i < piece.modelPaths.size(); ++i) {
                out.modelPaths.push_back(piece.modelPaths[i]);
                if (!anySwaps) {
                    continue;
                }
                // Padded to stay parallel with modelPaths
                out.swaps.push_back(i < piece.swaps.size()
                                        ? piece.swaps[i]
                                        : std::vector<PreviewGrid::TextureSwapEntry>{});
            }
        }
        // Empty when nothing carries a swap, never a vector of empty vectors
        return out;
    }

    // What a composed set of preset scenes depends on
    struct CacheKey {
        int           source{ -1 };
        std::uint32_t raceFormId{ 0 };
        int           sexIdx{ -1 };
        // The preset names in snapshot order. Order matters: the composed
        // vector is indexed positionally by the draw.
        std::vector<std::string> names;

        friend bool operator==(const CacheKey&, const CacheKey&) = default;
    };
}  // namespace OS::PresetScene
