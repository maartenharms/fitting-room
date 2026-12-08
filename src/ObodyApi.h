#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace RE {
    class Actor;
}

namespace OS::ObodyApi {
    // Send the RequestPluginInterface message
    void Request();

    // Is OBody installed at all (did it answer our request)?
    [[nodiscard]] bool Present();

    [[nodiscard]] bool Available();

    // Preset names for the given sex, as owned copies
    [[nodiscard]] std::vector<std::string> PresetNames(bool a_female);

    // The preset OBody currently has assigned to the actor ("" if none/unready).
    [[nodiscard]] std::string AssignedPreset(RE::Actor* a_actor);

    // Ensure OBody has distributed/recorded a baseline assignment for this
    // actor before it is queried or overridden. Safe and idempotent.
    void EnsureProcessed(RE::Actor* a_actor);

    // Assign a preset by name. Empty name clears the assignment. Returns false
    // if unready or OBody rejected the name.
    bool AssignPreset(RE::Actor* a_actor, std::string_view a_presetName, bool a_applyMorphsNow);

    // Proof-spike ownership handoff: unassign through OBody's API, then ask OBody to remove its own body/clothing
    // morphs
    bool RemovePresetMorphsForCustom(RE::Actor* a_actor);

    // Capture the player's original assignment before a proof-spike custom
    // body can unassign it. Followers retain their existing per-NPC capture.
    void EnsurePlayerBaselineCaptured(RE::Actor* a_actor);

    // The load-boundary clear for the once-per-character baseline latch;
    // BodyStudioProof::ForgetSession's sibling, called beside it.
    void ForgetPlayerBaseline();

    // Force ORefit on/off for one actor, independent of the global setting.
    void ForceORefit(RE::Actor* a_actor, bool a_applied);

    int ApplyORefitPolicy(RE::Actor* a_actor, int a_orefit,
                          std::uint32_t a_torsoStyleMask,
                          std::uint32_t a_torsoHideMask);
    [[nodiscard]] bool ORefitApplied(RE::Actor* a_actor);

    // The global ORefit setting (the MCM toggle), for reporting only.
    [[nodiscard]] bool GlobalORefitEnabled();

    // ---- outfit glue -----------------------------------------------------

    void ApplyOutfitBody(RE::Actor* a_actor, std::string_view a_preset, int a_orefit,
                         std::uint32_t a_torsoStyleMask, std::uint32_t a_torsoHideMask);

    void ApplyNpcOutfitBody(RE::Actor* a_actor, std::string_view a_preset, int a_orefit,
                            std::uint32_t a_torsoStyleMask,
                            std::uint32_t a_torsoHideMask,
                            std::string_view a_baseline,
                            bool a_baselineCaptured);

    // Stop enforcing an outfit's ORefit mode without changing the assigned body preset
    void ReleaseOutfitORefit(RE::Actor* a_actor);

    // The actor's original OBody preset, captured the first time this mod ever assigned one, so "Your usual body" has
    // something to go back to
    [[nodiscard]] std::string Baseline();
    void                      SetBaseline(std::string_view a_preset, bool a_captured);
    [[nodiscard]] bool        BaselineCaptured();
}  // namespace OS::ObodyApi
