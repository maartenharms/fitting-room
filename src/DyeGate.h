#pragma once

#include <cstddef>

namespace OS::DyeGate {
    // The pure half of "when has a dye actually been painted"
    enum class SlotPaintState {
        kNoDye,            // no channel set on this slot
        kNothingWorn,      // dyed, but nothing is staged here
        kClonePending,     // dyed, geometry staged, 3D attach has not run yet
        kClonedElsewhere,  // dyed and staged, but a lower slot carries the clone
        kForeignOccupant,  // dyed, but what is in the slot is not ours to paint
        kReady,            // dyed and the clone is attached
    };

    // a_staged is "objects[bit].addon != nullptr || objects[bit].part != nullptr"
    [[nodiscard]] constexpr SlotPaintState ClassifySlot(bool a_dyeSet, bool a_hasClone,
                                                        bool a_staged, bool a_foreign,
                                                        bool a_ownsClone) {
        if (!a_dyeSet) {
            return SlotPaintState::kNoDye;
        }
        if (a_foreign) {
            return SlotPaintState::kForeignOccupant;
        }
        if (a_hasClone) {
            return SlotPaintState::kReady;
        }
        if (!a_staged) {
            return SlotPaintState::kNothingWorn;
        }
        return a_ownsClone ? SlotPaintState::kClonePending
                           : SlotPaintState::kClonedElsewhere;
    }

    // Real painting attempts one biped rebuild is worth
    inline constexpr unsigned kRepaintAttempts = 12;

    // Hard bound on links posted, whether or not they walk
    inline constexpr unsigned kRepaintPosts = 256;

    // The minimum real gap between two walks, in milliseconds: a few frames, so 12 walks wait out about a second for a piece's 3D
    inline constexpr unsigned kRepaintGapMs = 80;

    // Spend a walk only when real time moved and walks remain.
    [[nodiscard]] constexpr bool ShouldWalkNow(bool a_gapElapsed, unsigned a_walksLeft) {
        return a_gapElapsed && a_walksLeft > 0;
    }

    [[nodiscard]] constexpr bool ShouldPostAgain(std::size_t a_pending, unsigned a_walksLeft,
                                                 unsigned a_postsLeft) {
        return a_pending > 0 && a_walksLeft > 0 && a_postsLeft > 0;
    }

    [[nodiscard]] constexpr bool DrainedWithoutWaiting(unsigned a_walksLeft,
                                                       unsigned a_postsLeft) {
        return a_postsLeft == 0 && a_walksLeft > 0;
    }

    // ---- what one swap record's teardown may do -----------------------------
    enum class TeardownAction {
        kRestore,      // put the original material and flags back, then release
        kReleaseOnly,  // release our reference and touch nothing in the scene
    };

    [[nodiscard]] constexpr TeardownAction ClassifyTeardown(bool a_propStillOurs,
                                                            bool a_attached,
                                                            bool a_hasOriginal) {
        return a_propStillOurs && a_attached && a_hasOriginal
                   ? TeardownAction::kRestore
                   : TeardownAction::kReleaseOnly;
    }

    // Is the actor's second biped holder worth a walk of its own?
    [[nodiscard]] constexpr bool ShouldWalkSecondBiped(const void* a_first,
                                                       const void* a_second) {
        return a_first != nullptr && a_second != nullptr && a_first != a_second;
    }
}  // namespace OS::DyeGate
