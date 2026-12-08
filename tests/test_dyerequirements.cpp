#include "DyeRequirements.h"

#include <cstdio>
#include <string>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

using namespace OS;

static const DyeClause& Clause(const DyeRequirements& a_r, std::size_t a_i) {
    static const DyeClause kNone{};
    return a_i < a_r.clauses.size() ? a_r.clauses[a_i] : kNone;
}

// A character at level 20 who has maxed Smithing, trained Alchemy a little,
// finished one quest and dyed nine channels.
static DyeWorldState Character() {
    DyeWorldState w;
    w.level                 = 20;
    w.skills[10]            = 100;  // Smithing
    w.skills[16]            = 41;   // Alchemy
    w.questsDone.insert(QuestRef{ "Skyrim.esm", 0x0002A12F });
    w.deeds["channelsDyed"] = 9;
    return w;
}

static DyeCondition Level(std::uint32_t a_min) {
    DyeCondition c;
    c.kind = DyeCondKind::kLevel;
    c.min  = a_min;
    return c;
}

static DyeCondition Skill(std::uint32_t a_av, std::uint32_t a_min) {
    DyeCondition c;
    c.kind  = DyeCondKind::kSkill;
    c.skill = a_av;
    c.min   = a_min;
    return c;
}

static DyeCondition Deed(const char* a_name, std::uint32_t a_min) {
    DyeCondition c;
    c.kind = DyeCondKind::kDeed;
    c.deed = a_name;
    c.min  = a_min;
    return c;
}

static DyeCondition Quest(const char* a_plugin, std::uint32_t a_formId) {
    DyeCondition c;
    c.kind  = DyeCondKind::kQuest;
    c.quest = QuestRef{ a_plugin, a_formId };
    return c;
}

