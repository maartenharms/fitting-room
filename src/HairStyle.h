#pragma once

#include "HeadPart.h"

#include <optional>
#include <vector>

// Hair style for the player, as distinct from hair colour (HairColor.h)
namespace RE {
    class Actor;
    class BGSHeadPart;
}

namespace OS::HairStyle {
    using Entry = HeadPart::Entry;

    [[nodiscard]] inline std::vector<Entry> AvailableFor(RE::Actor* a_actor) {
        return HeadPart::AvailableFor(a_actor, HeadPart::Kind::kHair);
    }

    [[nodiscard]] inline RE::BGSHeadPart* CurrentFor(RE::Actor* a_actor) {
        return HeadPart::CurrentFor(a_actor, HeadPart::Kind::kHair);
    }

    inline bool Apply(RE::Actor* a_actor, RE::BGSHeadPart* a_part) {
        return HeadPart::Apply(a_actor, HeadPart::Kind::kHair, a_part);
    }

    inline bool Restore(RE::Actor* a_actor) {
        return HeadPart::Restore(a_actor, HeadPart::Kind::kHair);
    }

    [[nodiscard]] inline std::optional<Entry> CapturedFor(RE::Actor* a_actor) {
        return HeadPart::CapturedFor(a_actor, HeadPart::Kind::kHair);
    }

    // Clears every kind, not just hair, and that is correct for its one caller
    inline void Clear() { HeadPart::Clear(); }
}  // namespace OS::HairStyle
