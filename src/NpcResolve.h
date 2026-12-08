#pragma once

#include "Outfit.h"    // DisplaySet, ComputeDisplaySet
#include "SlotMask.h"  // kBodySkinMask

#include <cstdint>

// The pure render-decision core for the NPC/follower dimension
namespace OS::NpcResolve {
    // Styles are appearance choices, so they remain intact even if the actor has no gameplay item in that slot
    // (notably, a follower may wear a styled helmet without first equipping a real helmet)
    [[nodiscard]] inline DisplaySet WornRequiredDisplay(DisplaySet     a_in,
                                                        std::uint32_t  a_wornCoverageMask) {
        DisplaySet out;
        out.styleMask = a_in.styleMask;
        out.hideMask  = a_in.hideMask & a_wornCoverageMask;

        // Re-derive from the masked hideMask, identical to ComputeDisplaySet - a hide bit dropped by the worn mask must
        // fall out of every submask too, or the hook would skin/cull a slot the actor does not wear
        out.hiddenBodySkinMask   = out.hideMask & kBodySkinMask;
        out.hiddenAttachmentMask = out.hideMask & ~kBodySkinMask;
        out.hair = a_in.hair;  // an appearance choice, not a worn-gear question
        return out;
    }

    // Which outfit an assigned base resolves to when the snapshot is built.
    enum class NpcSource : std::uint8_t {
        kNone,            // suspended, or the base has no active outfit -> vanilla
        kAssignedActive,  // the base's own library's active outfit
        kStagedOverride,  // the editor is staging on this base - preview wins
    };

    [[nodiscard]] inline NpcSource SelectNpcSource(bool a_suspended,
                                                   bool a_stagedTargetMatches,
                                                   bool a_hasActiveOutfit) {
        if (a_suspended) {
            return NpcSource::kNone;
        }
        if (a_stagedTargetMatches) {
            return NpcSource::kStagedOverride;
        }
        if (!a_hasActiveOutfit) {
            return NpcSource::kNone;
        }
        return NpcSource::kAssignedActive;
    }

    [[nodiscard]] constexpr bool StagedTargetMatches(bool          a_hasStagedOutfit,
                                                     bool          a_stagedForPlayer,
                                                     std::uint32_t a_stagedBaseFormID,
                                                     std::uint32_t a_base) {
        return a_hasStagedOutfit && !a_stagedForPlayer && a_stagedBaseFormID != 0 &&
               a_stagedBaseFormID == a_base;
    }

    // §6 race-switch suspension rule
    [[nodiscard]] inline bool ShouldSuspendForRace(bool a_currentRaceIsBeast) {
        return a_currentRaceIsBeast;
    }
}  // namespace OS::NpcResolve
