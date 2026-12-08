#pragma once

namespace RE {
    class Actor;
}

namespace OS::OverlayReconcile {
    // A new save started loading: forget this load's attempt count.
    void OnLoad();

    // Fitting Room's own load-time refresh finished; arm the fallback check.
    void ArmAfterLoadRefresh();

    // skee installed a Face overlay on the player. Cheap; called from inside
    // skee's install, per node. Arms the check.
    void NoteFaceInstall();

    // A ProfileApply finished on the player
    void NoteProfileApply();

    void NoteOverlayEdit();

    // Game thread, every 100 ms. Runs the armed check when it is due.
    void Tick();

    // A number that changes whenever skee's override store may have been rewritten under a reader holding a copy of it
    [[nodiscard]] std::uint32_t StoreGeneration();

    [[nodiscard]] int CountPlayerBodyClones();

    // Body plus Hands clones under the player's first person root; -1 with no 1p 3D
    [[nodiscard]] int CountPlayerFirstPersonClones();

    // The overlay-clone census, both persons, player only, debug level: one line per root with its Body/Hands/Feet/Face
    // [Ovl] counts, then one line per hands clone naming the diffuse it wears
    void LogOverlayCensus(RE::Actor* a_actor);
}  // namespace OS::OverlayReconcile
