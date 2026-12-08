#pragma once

#include "RuleModel.h"

#include <RE/Skyrim.h>

#include <memory>
#include <string>

namespace OS::AdvancedCondition {
    [[nodiscard]] std::shared_ptr<RE::TESCondition> Parse(const std::string& a_text,
                                                          std::string&       a_error);

    // Materialize and evaluate every Advanced clause in the rule set against the player, writing results into
    // a_snapshot.advanced
    void Resolve(Rules::RuleSet& a_rules, Rules::WorldSnapshot& a_snapshot);

    // Drop the cache. Called when the rule set is reloaded wholesale.
    void ClearCache();
}  // namespace OS::AdvancedCondition
