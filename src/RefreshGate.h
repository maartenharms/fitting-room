#pragma once

#include <cstdint>

namespace OS::RefreshGate {
    enum class StagedUpdate {
        kNone,
        kBodyOnly,
        kEquipment,
    };

    // A body preset or ORefit edit changes no biped object
    [[nodiscard]] constexpr StagedUpdate ClassifyStagedUpdate(
        bool a_bodyDiffers, std::uint32_t a_changedSlots, bool a_hairDiffers,
        bool a_hairTintDiffers, bool a_hairStyleDiffers, bool a_dyeDiffers,
        bool a_headPartsDiffer, bool a_eyeTintDiffers) {
        if (a_changedSlots != 0 || a_hairDiffers || a_hairTintDiffers ||
            a_hairStyleDiffers || a_dyeDiffers || a_headPartsDiffer ||
            a_eyeTintDiffers) {
            return StagedUpdate::kEquipment;
        }
        return a_bodyDiffers ? StagedUpdate::kBodyOnly : StagedUpdate::kNone;
    }

    // Whether the head editor closing has to re-assert the outfit's hair colour
    [[nodiscard]] constexpr bool ShouldReassertAfterHeadEditor(bool a_isHeadEditor,
                                                              bool a_opening,
                                                              bool a_outfitDrivesTint) {
        return a_isHeadEditor && !a_opening && a_outfitDrivesTint;
    }

    // What the head editor opening or closing means for the outfit's eye and brow types
    enum class HeadEditorHandoff : std::uint8_t {
        kNone,
        kStandDown,  // opening: put their own parts back, drop our capture
        kReassert,
    };

    [[nodiscard]] constexpr HeadEditorHandoff ClassifyHeadPartHandoff(
        bool a_isHeadEditor, bool a_opening, bool a_outfitDrivesHeadParts) {
        if (!a_isHeadEditor || !a_outfitDrivesHeadParts) {
            return HeadEditorHandoff::kNone;
        }
        return a_opening ? HeadEditorHandoff::kStandDown : HeadEditorHandoff::kReassert;
    }

    // The character-editor visit: what Fitting Room knew about one dimension of the look at the two edges of a
    // RaceSexMenu visit
    struct LookDimension {
        bool          hasDefault{ false };       // DefaultLook holds one right now
        bool          defaultAuthored{ false };  // the ladder chose kDefault at the OPEN edge
        bool          readable{ false };         // BOTH edges read successfully
        bool          weWrote{ false };          // FR wrote THIS actor's THIS dimension
        std::uint32_t before{ 0 };
        std::uint32_t after{ 0 };
    };

    enum class DefaultVerdict : std::uint8_t {
        kNoDefault,      // nothing bought here, so nothing to lose
        kUnarmed,        // a close with no matching open reading
        kUnreadable,     // a reading failed; uncertainty must not authorise a delete
        kOurOwnWrite,    // Fitting Room moved it during the visit, not the player
        kIdentityMoved,  // race or sex moved, or could not be shown to be steady
        kUnchanged,      // they visited and left this alone
        kDormant,        // it moved, but this default was not what they were wearing
        kClear,          // they changed the thing the default was authoring
    };

    // Independent of the deletion on purpose
    enum class BaselineRepair : std::uint8_t { kNone, kReseed };

    struct EditorVisit {
        bool armed{ false };
        // Any doubt about identity kills the deletion for every dimension, since a race or sex change is reversible
        // inside the menu and a switch-race event can land after the close
        bool          identityChanged{ false };   // base race or sex differ across the edges
        bool          identitySwitched{ false };  // a switch-race COMPLETED during the visit
        bool          identityReadable{ false };  // race and sex read at BOTH edges
        LookDimension hair{}, eyes{}, brows{}, facialHair{}, hairColour{};
    };

    struct VisitOutcome {
        DefaultVerdict hair{ DefaultVerdict::kNoDefault },
            eyes{ DefaultVerdict::kNoDefault }, brows{ DefaultVerdict::kNoDefault },
            facialHair{ DefaultVerdict::kNoDefault },
            hairColour{ DefaultVerdict::kNoDefault };
        BaselineRepair repairHair{ BaselineRepair::kNone },
            repairEyes{ BaselineRepair::kNone }, repairBrows{ BaselineRepair::kNone },
            repairFacialHair{ BaselineRepair::kNone },
            repairHairColour{ BaselineRepair::kNone };

