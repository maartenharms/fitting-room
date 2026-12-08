#pragma once

namespace RE {
    class Actor;
}

// Fitting Room builds the player's first person overlay clones, because the installed skee never does
namespace OS::Overlay1P {
    // Build every missing Body and Hands `[Ovl]` clone under the player's first person root, then ask skee to paint
    // them once
    int PaintPlayer(RE::Actor* a_actor);

    int PaintPlayerThirdPerson(RE::Actor* a_actor);

    // The settled-point call for the third person
    int RefreshThirdPerson(RE::Actor* a_actor);

    // A load boundary: detach every clone this file built, either root
    int DropOurs();
}  // namespace OS::Overlay1P
