#pragma once

#include <cstddef>
#include <cstdint>

namespace OS::TutorialPlan {
    // One tutorial per page, and that is not a presentation choice
    enum class Id : std::uint8_t {
        kWelcome = 0,  // the rail, once, before any page
        kOutfits,
        kDye,
        kPresets,
        kRules,
        kShape,
        kBodyStudio,
        kOverlays,
        // The Looks page (kProfiles in PaneMode; "Looks" everywhere the player can read)
        kLooks,
        // Last, and gated on the rest
        kClosing,
        kCount
    };

    inline constexpr std::size_t kMaxSteps = 6;

    [[nodiscard]] constexpr std::uint32_t Bit(Id a_id) {
        return 1u << static_cast<std::uint32_t>(a_id);
    }

    [[nodiscard]] constexpr bool Seen(std::uint32_t a_seen, Id a_id) {
        return (a_seen & Bit(a_id)) != 0u;
    }

    [[nodiscard]] constexpr std::uint32_t MarkSeen(std::uint32_t a_seen, Id a_id) {
        return a_seen | Bit(a_id);
    }

    [[nodiscard]] constexpr bool ShouldFire(std::uint32_t a_seen, Id a_id,
                                            std::size_t a_stepCount, bool a_pageReady,
                                            bool a_otherPopupOpen, bool a_enabled) {
        return a_enabled && a_stepCount != 0 && a_pageReady && !a_otherPopupOpen &&
               !Seen(a_seen, a_id);
    }

    // Whether a finished run has earned the flag
    [[nodiscard]] constexpr bool ShouldMarkSeen(std::size_t a_shown, std::size_t a_total,
                                                bool a_skipped) {
        return a_skipped || a_shown >= a_total;
    }

    // Skip counts as done
    [[nodiscard]] constexpr std::uint32_t Finish(std::uint32_t a_seen, Id a_id) {
        return MarkSeen(a_seen, a_id);
    }

    // Nothing has been seen. What the replay button writes.
    inline constexpr std::uint32_t kNothingSeen = 0u;

    // Whether every tutorial except the send-off has been finished
    [[nodiscard]] constexpr bool ReadyForClosing(std::uint32_t a_seen) {
        for (std::uint8_t raw = 0; raw < static_cast<std::uint8_t>(Id::kClosing); ++raw) {
            if (!Seen(a_seen, static_cast<Id>(raw))) {
                return false;
            }
        }
        return true;
    }

    static_assert(static_cast<std::uint32_t>(Id::kCount) <= 32,
                  "the seen set is a uint32 mask, so there is room for 32 tutorials");
    static_assert(!Seen(kNothingSeen, Id::kOutfits), "a fresh install has seen nothing");
    static_assert(Seen(Finish(kNothingSeen, Id::kOutfits), Id::kOutfits),
                  "finishing marks it seen");
    static_assert(!Seen(Finish(kNothingSeen, Id::kOutfits), Id::kDye),
                  "finishing one must not mark another, or a page that appears "
                  "later is silently counted as taught");
    static_assert(ShouldFire(kNothingSeen, Id::kOutfits, 3, true, false, true),
                  "an unseen tutorial with cards on a ready page fires");
    static_assert(!ShouldFire(kNothingSeen, Id::kOutfits, 0, true, false, true),
                  "an empty step table never fires");
    static_assert(!ShouldFire(kNothingSeen, Id::kOutfits, 3, false, false, true),
                  "a page with nothing on it teaches nothing");
    static_assert(!ShouldFire(kNothingSeen, Id::kOutfits, 3, true, true, true),
                  "never on top of another modal");
    static_assert(!ShouldFire(Finish(kNothingSeen, Id::kOutfits), Id::kOutfits, 3, true, false,
                              true),
                  "once is once");
    static_assert(!ShouldFire(kNothingSeen, Id::kWelcome, 2, true, false, false),
                  "a player who said no is not asked again, not even by the "
                  "welcome that asked them");
    static_assert(ShouldMarkSeen(4, 4, false),
                  "a run that showed every card it had is taught");
    static_assert(!ShouldMarkSeen(2, 4, false),
                  "a run shortened by a missing requirement is not");
    static_assert(ShouldMarkSeen(2, 4, true),
                  "but skip ends it however short the plan was");
    static_assert(ShouldMarkSeen(3, 3, false),
                  "and a step dropped for a requirement nobody waits on is not "
                  "counted in the total, so Outfits without a follower is done");
    static_assert(!ReadyForClosing(kNothingSeen),
                  "a fresh install has everything still to learn");
    static_assert(!ReadyForClosing(Finish(kNothingSeen, Id::kOutfits)),
                  "one page taught is not all of them");
    static_assert(ReadyForClosing(0x1FFu),
                  "the nine page tutorials done is what the send-off waits for");
    static_assert(!ReadyForClosing(0xFFu),
                  "eight of nine is not all of them; Looks counts");
    static_assert(!ReadyForClosing(0x17Fu),
                  "and Overlays still counts; neither new page may be dropped "
                  "by widening the mask for the other");
    static_assert(!Seen(0x1FFu, Id::kClosing),
                  "and the send-off itself is not among them");
}  // namespace OS::TutorialPlan
