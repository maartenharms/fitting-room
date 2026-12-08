#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "ShapeOverlay.h"

namespace RE {
    class Actor;
}

// RaceMenu's NiTransform interface, for the Shape overlay
namespace OS::NodeTransformApi {
    enum class Status : std::uint8_t {
        kNotRequested,     // Request has not run yet
        kNoMessaging,      // SKSE messaging unavailable
        kRaceMenuAbsent,   // no interface map came back
        kNoNiTransform,    // RaceMenu answered, the interface is not in the map
        kTooOld,           // the interface is there and older than the floor
        kReady,
    };

    struct ApplyResult {
        bool        available{ false };
        bool        actorLoaded{ false };
        bool        refreshed{ false };
        std::size_t bonesWritten{ 0 };
        std::size_t bonesCleared{ 0 };
    };

    void Request();

    [[nodiscard]] bool          Available();
    [[nodiscard]] std::uint32_t Version();
    [[nodiscard]] Status        GetStatus();

    [[nodiscard]] const char* UnavailableKey();

    // What the interface reported when it was refused for age, so the page can print the two numbers rather than asking
    // the player to find a log
    [[nodiscard]] std::uint32_t RefusedVersion();

    // Push a complete plan
    ApplyResult Apply(RE::Actor* a_actor, const std::vector<ShapeOverlay::Adjustment>& a_plan);

    // Drop every override this mod owns on this character, and nothing else.
    ApplyResult ClearOwned(RE::Actor* a_actor);

    // What is currently stored under our key, one entry per bone the overlay knows about
    [[nodiscard]] std::vector<ShapeOverlay::Reading> Read(RE::Actor* a_actor);
}  // namespace OS::NodeTransformApi