int main() {
    const auto world = Character();

    {  // The inverse of SkillByName, and it has to round trip for all eighteen.
        for (std::uint32_t av = kFirstSkillAV; av <= kLastSkillAV; ++av) {
            const auto name = SkillNameByAV(av);
            CHECK(!name.empty());
            const auto back = SkillByName(name);
            CHECK(back.has_value());
            CHECK(back.value_or(0) == av);
        }
        // Nothing outside the block is a skill. The parser can never produce
        // one, but a corrupt co-save or a hand-built condition can.
        CHECK(SkillNameByAV(kFirstSkillAV - 1).empty());
        CHECK(SkillNameByAV(kLastSkillAV + 1).empty());
        CHECK(SkillNameByAV(0).empty());
    }

    {  // a level clause carries the requirement and the reading beside it
        const auto r = DescribeDyeRequirements({ Level(15) }, world);
        CHECK(!r.unreadable);
        CHECK(r.allMet);
        CHECK(r.clauses.size() == 1);
        CHECK(Clause(r, 0).kind == DyeCondKind::kLevel);
        CHECK(Clause(r, 0).required == 15);
        CHECK(Clause(r, 0).hasValue);
        CHECK(Clause(r, 0).value == 20);
        CHECK(Clause(r, 0).met);
        CHECK(Clause(r, 0).subject.empty());  // a level has no subject to name
    }

    {  // and an unmet one still reports the reading, which is the whole point:
       // "Level 35" alone reads as broken next to a character sheet
        const auto r = DescribeDyeRequirements({ Level(35) }, world);
        CHECK(!r.allMet);
        CHECK(r.clauses.size() == 1);
        CHECK(Clause(r, 0).required == 35);
        CHECK(Clause(r, 0).value == 20);
        CHECK(!Clause(r, 0).met);
    }

    {  // a skill clause names the skill. Skyrim's own Skills menu shows the
        const auto r = DescribeDyeRequirements({ Skill(16, 65) }, world);
        CHECK(r.clauses.size() == 1);
        CHECK(Clause(r, 0).kind == DyeCondKind::kSkill);
        CHECK(Clause(r, 0).subject == "Alchemy");
        CHECK(Clause(r, 0).required == 65);
        CHECK(Clause(r, 0).hasValue);
        CHECK(Clause(r, 0).value == 41);
        CHECK(!Clause(r, 0).met);
        CHECK(!r.allMet);
    }

    {  // a skill the world never gathered reads as zero rather than as absent,
        const auto r = DescribeDyeRequirements({ Skill(18, 1) }, world);  // Alteration
        CHECK(r.clauses.size() == 1);
        CHECK(Clause(r, 0).subject == "Alteration");
        CHECK(Clause(r, 0).hasValue);
        CHECK(Clause(r, 0).value == 0);
        CHECK(!Clause(r, 0).met);
    }

    {  // an ActorValue that is not one of the eighteen leaves the subject
       // Empty rather than inventing a name. The UI needs to be able to tell.
        const auto r = DescribeDyeRequirements({ Skill(99, 10) }, world);
        CHECK(r.clauses.size() == 1);
        CHECK(Clause(r, 0).subject.empty());
        CHECK(Clause(r, 0).required == 10);
        CHECK(Clause(r, 0).value == 0);
        CHECK(!Clause(r, 0).met);
    }

    {  // a deed carries its own name through, so the UI can label the one it
        const auto met = DescribeDyeRequirements({ Deed("channelsDyed", 5) }, world);
        CHECK(met.clauses.size() == 1);
        CHECK(Clause(met, 0).kind == DyeCondKind::kDeed);
        CHECK(Clause(met, 0).subject == "channelsDyed");
        CHECK(Clause(met, 0).required == 5);
        CHECK(Clause(met, 0).hasValue);
        CHECK(Clause(met, 0).value == 9);
        CHECK(Clause(met, 0).met);

        const auto unmet = DescribeDyeRequirements({ Deed("channelsDyed", 25) }, world);
        CHECK(Clause(unmet, 0).value == 9);
        CHECK(!Clause(unmet, 0).met);

        // A deed nobody counts reads zero, not absent.
        const auto unknown = DescribeDyeRequirements({ Deed("dragonsSlain", 1) }, world);
        CHECK(Clause(unknown, 0).subject == "dragonsSlain");
        CHECK(Clause(unknown, 0).hasValue);
        CHECK(Clause(unknown, 0).value == 0);
        CHECK(!Clause(unknown, 0).met);
    }

    {  // A quest has no number. This module is pure, so it cannot reach
       // TESForm to resolve a display name, and it must not pretend to: it hands back the plugin and the local form id
       // and says there is no reading, so the UI writes something honest and generic
        const auto done = DescribeDyeRequirements(
            { Quest("Skyrim.esm", 0x0002A12F) }, world);
        CHECK(done.clauses.size() == 1);
        CHECK(Clause(done, 0).kind == DyeCondKind::kQuest);
        CHECK(Clause(done, 0).subject == "Skyrim.esm");
        CHECK(Clause(done, 0).formId == 0x0002A12Fu);
        CHECK(!Clause(done, 0).hasValue);
        CHECK(Clause(done, 0).value == 0);
        CHECK(Clause(done, 0).met);
        CHECK(done.allMet);

        // Same form id in a different plugin is a different quest. The pair is
        // the identity; neither half is.
        const auto other = DescribeDyeRequirements(
            { Quest("Dawnguard.esm", 0x0002A12F) }, world);
        CHECK(!Clause(other, 0).met);
        CHECK(!other.allMet);
    }

    {  // An array is an and, so every clause is shown and each carries its own
        const auto r = DescribeDyeRequirements(
            { Level(15), Skill(10, 100), Deed("channelsDyed", 25) }, world);
        CHECK(r.clauses.size() == 3);
        CHECK(Clause(r, 0).met);   // level 15, they are 20
        CHECK(Clause(r, 1).met);   // Smithing 100, they have 100
        CHECK(!Clause(r, 2).met);  // 25 channels, they have dyed 9
        CHECK(!r.allMet);
        CHECK(Clause(r, 0).kind == DyeCondKind::kLevel);
        CHECK(Clause(r, 1).kind == DyeCondKind::kSkill);
        CHECK(Clause(r, 2).kind == DyeCondKind::kDeed);
    }

    {  // kALWAYS earns no clause. It cannot appear on a locked dye, and drawing
        const auto only = DescribeDyeRequirements(
            { DyeCondition{} }, world);  // the default kind is kAlways
        CHECK(!only.unreadable);
        CHECK(only.clauses.empty());
        CHECK(only.allMet);

        const auto mixed = DescribeDyeRequirements(
            { DyeCondition{}, Level(35) }, world);
        CHECK(mixed.clauses.size() == 1);
        CHECK(Clause(mixed, 0).kind == DyeCondKind::kLevel);
        CHECK(!mixed.allMet);
    }

    {  // no rule at all is no obstacle, the same answer AllSatisfied gives an
       // empty list. A pack that never opted into an economy lands here.
        const auto r = DescribeDyeRequirements({}, world);
        CHECK(!r.unreadable);
        CHECK(r.clauses.empty());
        CHECK(r.allMet);
    }

    {  // kNEVER is not a condition and must not render as one. It is what the
        DyeCondition never;
        never.kind = DyeCondKind::kNever;

        const auto r = DescribeDyeRequirements({ never }, world);
        CHECK(r.unreadable);
        CHECK(r.clauses.empty());
        CHECK(!r.allMet);
    }

    {  // and it takes the whole rule with it. An array is an and, so one
        DyeCondition never;
        never.kind = DyeCondKind::kNever;

        const auto r = DescribeDyeRequirements({ Level(15), never }, world);
        CHECK(r.unreadable);
        CHECK(r.clauses.empty());
        CHECK(!r.allMet);

        // Either side of a readable clause, same answer.
        const auto first = DescribeDyeRequirements({ never, Level(15) }, world);
        CHECK(first.unreadable);
        CHECK(first.clauses.empty());
        CHECK(!first.allMet);
    }

    {  // allMet agrees with AllSatisfied on every shape above, because two
        const std::vector<std::vector<DyeCondition>> rules{
            {},
            { DyeCondition{} },
            { Level(15) },
            { Level(35) },
            { Skill(10, 100) },
            { Skill(16, 65) },
            { Deed("channelsDyed", 5) },
            { Deed("channelsDyed", 25) },
            { Quest("Skyrim.esm", 0x0002A12F) },
            { Quest("Dawnguard.esm", 0x0002A12F) },
            { Level(15), Skill(10, 100), Deed("channelsDyed", 25) },
        };
        for (const auto& conds : rules) {
            CHECK(DescribeDyeRequirements(conds, world).allMet ==
                  AllSatisfied(conds, world));
        }
    }

    if (g_failures == 0) {
        std::printf("DyeRequirementsTests: all passed\n");
        return 0;
    }
    std::printf("DyeRequirementsTests: %d failure(s)\n", g_failures);
    return 1;
}
