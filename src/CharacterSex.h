#pragma once

namespace RE {
    class Actor;
}

// The sex a look states for this character, held by Fitting Room because the engine will not keep it
namespace OS::CharacterSex {
    // A look stated this character's sex
    void Hold(bool a_female);

    // What is held, or false when nothing is. a_female is untouched on false.
    [[nodiscard]] bool Held(bool& a_female);

    // A load boundary: this belongs to the outgoing character. The player's
    // base is form 00000007 in every save, so nothing else separates them.
    void Clear();

    // Remember what the base read before Fitting Room first wrote the flag this session, so the load boundary can put
    // it back
    void NoteBaselineBeforeWrite(RE::Actor* a_actor);

    // Put the pre-Fitting-Room flag back and spend the baseline
    bool RestoreBaseline(RE::Actor* a_actor);

    // Put the held flag back on the actor's base
    bool Apply(RE::Actor* a_actor);
}  // namespace OS::CharacterSex
