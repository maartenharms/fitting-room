#include "PCH.h"

#include "DyeWorld.h"

#include "DyeStatDeed.h"
#include "DyeStats.h"

namespace OS::DyeWorld {
    namespace {
        using AV    = RE::ActorValue;
        using Skill = RE::PlayerCharacter::PlayerSkills::Data::Skills::Skill;

        [[nodiscard]] constexpr bool MapsTo(AV a_av, Skill a_skill) {
            return static_cast<std::uint32_t>(a_av) - kFirstSkillAV ==
                   static_cast<std::uint32_t>(a_skill);
        }

        static_assert(Skill::kTotal == kLastSkillAV - kFirstSkillAV + 1,
                      "legendaryLevels must be exactly as long as the skill "
                      "range this file loops over, or the shifted index reads "
                      "past the end of it");

        static_assert(MapsTo(AV::kOneHanded, Skill::kOneHanded));
        static_assert(MapsTo(AV::kTwoHanded, Skill::kTwoHanded));
        static_assert(MapsTo(AV::kArchery, Skill::kArchery));
        static_assert(MapsTo(AV::kBlock, Skill::kBlock));
        static_assert(MapsTo(AV::kSmithing, Skill::kSmithing));
        static_assert(MapsTo(AV::kHeavyArmor, Skill::kHeavyArmor));
        static_assert(MapsTo(AV::kLightArmor, Skill::kLightArmor));
        static_assert(MapsTo(AV::kPickpocket, Skill::kPickpocket));
        static_assert(MapsTo(AV::kLockpicking, Skill::kLockpicking));
        static_assert(MapsTo(AV::kSneak, Skill::kSneak));
        static_assert(MapsTo(AV::kAlchemy, Skill::kAlchemy));
        static_assert(MapsTo(AV::kSpeech, Skill::kSpeech));
        static_assert(MapsTo(AV::kAlteration, Skill::kAlteration));
        static_assert(MapsTo(AV::kConjuration, Skill::kConjuration));
        static_assert(MapsTo(AV::kDestruction, Skill::kDestruction));
        static_assert(MapsTo(AV::kIllusion, Skill::kIllusion));
        static_assert(MapsTo(AV::kRestoration, Skill::kRestoration));
        static_assert(MapsTo(AV::kEnchanting, Skill::kEnchanting));
    }  // namespace

    DyeWorldState Gather(const DyeRuleSet&   a_rules,
                         const DyeUnlockSet& a_unlocks) {
        DyeWorldState out;

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return out;
        }

        out.level = player->GetLevel();

        const auto* pskills = player->GetInfoRuntimeData().skills;
        const auto* sdata   = pskills ? pskills->data : nullptr;

        if (auto* avo = player->AsActorValueOwner()) {
            for (std::uint32_t av = kFirstSkillAV; av <= kLastSkillAV; ++av) {
                const auto value =
                    avo->GetBaseActorValue(static_cast<RE::ActorValue>(av));
                out.skills[av] = (value > 0.0f && value < 4294967296.0f)
                                     ? static_cast<std::uint32_t>(value)
                                     : 0u;

                if (sdata && out.skills[av] < 100u &&
                    sdata->legendaryLevels[av - kFirstSkillAV] > 0) {
                    out.skills[av] = 100u;
                }
            }
        }

        if (auto* handler = RE::TESDataHandler::GetSingleton()) {
            for (const auto& ref : a_rules.QuestRefs()) {
                auto* quest =
                    handler->LookupForm<RE::TESQuest>(ref.formId, ref.plugin);
                if (quest && quest->IsCompleted()) {
                    out.questsDone.insert(ref);
                }
            }
            for (const auto& ref : a_rules.LocationRefs()) {
                auto* location =
                    handler->LookupForm<RE::BGSLocation>(ref.formId, ref.plugin);
                if (location && location->IsCleared()) {
                    out.locationsCleared.insert(ref);
                }
            }
        }

        out.deeds[kDeedChannelsDyed] = a_unlocks.Deed(kDeedChannelsDyed);

        const auto stats = DyeStats::Values();
        for (const auto& name : a_rules.StatNames()) {
            const auto it = stats.find(name);
            out.deeds[std::string(kStatDeedPrefix) + name] =
                it == stats.end() ? 0u : it->second;
        }

        return out;
    }

    std::map<QuestRef, std::string> NameRefs(const DyeRuleSet& a_rules) {
        std::map<QuestRef, std::string> out;
        auto* const                     handler = RE::TESDataHandler::GetSingleton();
        if (!handler) {
            return out;
        }

        const auto take = [&out](const QuestRef& a_ref, const RE::TESFullName* a_named) {
            if (!a_named) {
                return;
            }
            const std::string_view name = a_named->GetFullName();
            if (name.empty()) {
                return;
            }
            out[a_ref] = std::string(name);
        };

        for (const auto& ref : a_rules.QuestRefs()) {
            take(ref, handler->LookupForm<RE::TESQuest>(ref.formId, ref.plugin));
        }
        for (const auto& ref : a_rules.LocationRefs()) {
            take(ref, handler->LookupForm<RE::BGSLocation>(ref.formId, ref.plugin));
        }

        const auto refs = a_rules.QuestRefs().size() + a_rules.LocationRefs().size();
        if (out.size() < refs) {
            spdlog::info(
                "Dye unlocks: named {} of {} quest/location requirement(s); the rest name their plugin, as the form "
                "didn't resolve or has no name",
                         out.size(), refs);
        } else {
            spdlog::info("Dye unlocks: named all {} quest/location requirement(s).",
                         refs);
        }
        return out;
    }
}  // namespace OS::DyeWorld
