#pragma once

// The face-settle wait, as arithmetic
namespace OS::FaceWait {
    enum class Step {
        kWait,    // nothing decided; sleep another slice
        kPatch,   // answer arrived and the jslot exists: patch the face in
        kGiveUp,  // the unpaused budget is spent: log and stop, faceless
    };

    // Seconds of unpaused waiting before the face half gives up
    inline constexpr double kBudgetSeconds = 30.0;

    // Seconds of unpaused waiting for the mesh half, counted only once the jslot has landed
    inline constexpr double kMeshBudgetSeconds = 6.0;

    struct Budget {
        double unpausedSeconds = 0.0;
    };

    // One slice of the wait, evaluated after sleeping it
    [[nodiscard]] inline Step Advance(Budget& a_budget, bool a_answered,
                                      bool a_fileExists, bool a_paused,
                                      double a_sliceSeconds,
                                      double a_capSeconds = kBudgetSeconds) {
        if (a_answered && a_fileExists) {
            return Step::kPatch;
        }
        if (a_paused) {
            return Step::kWait;
        }
        a_budget.unpausedSeconds += a_sliceSeconds;
        return a_budget.unpausedSeconds >= a_capSeconds ? Step::kGiveUp
                                                        : Step::kWait;
    }
}  // namespace OS::FaceWait
