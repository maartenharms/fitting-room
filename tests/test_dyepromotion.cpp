#include "BuildChannel.h"
#include "DyePalette.h"
#include "DyePromotion.h"

#include <json/json.h>

#include <process.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

using namespace OS;

namespace {
    // One clause, built the way a rules file spells it.
    Json::Value Always() {
        Json::Value list(Json::arrayValue);
        Json::Value c;
        c["type"] = "always";
        list.append(c);
        return list;
    }

    Json::Value AtLevel(unsigned a_min) {
        Json::Value list(Json::arrayValue);
        Json::Value c;
        c["type"] = "level";
        c["min"]  = a_min;
        list.append(c);
        return list;
    }

    std::size_t Unmatched(const PromotionResult& a_result,
                          const std::string&     a_rarity) {
        const auto it = a_result.unmatchedRarities.find(a_rarity);
        return it == a_result.unmatchedRarities.end() ? 0 : it->second;
    }

    bool Names(const std::vector<std::string>& a_keys, std::string_view a_key) {
        return std::ranges::any_of(
            a_keys, [a_key](const std::string& a_entry) { return a_entry == a_key; });
    }

    namespace fs = std::filesystem;

    class ShippedTree {
    public:
        ShippedTree() {
            std::error_code ec;
            previous_ = fs::current_path(ec);
            ok_       = !ec;
            root_     = fs::temp_directory_path(ec) /
                    ("FittingRoomShippedDist-" + std::to_string(_getpid()));
            ok_ = ok_ && !ec;
            fs::remove_all(root_, ec);
            ok_ = ok_ && !ec;
            const auto into = root_ / OS::BuildChannel::DataRoot();
            fs::create_directories(into, ec);
            ok_ = ok_ && !ec;
            fs::copy(fs::path(FR_DIST_DIR), into,
                     fs::copy_options::recursive |
                         fs::copy_options::overwrite_existing,
                     ec);
            ok_ = ok_ && !ec;
            fs::current_path(root_, ec);
            ok_ = ok_ && !ec;
        }
        ~ShippedTree() {
            std::error_code ec;
            fs::current_path(previous_, ec);
            fs::remove_all(root_, ec);
        }
        ShippedTree(const ShippedTree&)            = delete;
        ShippedTree& operator=(const ShippedTree&) = delete;

        [[nodiscard]] bool Ok() const { return ok_; }

    private:
        fs::path root_;
        fs::path previous_;
        bool     ok_{ false };
    };

    DyeWorldState World(std::uint32_t a_level, std::uint32_t a_skill,
                        std::uint32_t a_channelsDyed) {
        DyeWorldState w;
        w.level = a_level;
        for (std::uint32_t av = kFirstSkillAV; av <= kLastSkillAV; ++av) {
            w.skills[av] = a_skill;
        }
        w.deeds[kDeedChannelsDyed] = a_channelsDyed;
        return w;
    }
}  // namespace

