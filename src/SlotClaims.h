#pragma once

#include "Outfit.h"

#include <array>
#include <cstdint>

namespace OS {
    struct SlotClaims {
        static constexpr std::uint32_t kNoOwner = 0xFFFFFFFFu;

        std::array<std::uint32_t, Outfit::kBitCount> owner{};
        // Rows that hold a style but lost their own slot to a lower row
        std::uint32_t displaced{ 0 };

        [[nodiscard]] bool IsFree(std::uint32_t a_bit) const {
            return a_bit < Outfit::kBitCount && owner[a_bit] == kNoOwner;
        }
        [[nodiscard]] bool IsOwner(std::uint32_t a_bit) const {
            return a_bit < Outfit::kBitCount && owner[a_bit] == a_bit;
        }
        [[nodiscard]] bool IsCovered(std::uint32_t a_bit) const {
            return a_bit < Outfit::kBitCount && owner[a_bit] != kNoOwner &&
                   owner[a_bit] != a_bit;
        }
        [[nodiscard]] std::uint32_t Displaced() const { return displaced; }
    };

    // The slots a style claims in the editor, so the rows it locks and evicts: what its armatures cover, plus the row
    // it sits on
    [[nodiscard]] constexpr std::uint32_t ClaimCoverage(std::uint32_t a_declared,
                                                        std::uint32_t a_armaUnion,
                                                        std::uint32_t a_rowBit) {
        if (a_armaUnion == 0) {
            return a_declared;
        }
        return a_armaUnion | (a_rowBit < Outfit::kBitCount ? (1u << a_rowBit) : 0u);
    }

    // a_coverage[b] is the coverage of the style at bit b, 0 where none
    [[nodiscard]] inline SlotClaims ComputeSlotClaims(
        std::uint32_t a_styleMask,
        const std::array<std::uint32_t, Outfit::kBitCount>& a_coverage) {
        SlotClaims claims;
        claims.owner.fill(SlotClaims::kNoOwner);

        for (std::uint32_t b = 0; b < Outfit::kBitCount; ++b) {
            if (((a_styleMask >> b) & 1u) == 0) {
                continue;
            }
            const std::uint32_t coverage = a_coverage[b] ? a_coverage[b] : (1u << b);
            for (std::uint32_t c = 0; c < Outfit::kBitCount; ++c) {
                if (((coverage >> c) & 1u) && claims.owner[c] == SlotClaims::kNoOwner) {
                    claims.owner[c] = b;
                }
            }
            // "< b", not "!= b": displaced means a lower row took this row, the only case the editor can explain
            if (claims.owner[b] < b) {
                claims.displaced |= (1u << b);
            }
        }
        return claims;
    }

    // Assign a_key at a_bit and clear real editor-row conflicts
    inline std::uint32_t AssignStyleWithCoverage(
        Outfit& a_outfit, std::uint32_t a_bit, StyleRefKey a_key,
        std::uint32_t a_newCoverage,
        const std::array<std::uint32_t, Outfit::kBitCount>& a_existingCoverage) {
        if (a_bit >= Outfit::kBitCount) {
            return 0;
        }
        const std::uint32_t coverage = a_newCoverage ? a_newCoverage : (1u << a_bit);

        std::uint32_t cleared = 0;
        for (std::uint32_t b = 0; b < Outfit::kBitCount; ++b) {
            if (b == a_bit) {
                continue;  // replacing a row is not a collision with itself
            }
            const auto& entry = a_outfit.EntryFor(b);
            if (entry.kind == SlotEntry::Kind::kStyle) {
                const std::uint32_t other =
                    a_existingCoverage[b] ? a_existingCoverage[b] : (1u << b);
                const bool newOwnsOtherRow = ((coverage >> b) & 1u) != 0;
                const bool otherOwnsNewRow = ((other >> a_bit) & 1u) != 0;
                if (newOwnsOtherRow || otherOwnsNewRow) {
                    // ClearSlot, not SetPassthrough: the winner's armature covers this bit too, so the part clone here
                    // is the new garment and the loser's dye would paint it
                    ClearSlot(a_outfit, b);
                    cleared |= (1u << b);
                }
            } else if (entry.kind == SlotEntry::Kind::kHide) {
                if (((coverage >> b) & 1u) != 0) {
                    ClearSlot(a_outfit, b);
                    cleared |= (1u << b);
                }
            }
        }
        a_outfit.SetStyle(a_bit, std::move(a_key));
        return cleared;
    }

    // Grow a hide mask to the full coverage of whatever occupies each hidden slot
    [[nodiscard]] inline std::uint32_t ExpandHideOverCoverage(
        std::uint32_t a_hideMask,
        const std::array<std::uint32_t, Outfit::kBitCount>& a_coverage) {
        std::uint32_t expanded = 0;
        for (std::uint32_t b = 0; b < Outfit::kBitCount; ++b) {
            if (((a_hideMask >> b) & 1u) == 0) {
                continue;
            }
            // Union every row that claims slot b rather than taking the first: a legacy overlap can leave two rows both
            // claiming it, and hiding too much is the safe direction
            std::uint32_t claim = 0;
            for (std::uint32_t r = 0; r < Outfit::kBitCount; ++r) {
                if ((a_coverage[r] >> b) & 1u) {
                    claim |= a_coverage[r];
                }
            }
            expanded |= claim ? claim : (1u << b);
        }
        return expanded;
    }
}  // namespace OS
