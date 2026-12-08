#pragma once

#include <cstdint>

namespace OS::NpcHairPlan {
    enum class Action : std::uint8_t {
        kNone,     // she is already right, or she is not ours to touch
        kApply,    // attach what the outfit names
        kRestore,  // put her own hair back
    };

    // What the outfit asks for, already looked up by the caller
    struct Want {
        bool empty{ true };         // the outfit names no hair style at all
        bool resolved{ false };     // ...and the key found a live BGSHeadPart
        bool unsupported{ false };  // ...which NpcHair has already declined
        std::uint32_t formID{ 0 };  // that part's form id, 0 when there is none
    };

    [[nodiscard]] inline Action Plan(bool a_manages, const Want& a_want,
                                     std::uint32_t a_currentFormID) {
        if (!a_manages) {
            return Action::kNone;
        }

        // Equipped gear, or an outfit that simply has no hair style. Anything
        // of ours has to come off; nothing of ours means nothing to do.
        if (a_want.empty) {
            return a_currentFormID != 0 ? Action::kRestore : Action::kNone;
        }

        // The plugin that defined the style has left the load order
        if (!a_want.resolved) {
            return Action::kNone;
        }

        if (a_want.unsupported) {
            return a_currentFormID != 0 ? Action::kRestore : Action::kNone;
        }

        // Already right. This is the answer almost every call gets.
        if (a_want.formID == a_currentFormID) {
            return Action::kNone;
        }

        return Action::kApply;
    }

    // Eight, and the engine's own guard says nine
    inline constexpr std::uint32_t kMaxHeadPartBones = 8;

    enum class Admission : std::uint8_t {
        kAdmit,
        kTooManyBones,  // reads past the end of the override block
        kUnboundBone,   // names a bone that is not on this actor's skeleton
        kBadPartition,  // bone map cannot address the bones the skin carries
        kAdmitSmp,      // FSMP-capable mesh, FSMP live: its path, not ours
    };

    // The third fault: a bone map that names a bone the skin does not carry
    [[nodiscard]] inline bool JudgePartition(std::uint32_t a_partitions,
                                             std::uint32_t a_mapLength,
                                             std::uint32_t a_maxMapEntry,
                                             std::uint32_t a_skinBones) {
        if (a_partitions != 1) {
            return false;  // nothing to judge, or legitimately partitioned
        }
        return a_mapLength > 0 && a_maxMapEntry >= a_skinBones;
    }

    [[nodiscard]] inline Admission JudgeBinding(std::uint32_t a_maxBones,
                                                std::uint32_t a_unboundBones,
                                                bool a_partitionDefect = false) {
        // Severity order when faults stack
        if (a_maxBones > kMaxHeadPartBones) {
            return Admission::kTooManyBones;
        }
        if (a_partitionDefect) {
            return Admission::kBadPartition;
        }
        if (a_unboundBones > 0) {
            return Admission::kUnboundBone;
        }
        return Admission::kAdmit;
    }

    [[nodiscard]] inline Admission JudgeStyle(std::uint32_t a_maxBones,
                                              std::uint32_t a_unboundBones,
                                              bool a_partitionDefect,
                                              bool a_smpCapable,
                                              bool a_fsmpLive) {
        if (a_smpCapable && a_fsmpLive && !a_partitionDefect) {
            return Admission::kAdmitSmp;
        }
        return JudgeBinding(a_maxBones, a_unboundBones, a_partitionDefect);
    }
}  // namespace OS::NpcHairPlan