        [[nodiscard]] constexpr int ClearedCount() const {
            const auto one = [](DefaultVerdict a_v) {
                return a_v == DefaultVerdict::kClear ? 1 : 0;
            };
            return one(hair) + one(eyes) + one(brows) + one(facialHair) + one(hairColour);
        }
        [[nodiscard]] constexpr int ReseededCount() const {
            const auto one = [](BaselineRepair a_r) {
                return a_r == BaselineRepair::kReseed ? 1 : 0;
            };
            return one(repairHair) + one(repairEyes) + one(repairBrows) +
                   one(repairFacialHair) + one(repairHairColour);
        }
    };

    [[nodiscard]] constexpr DefaultVerdict ClassifyVisitedDefault(
        bool a_armed, bool a_identityMoved, const LookDimension& a_dim) {
        // "Nothing bought here" comes first, so the common case never reaches
        // DefaultLook::Clear, which always logs.
        if (!a_dim.hasDefault) {
            return DefaultVerdict::kNoDefault;
        }
        if (!a_armed) {
            return DefaultVerdict::kUnarmed;
        }
        if (!a_dim.readable) {
            return DefaultVerdict::kUnreadable;
        }
        if (a_dim.weWrote) {
            return DefaultVerdict::kOurOwnWrite;
        }
        if (a_identityMoved) {
            return DefaultVerdict::kIdentityMoved;
        }
        if (a_dim.before == a_dim.after) {
            return DefaultVerdict::kUnchanged;
        }
        if (!a_dim.defaultAuthored) {
            return DefaultVerdict::kDormant;
        }
        return DefaultVerdict::kClear;
    }

    [[nodiscard]] constexpr BaselineRepair ClassifyBaselineRepair(
        bool a_armed, const LookDimension& a_dim) {
        const bool moved = a_dim.before != a_dim.after;
        return (a_armed && a_dim.readable && !a_dim.weWrote && moved)
                   ? BaselineRepair::kReseed
                   : BaselineRepair::kNone;
    }

    [[nodiscard]] constexpr VisitOutcome ClassifyEditorVisit(const EditorVisit& a_visit) {
        const bool moved = a_visit.armed && (a_visit.identityChanged ||
                                             a_visit.identitySwitched ||
                                             !a_visit.identityReadable);
        VisitOutcome out;
        out.hair       = ClassifyVisitedDefault(a_visit.armed, moved, a_visit.hair);
        out.eyes       = ClassifyVisitedDefault(a_visit.armed, moved, a_visit.eyes);
        out.brows      = ClassifyVisitedDefault(a_visit.armed, moved, a_visit.brows);
        out.facialHair = ClassifyVisitedDefault(a_visit.armed, moved, a_visit.facialHair);
        out.hairColour = ClassifyVisitedDefault(a_visit.armed, moved, a_visit.hairColour);
        out.repairHair       = ClassifyBaselineRepair(a_visit.armed, a_visit.hair);
        out.repairEyes       = ClassifyBaselineRepair(a_visit.armed, a_visit.eyes);
        out.repairBrows      = ClassifyBaselineRepair(a_visit.armed, a_visit.brows);
        out.repairFacialHair = ClassifyBaselineRepair(a_visit.armed, a_visit.facialHair);
        out.repairHairColour = ClassifyBaselineRepair(a_visit.armed, a_visit.hairColour);
        return out;
    }

    [[nodiscard]] constexpr const char* VerdictName(DefaultVerdict a_v) {
        switch (a_v) {
            case DefaultVerdict::kNoDefault:     return "no default";
            case DefaultVerdict::kUnarmed:       return "unarmed";
            case DefaultVerdict::kUnreadable:    return "unreadable";
            case DefaultVerdict::kOurOwnWrite:   return "our own write";
            case DefaultVerdict::kIdentityMoved: return "race or sex not steady";
            case DefaultVerdict::kUnchanged:     return "unchanged";
            case DefaultVerdict::kDormant:       return "default was dormant";
            case DefaultVerdict::kClear:         return "cleared";
        }
        return "?";
    }

    // Pure state machine behind the player refresh deferral
    class BlockingCooldown {
    public:
        [[nodiscard]] bool Ready(bool a_blocking, double a_nowSeconds) {
            if (a_blocking) {
                sawBlocking_ = true;
                releasedAt_  = -1.0;
                return false;
            }
            if (!sawBlocking_) {
                return true;
            }
            if (releasedAt_ < 0.0) {
                releasedAt_ = a_nowSeconds;
                return false;
            }
            if (a_nowSeconds - releasedAt_ < 1.0) {
                return false;
            }
            sawBlocking_ = false;
            releasedAt_  = -1.0;
            return true;
        }

    private:
        bool   sawBlocking_{ false };
        double releasedAt_{ -1.0 };
    };
}  // namespace OS::RefreshGate
