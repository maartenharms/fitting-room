#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace RE {
    class Actor;
    class BGSHeadPart;
}

namespace OS::HeadPart {
    enum class Kind : std::uint8_t;
}

namespace OS::NpcHair {
    // Two kinds through one module, hair and facial hair
    [[nodiscard]] bool Handles(HeadPart::Kind a_kind);

    // Cull her own part of a_part's kind and wear a_part instead
    void Apply(RE::Actor* a_actor, RE::BGSHeadPart* a_part);

    // Put her own part of that kind back and forget the capture. Queued, same
    // as Apply. A no-op when this actor was never styled in that kind.
    void Restore(RE::Actor* a_actor, HeadPart::Kind a_kind);

    // What this actor is currently wearing through us in that kind, or null when nothing
    [[nodiscard]] RE::BGSHeadPart* AppliedTo(RE::Actor* a_actor, HeadPart::Kind a_kind);

    // The roots ApplyNow stamped for this (actor, kind), in attach order: the names NpcHairNames::OwnRootName gives the
    // part and each of its extra parts
    [[nodiscard]] std::vector<std::string> AttachedRootNames(RE::Actor* a_actor,
                                                              HeadPart::Kind a_kind);

    // Does this actor wear any head part through us, in any kind?
    [[nodiscard]] bool HoldsHeadPartFor(RE::Actor* a_actor);

    // Re-run the last Apply for this actor, in every kind she wears through us, because the attached geometry does not
    // survive anything that rebuilds her head
    void Reassert(RE::Actor* a_actor);

    // The engine just built a head part for somebody who is not the player
    void NoteEngineHeadBuild();

    [[nodiscard]] bool IsUnsupported(RE::BGSHeadPart* a_part);

    // The session-only subset of IsUnsupported: styles FSMP failed to build physics for this session
    [[nodiscard]] bool IsSessionUnsupported(RE::BGSHeadPart* a_part);

    // Drop the declines that were taken only because no FSMP route was armed yet, because one just armed
    void ClearFsmpAbsentDeclines();

    // Close the dwell hole
    void TickPendingSmpChecks();

    // The cell-return doubled hair
    void               TickSettleChecks();
    [[nodiscard]] bool SettleChecksPending();

    // Drop every capture without touching a single actor
    void Clear();

    void OnPreLoadGame();

    // Load Data/FUCKs/Fitting Room/unsupported-hair.json into the unsupported set
    void LoadUnsupportedAtStartup();
}  // namespace OS::NpcHair
