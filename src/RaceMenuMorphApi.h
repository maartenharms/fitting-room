#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace RE {
    class Actor;
}

namespace OS::RaceMenuMorphApi {
    // Body Studio's key: the whole custom body it authors, replaced wholesale
    // on every apply.
    inline constexpr const char* kOwnedKey = "FittingRoom.CustomBody";

    // The Shape page's key, and a second owned key rather than a parameter
    inline constexpr const char* kShapeKey = "FittingRoom.Shape";

    inline constexpr const char* kPushUpKey = "FittingRoom.PushUp";

    struct MorphValue {
        std::string name;
        float       value{ 0.0f };
    };

    struct ApplyResult {
        bool        available{ false };
        bool        actorLoaded{ false };
        bool        refreshed{ false };
        std::size_t valuesSet{ 0 };
    };

    // Acquire RaceMenu's current public body-morph interface, at kPostPostLoad
    void Request();

    enum class Status {
        kNotRequested,
        kNoMessaging,
        kRaceMenuAbsent,  // no interface map came back: RaceMenu is not there
        kNoBodyMorph,     // it answered, with no BodyMorph entry in the map
        kTooOld,          // it answered, below the floor below
        kReady,
    };

    [[nodiscard]] Status        GetStatus();
    [[nodiscard]] bool          Available();
    [[nodiscard]] std::uint32_t Version();

    // Replace or clear only Fitting Room's fixed morph key
    [[nodiscard]] ApplyResult ApplyOwned(RE::Actor* a_actor,
                                         const std::vector<MorphValue>& a_values);
    [[nodiscard]] ApplyResult ClearOwned(RE::Actor* a_actor);
    [[nodiscard]] bool        HasOwned(RE::Actor* a_actor);

    [[nodiscard]] ApplyResult ApplyPushUp(RE::Actor* a_actor,
                                          const std::vector<MorphValue>& a_values);
    [[nodiscard]] bool        HasPushUp(RE::Actor* a_actor);

    void ArmPushUpProbe(RE::Actor* a_actor, std::size_t a_written);
    void RunPushUpProbe();

    // ---- the Shape page's key -------------------------------------------
    ApplyResult SetShapeMorph(RE::Actor* a_actor, const std::string& a_name,
                              float a_value);

    // Drop every Shape morph and nothing else. The outfit's own body preset is
    // under a different key and survives.
    ApplyResult ClearShape(RE::Actor* a_actor);

    // Wear a whole saved shape: clear the key, then write the set, then one refresh
    ApplyResult ApplyShape(RE::Actor* a_actor, const std::vector<MorphValue>& a_values);

    // What this character currently holds under the Shape key, for the named morphs
    [[nodiscard]] std::vector<MorphValue> ReadShape(
        RE::Actor* a_actor, const std::vector<std::string>& a_names);

    // Everything this character holds under the Shape key, without being told what to look for
    [[nodiscard]] std::vector<MorphValue> SnapshotShape(RE::Actor* a_actor);

    // One census of every morph key on the actor: per key, how many morphs and their summed magnitude; then every
    // slider name two or more keys write, with each key's value
    void LogKeyCensus(RE::Actor* a_actor, const char* a_moment);
}  // namespace OS::RaceMenuMorphApi
