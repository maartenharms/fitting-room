#pragma once

namespace RE {
    class Actor;
}

// Body weight, per character
namespace OS::BodyWeight {
    // The character's current weight, 0..100. 0 for a null actor or a null base.
    [[nodiscard]] float Of(RE::Actor* a_actor);

    // Refuses a shared base, and this is the fail-safe direction rather than a limitation waiting to be lifted
    [[nodiscard]] bool CanEdit(RE::Actor* a_actor);

    void Set(RE::Actor* a_actor, float a_weight);
}  // namespace OS::BodyWeight
