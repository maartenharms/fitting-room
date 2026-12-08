#pragma once

#include <cstdint>
#include <functional>

namespace RE {
    class Actor;
}

// The requip transition's driver
namespace OS::Requip {
    void Begin(RE::Actor* a_actor, std::uint32_t a_slotMask, std::function<void()> a_commit);

    // One frame. Called from the Present hook. Cheap when nothing is armed.
    void Tick();

    // Resolve the aura's two records once. kDataLoaded
    void ResolveForms();

    // A save is live and the driver may run. kPostLoadGame and kNewGame.
    void Start();

    void Stop();
}  // namespace OS::Requip
