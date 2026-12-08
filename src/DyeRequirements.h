#pragma once

#include "DyeConditions.h"

#include <cstdint>
#include <string>
#include <vector>

namespace OS {
    // One clause of an unlock rule, turned into the three things a locked swatch has to be able to say: what it asks
    // for, what the character actually reads, and whether that is enough
    struct DyeClause {
        // Never kNever and never kAlways
        DyeCondKind kind{ DyeCondKind::kAlways };

        // kSkill: the skill's rules-file name, "Smithing"
        std::string subject;

        std::uint32_t required{ 0 };  // kLevel, kSkill, kDeed
        std::uint32_t formId{ 0 };    // kQuest, the local id inside the plugin

        bool          hasValue{ false };
        std::uint32_t value{ 0 };

        bool met{ false };
    };

    // A whole rule, turned into what a locked swatch draws.
    struct DyeRequirements {
        // The rule could not be read, which is a different answer from "you have not earned it yet" and has to stay
        // distinguishable. kNever is not authorable
        bool unreadable{ false };

        std::vector<DyeClause> clauses;

        bool allMet{ false };
    };

    // Describe one dye's rule against one reading of the world
    [[nodiscard]] DyeRequirements DescribeDyeRequirements(
        const std::vector<DyeCondition>& a_conds, const DyeWorldState& a_world);
}  // namespace OS
