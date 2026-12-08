#pragma once

#include "OverlayPlan.h"

#include <cstdint>
#include <string>
#include <vector>

namespace RE {
    class Actor;
}

// RaceMenu's Overlay and Override interfaces, for the Overlays page
namespace OS::OverlayApi {
    enum class Status : std::uint8_t {
        kNotRequested,
        kNoMessaging,
        kRaceMenuAbsent,   // no interface map came back
        kNoOverlay,        // it answered, with no Overlay entry
        kNoOverride,       // it answered, with no Override entry
        kTooOld,           // it answered, below the floor
        kOverlaysDisabled,
        kReady,
    };

    // Acquire both interfaces. Call once at kPostPostLoad: skee does not answer
    // earlier, and requesting from kPostLoad silently gets nothing.
    void Request();

    [[nodiscard]] Status        GetStatus();
    [[nodiscard]] bool          Available();
    [[nodiscard]] std::uint32_t OverlayVersion();
    [[nodiscard]] std::uint32_t OverrideVersion();

    // The layer list this install actually has, read through GetOverlayCount and GetOverlayFormat
    [[nodiscard]] const std::vector<OverlayPlan::Layer>& Layers();

    // Whether the character has overlay nodes at all, and putting them there if not
    [[nodiscard]] bool HasOverlays(RE::Actor* a_actor);
    void               Install(RE::Actor* a_actor);

    // Ask skee to call us back whenever it installs an overlay node
    void               RegisterInstallCallback();

    // What one layer currently holds
    [[nodiscard]] OverlayPlan::LayerState Read(RE::Actor*         a_actor,
                                               const std::string& a_node);

    // One layer's complete appearance, written as node overrides and then pushed with a single SetNodeProperties
    void Write(RE::Actor* a_actor, const std::string& a_node,
               const OverlayPlan::LayerState& a_state);

    // Put a layer back to empty: our three keys removed, and the diffuse set to the texture skee itself uses for a
    // reset slot
    void Clear(RE::Actor* a_actor, const std::string& a_node);

    // Reapply every node override the character holds, once, with nothing written first
    void PushNodeProperties(RE::Actor* a_actor);

    void ArmNodePropertyPush(RE::Actor* a_actor);

    // Run the armed push if it is due. Called from the world tick, and silent
    // unless a skin repaint armed it.
    void RunNodePropertyPush();

    // Silence the push for a_milliseconds and drop anything already armed, because something that outranks skee's store
    // has just written the layers
    void StandDownNodePush(int a_milliseconds);
}  // namespace OS::OverlayApi
