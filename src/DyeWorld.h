#pragma once

#include "DyeConditions.h"
#include "DyeRules.h"
#include "DyeUnlocks.h"

#include <map>
#include <string>

namespace OS::DyeWorld {
    // Gather everything the rules can ask about, once
    [[nodiscard]] DyeWorldState Gather(const DyeRuleSet&   a_rules,
                                       const DyeUnlockSet& a_unlocks);

    // The names of every quest and location the rules mention, so a locked swatch can say which one
    [[nodiscard]] std::map<QuestRef, std::string> NameRefs(const DyeRuleSet& a_rules);
}  // namespace OS::DyeWorld
