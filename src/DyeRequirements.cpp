#include "DyeRequirements.h"

#include <algorithm>

namespace OS {
    namespace {
        template <class Map, class Key>
        std::uint32_t ValueOr0(const Map& a_map, const Key& a_key) {
            const auto it = a_map.find(a_key);
            return it == a_map.end() ? 0u : it->second;
        }
    }  // namespace

    DyeRequirements DescribeDyeRequirements(
        const std::vector<DyeCondition>& a_conds, const DyeWorldState& a_world) {
        DyeRequirements out;

        if (std::any_of(a_conds.begin(), a_conds.end(),
                        [](const DyeCondition& c) {
                            return c.kind == DyeCondKind::kNever;
                        })) {
            out.unreadable = true;
            out.allMet     = false;
            return out;
        }

        out.clauses.reserve(a_conds.size());
        for (const auto& cond : a_conds) {
            DyeClause clause;
            clause.kind = cond.kind;

            switch (cond.kind) {
            case DyeCondKind::kAlways:
                continue;

            case DyeCondKind::kNever:
                continue;

            case DyeCondKind::kLevel:
                clause.required = cond.min;
                clause.hasValue = true;
                clause.value    = a_world.level;
                break;

            case DyeCondKind::kSkill:
                clause.subject.assign(SkillNameByAV(cond.skill));
                clause.required = cond.min;
                clause.hasValue = true;
                clause.value    = ValueOr0(a_world.skills, cond.skill);
                break;

            case DyeCondKind::kQuest:
                clause.subject = cond.quest.plugin;
                clause.formId  = cond.quest.formId;
                break;

            case DyeCondKind::kLocationCleared:
                clause.subject = cond.location.plugin;
                clause.formId  = cond.location.formId;
                break;

            case DyeCondKind::kDeed:
                clause.subject  = cond.deed;
                clause.required = cond.min;
                clause.hasValue = true;
                clause.value    = ValueOr0(a_world.deeds, cond.deed);
                break;
            }

            clause.met = Satisfied(cond, a_world);
            out.clauses.push_back(std::move(clause));
        }

        out.allMet = std::all_of(out.clauses.begin(), out.clauses.end(),
                                 [](const DyeClause& c) { return c.met; });
        return out;
    }
}  // namespace OS