int main() {
    {  // promotion adds what is newly satisfied and reports it, so the caller
       // can tell the player. It never removes.
        std::vector<DyePromotable> palette{
            { "eso:free-one", "Common" },
            { "eso:needs-20", "Rare" },
            { "eso:needs-quest", "Rare" },
        };

        Json::Value root;
        root["tiers"]["Common"] = Always();
        root["tiers"]["Rare"]   = AtLevel(20);

        Json::Value questOnly(Json::arrayValue);
        Json::Value q;
        q["type"]   = "quest";
        q["plugin"] = "Skyrim.esm";
        q["formId"] = "0002A12F";
        questOnly.append(q);
        root["dyes"]["eso:needs-quest"] = questOnly;

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);

        DyeWorldState w;
        w.level = 10;

        DyeUnlockSet set;
        auto         result = Promote(palette, rules, w, set);
        CHECK(result.gained.size() == 1);
        CHECK(result.gained[0] == "eso:free-one");
        CHECK(set.Has("eso:free-one"));
        CHECK(!set.Has("eso:needs-20"));
        // the quest is not in questsDone, and unknown must never pass for done
        CHECK(!set.Has("eso:needs-quest"));

        result = Promote(palette, rules, w, set);
        CHECK(result.gained.empty());

        // level up and the Rare tier opens
        w.level = 20;
        result  = Promote(palette, rules, w, set);
        CHECK(result.gained.size() == 1);
        CHECK(result.gained[0] == "eso:needs-20");

        // the world going backwards takes nothing away
        w.level = 1;
        result  = Promote(palette, rules, w, set);
        CHECK(result.gained.empty());
        CHECK(set.Has("eso:needs-20"));
        CHECK(set.Size() == 2);
    }

    {  // the gate. Off, everything is usable whatever the rules say.
        DyeUnlockSet set;
        CHECK(set.Add("eso:obsidian-black"));

        CHECK(CanUseDye("eso:obsidian-black", set, true));
        CHECK(!CanUseDye("eso:void-pitch", set, true));

        CHECK(CanUseDye("eso:obsidian-black", set, false));
        CHECK(CanUseDye("eso:void-pitch", set, false));
    }

    {  // The gold "newly earned" fold, and the reason it needs the mode.
        for (bool locked : { false, true }) {
            for (bool acked : { false, true }) {
                CHECK(!ShowsNewDyeMark(/*unlocksOn*/ false, locked, acked));
            }
        }
        CHECK(ShowsNewDyeMark(true, /*locked*/ false, /*acknowledged*/ false));
        CHECK(!ShowsNewDyeMark(true, false, true));   // seen it already
        CHECK(!ShowsNewDyeMark(true, true, false));   // not earned: the padlock's job
        CHECK(!ShowsNewDyeMark(true, true, true));

        DyeUnlockSet earned;
        CHECK(earned.Add("eso:obsidian-black"));
        const bool lockedHere = !CanUseDye("eso:obsidian-black", earned, true);
        CHECK(!lockedHere);
        CHECK(ShowsNewDyeMark(true, lockedHere, /*acknowledged*/ false));
        const bool lockedOther = !CanUseDye("eso:void-pitch", earned, true);
        CHECK(lockedOther);
        CHECK(!ShowsNewDyeMark(true, lockedOther, /*acknowledged*/ false));
    }

    {  // Announce only what was actually stored. Add refuses an id that is
        std::vector<DyePromotable> palette{
            { "", "Common" },                    // refused: an empty id
            { std::string(400, 'x'), "Common" },  // refused: past kMaxStrLen
            { "eso:real", "Common" },
        };

        Json::Value root;
        root["tiers"]["Common"] = Always();

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);

        DyeWorldState w;
        DyeUnlockSet  set;
        const auto    result = Promote(palette, rules, w, set);
        CHECK(result.gained.size() == 1);
        CHECK(result.gained[0] == "eso:real");
        CHECK(set.Size() == 1);
    }

    {  // A rarity that matched nothing is free, and promotion is the only
        std::vector<DyePromotable> palette{
            { "eso:a", "Dye Stamp" },  // matches the tier, so it is gated
            { "eso:b", "Dye stamp" },  // one letter out: matches nothing
            { "eso:c", "Dye stamp" },
            { "vanilla:d", "" },       // no rarity at all: deliberately free
            { "eso:e", "Rare" },       // own rule, so its missing tier is moot
        };

        Json::Value root;
        root["tiers"]["Dye Stamp"] = AtLevel(60);
        root["dyes"]["eso:e"]      = AtLevel(60);

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);

        DyeWorldState w;
        w.level = 1;
        DyeUnlockSet set;
        auto         result = Promote(palette, rules, w, set);

        CHECK(result.unmatchedRarities.size() == 1);
        CHECK(Unmatched(result, "Dye stamp") == 2);
        CHECK(Unmatched(result, "Dye Stamp") == 0);

        CHECK(result.gained.size() == 3);
        CHECK(!set.Has("eso:a"));
        CHECK(!set.Has("eso:e"));

        result = Promote(palette, rules, w, set);
        CHECK(result.gained.empty());
        CHECK(result.unmatchedRarities.size() == 1);
        CHECK(Unmatched(result, "Dye stamp") == 2);
    }

    {  // An authored [] is not an unmatched rarity, and this is the pair
        std::vector<DyePromotable> palette{
            { "eso:freebie", "Iridescent" },  // its own rule, spelled []
            { "eso:tiered", "Rare" },         // its tier, spelled []
            { "eso:orphan", "Iridescent" },   // genuinely nothing authored
        };

        Json::Value root;
        root["dyes"]["eso:freebie"] = Json::Value(Json::arrayValue);
        root["tiers"]["Rare"]       = Json::Value(Json::arrayValue);

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);

        DyeWorldState w;
        w.level = 1;
        DyeUnlockSet set;
        const auto   result = Promote(palette, rules, w, set);

        // all three really are free. The only difference is whether an author
        // said so, and that difference is the whole report.
        CHECK(result.gained.size() == 3);
        CHECK(result.unmatchedRarities.size() == 1);
        CHECK(Unmatched(result, "Iridescent") == 1);  // the orphan alone
    }

    {  // An orphaned per-dye key, the free-dye route every other report is
        std::vector<DyePromotable> palette{
            { "eso:master-gold", "Common" },
            { "eso:plain", "Common" },
        };

        Json::Value root;
        root["tiers"]["Common"]         = Always();
        root["dyes"]["eso:master_gold"] = AtLevel(50);  // typo: no dye claims it

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);

        DyeWorldState w;
        w.level = 1;
        DyeUnlockSet set;
        auto         result = Promote(palette, rules, w, set);

        CHECK(result.unmatchedDyeRules.size() == 1);
        CHECK(Names(result.unmatchedDyeRules, "eso:master_gold"));
        CHECK(result.unmatchedRarities.empty());

        CHECK(set.Has("eso:master-gold"));

        result = Promote(palette, rules, w, set);
        CHECK(result.gained.empty());
        CHECK(result.unmatchedDyeRules.size() == 1);
    }

    {  // the control, and the half that keeps the report honest. Every key
        std::vector<DyePromotable> palette{
            { "eso:master-gold", "Common" },
        };

        Json::Value root;
        root["tiers"]["Common"]         = Always();
        root["dyes"]["eso:master-gold"] = AtLevel(50);

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);

        DyeWorldState w;
        w.level = 1;
        DyeUnlockSet set;
        const auto   result = Promote(palette, rules, w, set);
        CHECK(result.unmatchedDyeRules.empty());
        CHECK(!set.Has("eso:master-gold"));  // the gate really is holding
    }

    {  // the whole palette against no rules at all. This is what a user who
        std::vector<DyePromotable> palette{
            { "eso:a", "Common" },
            { "eso:b", "Common" },
            { "eso:c", "Rare" },
        };
        const DyeRuleSet rules;  // nothing authored at all
        DyeWorldState    w;
        DyeUnlockSet     set;
        const auto       result = Promote(palette, rules, w, set);
        CHECK(result.gained.size() == 3);
        CHECK(result.unmatchedRarities.size() == 2);
        CHECK(Unmatched(result, "Common") == 2);
        CHECK(Unmatched(result, "Rare") == 1);
    }

    {
        const ShippedTree tree;
        CHECK(tree.Ok());

        const auto rules = DyeRules::Load();
        CHECK(rules.filesScanned == 3);
        CHECK(rules.filesFailed == 0);
        CHECK(rules.rulesRejected == 0);
        CHECK(rules.notes.empty());
        for (const auto& why : rules.failures) {
            std::printf("FAIL shipped rules: %s\n", why.c_str());
            ++g_failures;
        }
        for (const auto& note : rules.notes) {
            std::printf("FAIL shipped rules note: %s\n", note.c_str());
            ++g_failures;
        }
        const auto checked = DyeRules::SnapshotChecked();
        CHECK(checked.healthy);
        CHECK(checked.rules.TierCount() == 5);
        CHECK(checked.rules.DyeCount() == 366);

        {
            const auto stats = checked.rules.StatNames();
            CHECK(stats.size() == 30);
            CHECK(stats.contains("Locations Discovered"));
            CHECK(stats.contains("Civil War Quests Completed"));
            CHECK(stats.contains("Dungeons Cleared"));
            CHECK(stats.contains("Werewolf Transformations"));
            CHECK(stats.contains("Days as a Vampire"));
            CHECK(stats.contains("Standing Stones Found"));
            CHECK(stats.contains("Misc Objectives Completed"));
            CHECK(stats.contains("The Companions Quests Completed"));
            CHECK(stats.contains("Thieves' Guild Quests Completed"));
            CHECK(stats.contains("The Dark Brotherhood Quests Completed"));
            CHECK(!stats.contains("channelsDyed"));
        }

        const auto palReport = DyePalette::Load(0);
        CHECK(palReport.filesScanned == 5);
        CHECK(palReport.entriesRejected == 0);
        CHECK(palReport.idCollisions == 0);
        CHECK(palReport.raritiesDropped == 0);
        std::vector<DyePromotable> palette;
        for (const auto& dye : DyePalette::Snapshot()) {
            palette.push_back({ dye.id, dye.rarity });
        }
        CHECK(palette.size() == 470);  // 306 eso + 12 vanilla + 19 pearl + 121 skyrim + 12 twotone

        {
            const auto snap = DyePalette::Snapshot();
            const auto find = [&snap](std::string_view a_id) -> const Dye* {
                for (const auto& d : snap) {
                    if (d.id == a_id) {
                        return &d;
                    }
                }
                return nullptr;
            };
            const auto* pearl = find("fr:abyssal-pearl");
            CHECK(pearl != nullptr);
            if (pearl) {
                CHECK(pearl->colour.mode == 2);  // iridescent
                CHECK(pearl->colour.secondSet);
                CHECK(pearl->colour.r2 == 0xC9 && pearl->colour.g2 == 0xA0 &&
                      pearl->colour.b2 == 0xD8);
                CHECK(pearl->colour.palette.glossSet);
                CHECK(pearl->rarity == "Material");
            }
            const auto* nacre = find("fr:moonlit-nacre");
            CHECK(nacre != nullptr);
            if (nacre) {
                CHECK(nacre->colour.mode == 2);  // iridescent
                CHECK(nacre->colour.secondSet);
            }
            int nacreDeclared = 0;
            for (const auto& d : snap) {
                if (d.colour.mode == 1) {
                    ++nacreDeclared;
                }
            }
            CHECK(nacreDeclared == 0);
            const auto* endOfLine = find("skyrim:sithis-black");
            CHECK(endOfLine != nullptr);
            if (endOfLine) {
                CHECK(endOfLine->colour.mode == 2);  // iridescent
                CHECK(endOfLine->colour.secondSet);
                CHECK(endOfLine->colour.palette.glossSet);
                CHECK(endOfLine->colour.palette.sheenSet);
                CHECK(endOfLine->rarity == "Rare");
            }
            // Flake on top of a ramp, which pearl.json never combines: the
            // Wabbajack is the loudest thing in the pack on purpose.
            const auto* mad = find("skyrim:wabbajack-violet");
            CHECK(mad != nullptr);
            if (mad) {
                CHECK(mad->colour.mode == 2);
                CHECK(mad->colour.secondSet);
                CHECK(mad->colour.flake == 255);
            }

            // The all-flake dye: no ramp at all, sparkle alone. Proves the third
            // family is independent of the other two.
            const auto* star = find("fr:starlight");
            CHECK(star != nullptr);
            if (star) {
                CHECK(star->colour.mode == 0);
                CHECK(!star->colour.secondSet);
                CHECK(star->colour.flake == 255);
                CHECK(star->colour.palette.sheenSet);
            }
            const auto* gold = find("fr:burnished-gold");
            CHECK(gold != nullptr);
            if (gold) {
                CHECK(gold->colour.mode == 0);
                CHECK(!gold->colour.secondSet);
                CHECK(gold->colour.palette.sheenSet);
                CHECK(gold->colour.palette.glossSet && gold->colour.palette.gloss == 210);
            }
        }

        {   // A brand new character: level 1, every skill at 25, which is the
            // highest base a race can hand out, and no deeds
            DyeUnlockSet set;
            const auto   res = Promote(palette, checked.rules,
                                       World(1, 25, 0), set);
            CHECK(res.gained.size() >= 60);
            CHECK(res.gained.size() <= 90);
            if (res.gained.size() < 60 || res.gained.size() > 90) {
                std::printf("     level 1 gained %zu, expected 60 to 90\n",
                            res.gained.size());
            }
            CHECK(res.unmatchedRarities.empty());
            for (const auto& [rarity, n] : res.unmatchedRarities) {
                std::printf("FAIL shipped: rarity \"%s\" has no tier, %zu "
                            "colour(s) free\n", rarity.c_str(), n);
                ++g_failures;
            }
            CHECK(res.unmatchedDyeRules.empty());
            for (const auto& key : res.unmatchedDyeRules) {
                std::printf("FAIL shipped: override \"%s\" names no dye\n",
                            key.c_str());
                ++g_failures;
            }
        }

        {   // And the other end, which is the claim that was false until the
            DyeUnlockSet neverDyed;
            const auto   res = Promote(palette, checked.rules,
                                       World(100, 100, 0), neverDyed);
            CHECK(res.gained.size() < palette.size());   // the deed is real

            DyeUnlockSet earned;
            const auto   res2 = Promote(palette, checked.rules,
                                        World(100, 100, 100), earned);
            CHECK(res2.gained.size() > res.gained.size());
            const auto loreLocked = checked.rules.DyeKeys().size();
            CHECK(res2.gained.size() + loreLocked >= palette.size());
            if (res2.gained.size() + loreLocked < palette.size()) {
                std::printf("     maxed gained %zu of %zu, so something in the "
                            "shipped table cannot be earned at all\n",
                            res2.gained.size(), palette.size());
                for (const auto& dye : palette) {
                    if (!earned.Has(dye.id)) {
                        std::printf("     unreachable: %s [%s]\n",
                                    dye.id.c_str(), dye.rarity.c_str());
                    }
                }
            }
        }
    }

    {  // ---- the economy switch gates the tick and the cards ---
        CHECK(TickIntervalFor(/*unlocksOn*/ true, 30) == 30);
        CHECK(TickIntervalFor(true, 0) == 0);       // parked by the INI
        CHECK(TickIntervalFor(true, 1) == 5);       // floored: a hand-edited 1
        CHECK(TickIntervalFor(true, 9999) == 600);  // clamped
        CHECK(TickIntervalFor(false, 30) == 0);     // the economy is off: parked
        CHECK(AnnouncesCards(true, true));
        CHECK(!AnnouncesCards(false, true));   // off: nothing is "unlocked"
        CHECK(!AnnouncesCards(true, false));   // the cards' own switch
        CHECK(!AnnouncesCards(false, false));
    }

    {  // ---- a poke runs one pass soon, never before the baseline ------------
        constexpr double kGap = 5.0;
        CHECK(PokeActionFor(/*now*/ 10.0, /*due*/ 0.0, /*lastRun*/ 0.0, true, kGap) ==
              PokeAction::kWait);  // nothing pending
        CHECK(PokeActionFor(10.0, 11.0, 0.0, true, kGap) == PokeAction::kWait);  // not due
        CHECK(PokeActionFor(11.0, 11.0, 0.0, true, kGap) == PokeAction::kRun);   // due, clear
        CHECK(PokeActionFor(11.0, 11.0, 8.0, true, kGap) == PokeAction::kWait);  // gap: 3 s ago
        CHECK(PokeActionFor(13.0, 11.0, 8.0, true, kGap) == PokeAction::kRun);   // gap passed
        CHECK(PokeActionFor(11.0, 11.0, 0.0, false, kGap) == PokeAction::kDrop);  // no baseline
        CHECK(PokeActionFor(10.0, 11.0, 0.0, false, kGap) == PokeAction::kDrop);  // dropped early
    }

    if (g_failures == 0) {
        std::printf("DyePromotionTests: all passed\n");
        return 0;
    }
    std::printf("DyePromotionTests: %d failure(s)\n", g_failures);
    return 1;
}
