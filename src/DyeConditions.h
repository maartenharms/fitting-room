#pragma once

#include <json/json.h>

#include <compare>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace OS {
    // kNever is what the loader substitutes for a rule it could not parse, so a broken rule locks its dye instead of
    // freeing it
    enum class DyeCondKind {
        kAlways,
        kNever,
        kLevel,
        kSkill,
        kQuest,
        kDeed,
        // Cleared, not discovered, and they are different ACHIEVEMENTS
        kLocationCleared,
    };

    // A quest, by the only identity that survives a load order change: the plugin that defines it and the local form id
    // inside that plugin
    struct QuestRef {
        std::string   plugin;
        std::uint32_t formId{ 0 };
        friend auto operator<=>(const QuestRef&, const QuestRef&) = default;
    };

    // One clause of an unlock rule
    struct DyeCondition {
        DyeCondKind   kind{ DyeCondKind::kAlways };
        std::uint32_t min{ 0 };       // kLevel, kSkill, kDeed
        std::uint32_t skill{ 0 };     // kSkill: an RE::ActorValue as a number
        QuestRef      quest;          // kQuest
        QuestRef      location;       // kLocationCleared
        std::string   deed;           // kDeed
    };

    // Everything a condition can ask about, gathered once on the main thread
    struct DyeWorldState {
        std::uint32_t                                    level{ 0 };
        std::unordered_map<std::uint32_t, std::uint32_t> skills;  // ActorValue -> level
        std::set<QuestRef>                               questsDone;
        std::set<QuestRef>                               locationsCleared;
        std::unordered_map<std::string, std::uint32_t>   deeds;
    };

    // Skyrim's eighteen skills occupy a contiguous ActorValue block
    inline constexpr std::uint32_t kFirstSkillAV = 6;
    inline constexpr std::uint32_t kLastSkillAV  = 23;

    // The ActorValue number for a skill name, or nullopt for anything that is not one of Skyrim's eighteen skills
    [[nodiscard]] std::optional<std::uint32_t> SkillByName(std::string_view a_name);

    // The other way round: the rules-file name for an ActorValue number, or an empty view for anything that is not one
    // of the eighteen
    [[nodiscard]] std::string_view SkillNameByAV(std::uint32_t a_av);

    [[nodiscard]] bool Satisfied(const DyeCondition& a_cond,
                                 const DyeWorldState& a_world);

    // Every clause must hold
    [[nodiscard]] bool AllSatisfied(const std::vector<DyeCondition>& a_conds,
                                    const DyeWorldState&             a_world);

    // Parse one clause. Returns false and leaves a_out alone when the entry
    // cannot be trusted.
    [[nodiscard]] bool ConditionFromJson(const Json::Value& a_json,
                                         DyeCondition&      a_out);

    // Parse a whole rule
    [[nodiscard]] bool ConditionsFromJson(const Json::Value&         a_json,
                                          std::vector<DyeCondition>& a_out);
}  // namespace OS
