#pragma once

#include "Outfit.h"

#include <cstdint>

// The undressing rule (Trello BtuafOPs, Nexus posts 175032048 and after)
namespace OS::Undress {
    // A player armour piece covering a_itemMask was just unequipped
    [[nodiscard]] constexpr std::uint32_t OnUnequip(std::uint32_t a_stripped,
                                                    std::uint32_t a_itemMask,
                                                    bool          a_itemMenuOpen,
                                                    bool          a_enabled) {
        if (!a_enabled || a_itemMenuOpen) {
            return a_stripped;
        }
        return a_stripped | a_itemMask;
    }

    [[nodiscard]] constexpr std::uint32_t Reconcile(std::uint32_t a_stripped,
                                                    std::uint32_t a_realWorn) {
        return a_stripped & ~a_realWorn;
    }

    // Whether Apply would change anything, so a caller holding a const Outfit*
    // can skip the copy on the overwhelmingly common frame where it would not.
    [[nodiscard]] inline bool Touches(const Outfit& a_outfit, std::uint32_t a_stripped) {
        return (a_outfit.StyleMask() & a_stripped) != 0;
    }

    // The outfit with every stripped slot's style handed back to the real slot, which is empty, so the skin shows
    [[nodiscard]] inline Outfit Apply(const Outfit& a_outfit, std::uint32_t a_stripped) {
        Outfit out = a_outfit;
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            if ((a_stripped & (1u << bit)) != 0 &&
                out.EntryFor(bit).kind == SlotEntry::Kind::kStyle) {
                out.SetPassthrough(bit);
            }
        }
        return out;
    }
}  // namespace OS::Undress
