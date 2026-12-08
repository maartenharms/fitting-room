#pragma once

#include <string>

namespace RE {
    class Actor;
}

// The CharGen jslot whose exported face tint this character wears, held by Fitting Room because nothing else puts it
// back
namespace OS::LookFaceTint {
    // A look's face block was applied
    void Hold(std::string a_jslot);

    // What is held, or false when nothing is. a_jslot is untouched on false.
    [[nodiscard]] bool Held(std::string& a_jslot);

    // A load boundary: this belongs to the outgoing character
    void Clear();

    // Bind the held export onto the player's face geometries
    bool Apply(RE::Actor* a_actor);

    // The file a held jslot names, or empty when nothing is held
    [[nodiscard]] std::string PathFor(const std::string& a_jslot);
}  // namespace OS::LookFaceTint
