#pragma once

#include "OverlayPlan.h"  // Rgb

#include <cstdint>
#include <string>
#include <vector>

namespace RE {
    class Actor;
}

// What the race says about a character's tint slots: how many there are, what each one is for, which mask it paints
// through and what colour it starts at
namespace OS::RaceTint {
    struct Slot {
        // Whether the race had a slot at this position at all
        bool             known{ false };
        std::uint32_t    type{ 0 };
        std::string      texture;  // Tint, the race's own mask for this slot
        // TIND is not on every slot and the pattern is the point
        bool             hasTint{ false };
        OverlayPlan::Rgb tint{};
        // The race's own TESTexture object for this slot, as an address to compare against
        const void*      textureObject{ nullptr };
    };

    // Every slot the character's race and sex define, in the race's own order, which is the order the engine builds the
    // live list in
    [[nodiscard]] std::vector<Slot> Slots(RE::Actor* a_actor);

    // A slot of another playable race's, of the character's sex, with that race's name
    struct OtherSlot {
        std::string race;
        Slot        slot;
    };

    // Every other playable race's slots for the character's sex, by race name, so their war paints and marks can be offered too
    [[nodiscard]] std::vector<OtherSlot> OtherRaces(RE::Actor* a_actor);
}  // namespace OS::RaceTint
