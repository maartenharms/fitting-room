#pragma once

#include "PersistenceCodec.h"

namespace RE {
    class Actor;
}

// The engine's own face sliders and presets for this character, held by Fitting Room because the engine reads them from
// the save and then drops them
namespace OS::FaceSliderHold {
    [[nodiscard]] bool Capture(RE::Actor* a_actor, OS::FaceSliders& a_out);

    // A save stated this character's sliders.
    void Hold(const OS::FaceSliders& a_sliders);

    // A load boundary: this belongs to the outgoing character.
    void Clear();

    // Blank what Apply wrote, at the load boundary
    bool RestoreBaseline(RE::Actor* a_actor);

    // Put the held sliders back on the base
    bool Apply(RE::Actor* a_actor);
}  // namespace OS::FaceSliderHold
