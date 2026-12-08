#include "DyePromotion.h"

#include <set>
#include <utility>

namespace OS {
    PromotionResult Promote(const std::vector<DyePromotable>& a_palette,
                            const DyeRuleSet&                 a_rules,
                            const DyeWorldState&              a_world,
                            DyeUnlockSet&                     a_set) {
        PromotionResult result;
        {
            std::set<std::string_view> present;
            for (const auto& dye : a_palette) {
                present.insert(dye.id);
            }
            for (auto& key : a_rules.DyeKeys()) {
                if (!present.contains(key)) {
                    result.unmatchedDyeRules.push_back(std::move(key));
                }
            }
        }
        for (const auto& dye : a_palette) {
            if (!dye.rarity.empty() && !a_rules.Covers(dye.id, dye.rarity)) {
                ++result.unmatchedRarities[dye.rarity];
            }
            if (a_set.Has(dye.id)) {
                continue;  // already held: not re-reported, and never rechecked
            }
            if (AllSatisfied(a_rules.For(dye.id, dye.rarity), a_world) &&
                a_set.Add(dye.id)) {
                result.gained.push_back(dye.id);
            }
        }
        return result;
    }
}  // namespace OS
