#pragma once

#include "Outfit.h"  // SlotEntry, StyleRefKey, kBitCount

#include <array>
#include <cstdint>
#include <optional>

namespace OS::RequipDiff {
    using SlotEntries = std::array<SlotEntry, kBitCount>;

    // The style is compared only where the kind uses it
    [[nodiscard]] inline bool SlotMoved(const SlotEntry& a_before, const SlotEntry& a_after) {
        if (a_before.kind != a_after.kind) {
            return true;
        }
        return a_before.kind == SlotEntry::Kind::kStyle && !(a_before.style == a_after.style);
    }

    // A mask over the 32 armour biped bits
    [[nodiscard]] inline std::uint32_t ChangedMask(const SlotEntries& a_before,
                                                   const SlotEntries& a_after) {
        std::uint32_t mask = 0;
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            if (SlotMoved(a_before[bit], a_after[bit])) {
                mask |= (1u << bit);
            }
        }
        return mask;
    }

    // Pull the 32 armour entries out of an outfit so they can be compared later
    [[nodiscard]] inline SlotEntries Snapshot(const Outfit& a_outfit) {
        SlotEntries out{};
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            out[bit] = a_outfit.EntryFor(bit);
        }
        return out;
    }

    // Whether the flourish may light a shape that the dye grid classified with this reason
    [[nodiscard]] inline constexpr bool RequipMayPaint(DyeSkipReason a_reason) {
        switch (a_reason) {
            case DyeSkipReason::kCharacterColour:  // kFaceGen: the skin tone
            case DyeSkipReason::kHair:
            case DyeSkipReason::kEyes:
            // The build found these two, not the author
            case DyeSkipReason::kEyeSecondColour:
            case DyeSkipReason::kEyeNeedsIris:
            // Arrived with head-part dye and is head geometry, which the requip flourish never reaches: it arms shapes
            // on the armour slots named in a mask and the face node hangs off neither
            case DyeSkipReason::kHairOwnColour:
                return false;
            case DyeSkipReason::kDecal:
                return false;
            case DyeSkipReason::kNone:
            case DyeSkipReason::kGlow:
            case DyeSkipReason::kUnsupported:
            case DyeSkipReason::kReflectiveOff:
            // Reachable only through the weapon walk, which the armour mask never visits
            case DyeSkipReason::kOffHandWeapon:
            case DyeSkipReason::kTorch:
                return true;
        }
        return false;  // unreachable; refuse, because refusing is the safe answer
    }

    [[nodiscard]] inline SlotEntries SnapshotActive(const std::optional<Outfit>& a_outfit) {
        return a_outfit ? Snapshot(*a_outfit) : SlotEntries{};
    }
}  // namespace OS::RequipDiff
