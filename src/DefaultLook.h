#pragma once

#include "HeadPart.h"          // Kind, which Part mirrors
#include "Outfit.h"
#include "PersistenceCodec.h"  // DefaultLookRecord, the 'DFLK' row shape

#include <cstddef>
#include <cstdint>
#include <vector>

namespace RE {
    class Actor;
}

// A character's default hair, eyes and brows: what they wear whenever the outfit they have on does not name one of its
// own
namespace OS::DefaultLook {
    struct Entry {
        StyleRefKey hair;
        StyleRefKey eyes;
        StyleRefKey brows;
        StyleRefKey facialHair;
        // The character's default hair colour, and a fifth member of a new type rather than a fifth key
        HairTint    hairTint{};

        // Slots this load order invented (horns, cat ears), one entry per slot at most
        std::vector<CustomHeadPartRef> customHeadParts;

        // What this character normally wears in a slot, or an empty key for "they have no usual one"
        [[nodiscard]] StyleRefKey CustomHeadPart(std::uint32_t a_slot) const {
            for (const auto& part : customHeadParts) {
                if (part.slot == a_slot) {
                    return part.key;
                }
            }
            return {};
        }

        // Pin a part to a slot, or unpin it with an empty key
        void SetCustomHeadPart(std::uint32_t a_slot, StyleRefKey a_key) {
            for (auto it = customHeadParts.begin(); it != customHeadParts.end(); ++it) {
                if (it->slot == a_slot) {
                    if (a_key.Empty()) {
                        customHeadParts.erase(it);
                    } else {
                        it->key = std::move(a_key);
                    }
                    return;
                }
            }
            if (!a_key.Empty()) {
                customHeadParts.push_back(CustomHeadPartRef{ a_slot, std::move(a_key) });
            }
        }

        [[nodiscard]] bool Empty() const {
            return hair.Empty() && eyes.Empty() && brows.Empty() && facialHair.Empty() &&
                   !hairTint.set && customHeadParts.empty();
        }
    };

    enum class Part : std::uint8_t { kHair, kEyes, kBrows, kFacialHair };

    [[nodiscard]] const char* PartName(Part a_part);

    // The part a head-part kind maps onto
    [[nodiscard]] inline Part PartFor(HeadPart::Kind a_kind) {
        switch (a_kind) {
            case HeadPart::Kind::kHair:       return Part::kHair;
            case HeadPart::Kind::kEyes:       return Part::kEyes;
            case HeadPart::Kind::kBrows:      return Part::kBrows;
            case HeadPart::Kind::kFacialHair: return Part::kFacialHair;
        }
        return Part::kHair;  // unreachable: the switch is total, MSVC cannot see it
    }

    // Everything this save holds, as flat rows for 'DFLK'. Ordered by key so a
    // save file does not churn on an unordered_map's iteration order.
    [[nodiscard]] std::vector<DefaultLookRecord> Snapshot();

    // Replace the whole map from a decoded record. Called on save load only.
    void Restore(const std::vector<DefaultLookRecord>& a_rows);

    // Called before reading a save's records and on revert, and it is not belt and braces
    void ClearAll();

    std::size_t ImportLegacyFile();

    // The whole default for this actor, or an empty Entry when they have none.
    [[nodiscard]] Entry For(RE::Actor* a_actor);

    // One part of it. Empty when that part has no default, which is what every
    // caller falls back from.
    [[nodiscard]] StyleRefKey For(RE::Actor* a_actor, Part a_part);

    void Set(RE::Actor* a_actor, Part a_part, const StyleRefKey& a_key);

    void Clear(RE::Actor* a_actor, Part a_part);

    [[nodiscard]] bool Has(RE::Actor* a_actor, Part a_part);

    // What this character is always coloured, or a cleared tint when they have no default
    [[nodiscard]] HairTint HairColour(RE::Actor* a_actor);

    void SetHairColour(RE::Actor* a_actor, const HairTint& a_tint);

    [[nodiscard]] bool HasHairColour(RE::Actor* a_actor);

    // What this character normally wears in a slot, or an empty key when they
    // have nothing pinned there. Every caller falls back from empty.
    [[nodiscard]] StyleRefKey ForSlot(RE::Actor* a_actor, std::uint32_t a_slot);

    void SetSlot(RE::Actor* a_actor, std::uint32_t a_slot, const StyleRefKey& a_key);

    void ClearSlot(RE::Actor* a_actor, std::uint32_t a_slot);

    [[nodiscard]] bool HasSlot(RE::Actor* a_actor, std::uint32_t a_slot);
}  // namespace OS::DefaultLook
