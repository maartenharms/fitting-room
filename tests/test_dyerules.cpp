#include "BuildChannel.h"
#include "DyeRules.h"

#include <json/json.h>

#include <process.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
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

namespace fs = std::filesystem;

static bool Holds(const std::vector<std::string>& a_list, std::string_view a_key) {
    return std::ranges::any_of(
        a_list, [a_key](const std::string& a_entry) { return a_entry == a_key; });
}

namespace {
    fs::path SandboxParent(std::error_code& a_ec) {
        return fs::temp_directory_path(a_ec) /
               ("FittingRoomDyeRulesTests-" + std::to_string(_getpid()));
    }

    class Sandbox {
    public:
        explicit Sandbox(const char* a_name, bool a_makeUnlocks = true) {
            std::error_code ec;
            previous_ = fs::current_path(ec);
            ok_       = !ec;
            root_ = SandboxParent(ec) / a_name;
            ok_   = ok_ && !ec;
            fs::remove_all(root_, ec);
            ok_ = ok_ && !ec;
            fs::create_directories(a_makeUnlocks ? Unlocks() : Unlocks().parent_path(),
                                   ec);
            ok_ = ok_ && !ec;
            fs::current_path(root_, ec);
            ok_ = ok_ && !ec;
        }
        ~Sandbox() {
            std::error_code ec;
            fs::current_path(previous_, ec);
            fs::remove_all(root_, ec);
        }
        Sandbox(const Sandbox&)            = delete;
        Sandbox& operator=(const Sandbox&) = delete;

        [[nodiscard]] bool Ok() const { return ok_; }

        [[nodiscard]] fs::path Root() const { return root_; }
        [[nodiscard]] fs::path Unlocks() const {
            return root_ / OS::BuildChannel::DataPath("Unlocks");
        }
        void Write(const char* a_name, const std::string& a_body) const {
            std::ofstream out(Unlocks() / a_name);
            out << a_body;
        }

    private:
        fs::path root_;
        fs::path previous_;
        bool     ok_{ false };
    };

    bool MakeJunction(const fs::path& a_link, const fs::path& a_target) {
        const auto cmd = std::string("cmd /c mklink /J \"") + a_link.string() +
                         "\" \"" + a_target.string() + "\" >nul 2>&1";
        static_cast<void>(std::system(cmd.c_str()));
        std::error_code ec;
        return fs::exists(fs::symlink_status(a_link, ec)) && !ec;
    }

    const char* const kTiers =
        R"("tiers":{"Common":[{"type":"always"}],)"
        R"("Uncommon":[{"type":"level","min":20}]})";
    const char* const kDyes =
        R"("dyes":{"eso:master-gold":[{"type":"level","min":50}]})";

    constexpr std::size_t kHeaderLines = 44;
    constexpr std::size_t kHeaderBare  = 6;

    std::string Header(std::size_t a_lines, std::size_t a_bare) {
        std::string out;
        const auto  every = a_bare > 0 ? a_lines / a_bare : a_lines + 1;
        std::size_t bare  = 0;
        for (std::size_t i = 0; i < a_lines; ++i) {
            const bool blank = bare < a_bare && i > 0 && i % every == 0;
            out += blank ? "//\n" : "// header line\n";
            bare += blank ? 1 : 0;
        }
        return out;
    }

    bool GoldIsFree() {
        const auto checked = DyeRules::SnapshotChecked();
        return AllSatisfied(checked.rules.For("eso:master-gold", "Common"),
                            DyeWorldState{});
    }
}  // namespace

int main() {
    {  // resolution order: the dye's own entry beats its tier, and a dye with
       // neither is free. That last fallback is what keeps vanilla.json, which
       // carries no rarity at all, working exactly as it did.
        Json::Value root;
        Json::Value common(Json::arrayValue);
        Json::Value always;
        always["type"] = "always";
        common.append(always);
        root["tiers"]["Common"] = common;

        Json::Value rare(Json::arrayValue);
        Json::Value lvl35;
        lvl35["type"] = "level";
        lvl35["min"]  = 35;
        rare.append(lvl35);
        root["tiers"]["Rare"] = rare;

        Json::Value override_(Json::arrayValue);
        Json::Value wolfQuest;
        wolfQuest["type"]   = "quest";
        wolfQuest["plugin"] = "Skyrim.esm";
        wolfQuest["formId"] = "0002A12F";
        override_.append(wolfQuest);
        root["dyes"]["eso:wolfs-fur-brown"] = override_;

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);   // no rejects

        // an override wins over the tier
        const auto wolf = rules.For("eso:wolfs-fur-brown", "Common");
        CHECK(wolf.size() == 1);
        CHECK(wolf[0].kind == DyeCondKind::kQuest);

        // no override: the tier applies
        const auto voidPitch = rules.For("eso:void-pitch", "Rare");
        CHECK(voidPitch.size() == 1);
        CHECK(voidPitch[0].kind == DyeCondKind::kLevel);
        CHECK(voidPitch[0].min == 35u);

        // a rarity with no tier entry, and no rarity at all, are both free
        CHECK(rules.For("eso:x", "Iridescent").empty());
        CHECK(rules.For("vanilla:ebony", "").empty());
    }

    {  // every quest a rule mentions, so the bridge queries those and only
       // those rather than walking every quest in the load order
        Json::Value root;
        Json::Value arr(Json::arrayValue);
        Json::Value q1;
        q1["type"]   = "quest";
        q1["plugin"] = "Skyrim.esm";
        q1["formId"] = "0002A12F";
        arr.append(q1);
        root["dyes"]["eso:a"] = arr;

        Json::Value arr2(Json::arrayValue);
        Json::Value q2;
        q2["type"]   = "quest";
        q2["plugin"] = "Dawnguard.esm";
        q2["formId"] = "00004EE4";
        arr2.append(q2);
        arr2.append(q1);            // the same quest twice, deduped
        root["tiers"]["Rare"] = arr2;

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);
        const auto refs = rules.QuestRefs();
        CHECK(refs.size() == 2);
        CHECK(refs.contains(QuestRef{ "Skyrim.esm", 0x0002A12F }));
        CHECK(refs.contains(QuestRef{ "Dawnguard.esm", 0x00004EE4 }));
    }

    {  // a bad rule is counted and locks its dye; the rest of the file still
       // loads, because one typo should not cost the other colours their rules
        Json::Value root;
        Json::Value ok(Json::arrayValue);
        Json::Value lvl;
        lvl["type"] = "level";
        lvl["min"]  = 10;
        ok.append(lvl);

        Json::Value broken(Json::arrayValue);
        Json::Value nope;
        nope["type"] = "horoscope";
        broken.append(nope);

        root["dyes"]["eso:good"] = ok;
        root["dyes"]["eso:bad"]  = broken;

        DyeRuleSet rules;
        const auto merged = rules.MergeFromJson(root);
        CHECK(merged.rejected == 1);
        CHECK(merged.SawSection());  // it did contribute, one rule was just bad
        CHECK(rules.For("eso:good", "").size() == 1);

        // A rejected rule becomes kNever, so its dye locks
        const auto bad = rules.For("eso:bad", "");
        CHECK(bad.size() == 1);
        CHECK(bad[0].kind == DyeCondKind::kNever);
        CHECK(!AllSatisfied(bad, DyeWorldState{}));

        // A rejected rule beats its tier too. Falling back to the tier would
        // quietly hand the dye whatever the tier allows.
        Json::Value tierRoot;
        Json::Value freeTier(Json::arrayValue);
        Json::Value always;
        always["type"] = "always";
        freeTier.append(always);
        tierRoot["tiers"]["Common"] = freeTier;
        CHECK(rules.MergeFromJson(tierRoot).rejected == 0);
        CHECK(rules.For("eso:bad", "Common")[0].kind == DyeCondKind::kNever);
    }

    {  // A later file wins a key, including with a broken rule. The header
        Json::Value first;
        Json::Value good(Json::arrayValue);
        Json::Value lvl;
        lvl["type"] = "level";
        lvl["min"]  = 10;
        good.append(lvl);
        first["tiers"]["Rare"] = good;

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(first).rejected == 0);
        CHECK(rules.For("eso:x", "Rare").size() == 1);
        CHECK(rules.For("eso:x", "Rare")[0].kind == DyeCondKind::kLevel);

        Json::Value second;
        Json::Value broken(Json::arrayValue);
        Json::Value nope;
        nope["type"] = "horoscope";
        broken.append(nope);
        second["tiers"]["Rare"] = broken;

        const auto merged = rules.MergeFromJson(second);
        CHECK(merged.rejected == 1);
        CHECK(merged.rejectedKeys.size() == 1);
        CHECK(merged.rejectedKeys[0] == "Rare");   // names it, does not just count it
        CHECK(rules.For("eso:x", "Rare").size() == 1);
        CHECK(rules.For("eso:x", "Rare")[0].kind == DyeCondKind::kNever);
    }

    {  // an explicitly empty override beats a restrictive tier. Task 1 pins
        Json::Value root;
        Json::Value strict(Json::arrayValue);
        Json::Value lvl;
        lvl["type"] = "level";
        lvl["min"]  = 50;
        strict.append(lvl);
        root["tiers"]["Rare"]        = strict;
        root["dyes"]["eso:freebie"]  = Json::Value(Json::arrayValue);

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);
        CHECK(rules.For("eso:freebie", "Rare").empty());          // free
        CHECK(rules.For("eso:other", "Rare").size() == 1);        // still gated

        DyeWorldState lowLevel;
        lowLevel.level = 1;
        CHECK(AllSatisfied(rules.For("eso:freebie", "Rare"), lowLevel));
        CHECK(!AllSatisfied(rules.For("eso:other", "Rare"), lowLevel));
    }

    {  // Covers is not !For().empty(), and nothing in this file pinned that.
        Json::Value root;
        root["dyes"]["eso:freebie"] = Json::Value(Json::arrayValue);
        root["tiers"]["Rare"]       = Json::Value(Json::arrayValue);

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);

        // an explicit [] on a dye: authored, and free
        CHECK(rules.Covers("eso:freebie", "Iridescent"));
        CHECK(rules.For("eso:freebie", "Iridescent").empty());

        CHECK(rules.Covers("eso:anything", "Rare"));
        CHECK(rules.For("eso:anything", "Rare").empty());

        // the negative half, which is the only one an emptiness check got right
        CHECK(!rules.Covers("eso:anything", "Iridescent"));
        CHECK(!rules.Covers("eso:anything", ""));

        CHECK(rules.Covers("eso:freebie", ""));
    }

    {  // DyeKeys names every per-dye key, so promotion can check them against
        Json::Value root;
        root["dyes"]["eso:b"] = Json::Value(Json::arrayValue);
        root["dyes"]["eso:a"] = Json::Value(Json::arrayValue);
        root["tiers"]["Rare"] = Json::Value(Json::arrayValue);  // Not a dye key

        DyeRuleSet rules;
        CHECK(rules.MergeFromJson(root).rejected == 0);
        const auto keys = rules.DyeKeys();
        CHECK(keys.size() == 2);
        CHECK(Holds(keys, "eso:a"));
        CHECK(Holds(keys, "eso:b"));
        CHECK(!keys.empty() && keys[0] == "eso:a");  // sorted: a stable report

        Json::Value broken;
        Json::Value nope;
        nope["type"] = "horoscope";
        Json::Value arr(Json::arrayValue);
        arr.append(nope);
        broken["dyes"]["eso:bad"] = arr;
        CHECK(rules.MergeFromJson(broken).rejected == 1);
        CHECK(rules.DyeKeys().size() == 3);
        CHECK(Holds(rules.DyeKeys(), "eso:bad"));
    }

    {  // rejects accumulate across both sections in one merge
        Json::Value root;
        Json::Value broken(Json::arrayValue);
        Json::Value nope;
        nope["type"] = "horoscope";
        broken.append(nope);
        root["tiers"]["Rare"]     = broken;
        root["dyes"]["eso:bad"]   = broken;

        DyeRuleSet rules;
        const auto merged = rules.MergeFromJson(root);
        CHECK(merged.rejected == 2);
        CHECK(merged.rejectedKeys.size() == 2);
        CHECK(merged.SawSection());

        CHECK(Holds(merged.rejectedKeys, "Rare"));
        CHECK(Holds(merged.rejectedKeys, "eso:bad"));
    }

    {  // A file that parses and contributes nothing is the dangerous shape,
       // because it looks exactly like success and leaves every dye free. Load
       // turns each of these into a file failure so promotion freezes.
        using Section = DyeRuleSet::MergeResult::Section;
        DyeRuleSet rules;

        // root is a JSON array: someone wrapped the object
        const auto notObject = rules.MergeFromJson(Json::Value(Json::arrayValue));
        CHECK(notObject.rejected == 0);
        CHECK(!notObject.SawSection());
        CHECK(notObject.tiersState == Section::kAbsent);
        CHECK(notObject.dyesState == Section::kAbsent);

        // root is a string
        CHECK(!rules.MergeFromJson(Json::Value("nope")).SawSection());

        // an object with neither section
        CHECK(!rules.MergeFromJson(Json::Value(Json::objectValue)).SawSection());

        // an object whose section key is MISSPELLED, with nothing else in it
        Json::Value typo;
        typo["dye"]["eso:x"] = Json::Value(Json::arrayValue);
        const auto typoRes   = rules.MergeFromJson(typo);
        CHECK(!typoRes.SawSection());
        CHECK(typoRes.unknownKeys.size() == 1);
        CHECK(Holds(typoRes.unknownKeys, "dye"));

        Json::Value tiersOnly;
        tiersOnly["tiers"]["Common"] = Json::Value(Json::arrayValue);
        const auto tiersOnlyRes      = rules.MergeFromJson(tiersOnly);
        CHECK(tiersOnlyRes.SawSection());
        CHECK(tiersOnlyRes.tiersState == Section::kObject);
        CHECK(tiersOnlyRes.dyesState == Section::kAbsent);
        CHECK(tiersOnlyRes.unknownKeys.empty());

        Json::Value wrongType;
        wrongType["tiers"]["Common"] = Json::Value(Json::arrayValue);
        wrongType["dyes"]            = "oops";
        const auto wrongTypeRes      = rules.MergeFromJson(wrongType);
        CHECK(wrongTypeRes.SawSection());   // the healthy sibling: not a pass
        CHECK(wrongTypeRes.dyesState == Section::kWrongType);
        CHECK(wrongTypeRes.tiersState == Section::kObject);

        Json::Value wrongTierType;
        wrongTierType["tiers"]         = 7;
        wrongTierType["dyes"]["eso:x"] = Json::Value(Json::arrayValue);
        const auto wrongTierRes        = rules.MergeFromJson(wrongTierType);
        CHECK(wrongTierRes.SawSection());
        CHECK(wrongTierRes.tiersState == Section::kWrongType);
        CHECK(wrongTierRes.dyesState == Section::kObject);

        Json::Value nullSection;
        nullSection["tiers"]["Common"] = Json::Value(Json::arrayValue);
        nullSection["dyes"]           = Json::Value(Json::nullValue);
        const auto nullRes            = rules.MergeFromJson(nullSection);
        CHECK(nullRes.SawSection());
        CHECK(nullRes.dyesState == Section::kWrongType);

        // both sections wrong: reported once, by both states
        Json::Value bothWrong;
        bothWrong["tiers"]    = 7;
        bothWrong["dyes"]     = "oops";
        const auto bothRes    = rules.MergeFromJson(bothWrong);
        CHECK(!bothRes.SawSection());
        CHECK(bothRes.tiersState == Section::kWrongType);
        CHECK(bothRes.dyesState == Section::kWrongType);

        Json::Value emptySection;
        emptySection["dyes"]   = Json::Value(Json::objectValue);
        const auto emptyRes    = rules.MergeFromJson(emptySection);
        CHECK(emptyRes.SawSection());
        CHECK(emptyRes.dyesState == Section::kObject);

        CHECK(rules.For("eso:anything", "Rare").empty());
    }

    {  // The positive control, and every assertion below is only worth
        const Sandbox box("valid");
        CHECK(box.Ok());   // a sandbox that did not stand proves nothing
        box.Write("eso.json", std::string("{") + kTiers + "," + kDyes + "}");
        const auto report = DyeRules::Load();
        CHECK(report.filesScanned == 1);
        CHECK(report.filesFailed == 0);
        CHECK(DyeRules::Healthy());
        CHECK(!GoldIsFree());

        // The pair, under one lock. Two acquisitions can straddle a Load.
        const auto checked = DyeRules::SnapshotChecked();
        CHECK(checked.healthy);
        CHECK(checked.rules.DyeCount() == 1);
        CHECK(checked.rules.TierCount() == 2);
    }

    {  // Plan task 8, manual step 14, pinned. Rename "dyes" to "dye". Valid
        const Sandbox box("misspelled-section");
        CHECK(box.Ok());
        box.Write("eso.json",
                  std::string("{") + kTiers +
                      R"(,"dye":{"eso:master-gold":[{"type":"level","min":50}]}})");
        const auto report = DyeRules::Load();
        CHECK(report.filesScanned == 1);
        CHECK(report.filesFailed == 1);
        CHECK(!DyeRules::Healthy());
        CHECK(GoldIsFree());
    }

    {  // a wrong type on one section, with the other healthy. The healthy
        const Sandbox box("wrong-typed-section");
        CHECK(box.Ok());
        box.Write("eso.json", std::string("{") + kTiers + R"(,"dyes":"oops"})");
        const auto report = DyeRules::Load();
        CHECK(report.filesScanned == 1);
        CHECK(report.filesFailed == 1);
        CHECK(!DyeRules::Healthy());
    }

    {  // An entry named like a rules file that is not one. An archive that
        const Sandbox   box("json-is-a-folder");
        CHECK(box.Ok());
        std::error_code ec;
        fs::create_directories(box.Unlocks() / "eso.json", ec);
        const auto report = DyeRules::Load();
        CHECK(report.filesFailed == 1);
        CHECK(!DyeRules::Healthy());
    }

    {  // A dangling link named like a rules file. is_regular_file cannot
        const Sandbox   box("dangling-json");
        CHECK(box.Ok());
        std::error_code ec;
        fs::create_directories(box.Root() / "gone", ec);
        const bool made =
            MakeJunction(box.Unlocks() / "eso.json", box.Root() / "gone");
        CHECK(made);   // a case that could not be set up has proved nothing
        fs::remove_all(box.Root() / "gone", ec);
        if (made) {
            const auto report = DyeRules::Load();
            CHECK(report.filesFailed == 1);
            CHECK(!DyeRules::Healthy());
            fs::remove(box.Unlocks() / "eso.json", ec);
        }
    }

    {  // And the policy that goes with it, stated so it is a decision rather
        const Sandbox   box("stray-entries");
        CHECK(box.Ok());
        std::error_code ec;
        box.Write("eso.json", std::string("{") + kTiers + "," + kDyes + "}");
        box.Write("meta.ini", "[General]\n");
        fs::create_directories(box.Unlocks() / "backup", ec);
        fs::create_directories(box.Root() / "gone", ec);
        const bool made =
            MakeJunction(box.Unlocks() / "readme.txt", box.Root() / "gone");
        CHECK(made);
        fs::remove_all(box.Root() / "gone", ec);
        if (made) {
            const auto report = DyeRules::Load();
            CHECK(report.filesScanned == 1);
            CHECK(report.filesFailed == 0);
            CHECK(DyeRules::Healthy());
            CHECK(!GoldIsFree());
            fs::remove(box.Unlocks() / "readme.txt", ec);
        }
    }

    {  // No rules at all is not an error, and must not become one. An absent
        const Sandbox box("no-unlocks-dir", false);
        CHECK(box.Ok());
        const auto    report = DyeRules::Load();
        CHECK(report.filesScanned == 0);
        CHECK(report.filesFailed == 0);
        CHECK(DyeRules::Healthy());
    }

    {  // A dangling link on unlocks itself is a broken install, not an
        const Sandbox   box("dangling-unlocks", false);
        CHECK(box.Ok());
        std::error_code ec;
        fs::create_directories(box.Root() / "real_unlocks", ec);
        {
            std::ofstream out(box.Root() / "real_unlocks" / "eso.json");
            out << "{" << kTiers << "," << kDyes << "}";
        }
        const bool made = MakeJunction(box.Unlocks(), box.Root() / "real_unlocks");
        CHECK(made);
        if (made) {
            const auto live = DyeRules::Load();
            CHECK(live.filesScanned == 1);
            CHECK(live.filesFailed == 0);
            CHECK(!GoldIsFree());

            fs::remove_all(box.Root() / "real_unlocks", ec);
            const auto dangling = DyeRules::Load();
            CHECK(dangling.filesScanned == 0);
            CHECK(dangling.filesFailed == 1);
            CHECK(!DyeRules::Healthy());
            fs::remove(box.Unlocks(), ec);
        }
    }

    {  // an extra "}" closes the root early: the rest of the file is trailing
       // text the parser silently discards, so "dyes" is simply gone
        const Sandbox box("extra-brace");
        CHECK(box.Ok());
        box.Write("eso.json", std::string("{") + kTiers + "}," + kDyes + "}");
        const auto report = DyeRules::Load();
        CHECK(report.filesScanned == 1);
        CHECK(report.filesFailed == 1);
        CHECK(!DyeRules::Healthy());
    }

    {  // two concatenated objects: only the first ever becomes JSON
        const Sandbox box("concatenated-objects");
        CHECK(box.Ok());
        box.Write("eso.json", std::string("{") + kTiers + "}{" + kDyes + "}");
        const auto report = DyeRules::Load();
        CHECK(report.filesScanned == 1);
        CHECK(report.filesFailed == 1);
        CHECK(!DyeRules::Healthy());
    }

    {  // a duplicated "dyes": the last one wins and the first block's entries
       // are dropped, which is how master-gold loses its override
        const Sandbox box("duplicate-dyes");
        CHECK(box.Ok());
        box.Write("eso.json",
                  std::string("{") + kTiers + "," + kDyes +
                      R"(,"dyes":{"eso:other":[{"type":"always"}]}})");
        const auto report = DyeRules::Load();
        CHECK(report.filesScanned == 1);
        CHECK(report.filesFailed == 1);
        CHECK(!DyeRules::Healthy());
    }

    {  // A duplicated "tiers", which is the one that actually ships. The tier
        const Sandbox box("duplicate-tiers");
        CHECK(box.Ok());
        box.Write("eso.json",
                  std::string("{") + kTiers + R"(,"tiers":{},)" + kDyes + "}");
        const auto report = DyeRules::Load();
        CHECK(report.filesScanned == 1);
        CHECK(report.filesFailed == 1);
        CHECK(!DyeRules::Healthy());
    }

    {  // And the controls, which are the half that keeps the fix honest. A
        struct Clean {
            const char* name;
            std::string body;
        };
        const std::string t = kTiers;
        const std::string d = kDyes;
        const Clean       cases[] = {
            { "tiers-only", "{" + t + "}" },
            { "dyes-only", "{" + d + "}" },
            { "trailing-newline", "{" + t + "," + d + "}\n" },
            { "trailing-crlf-spaces", "{" + t + "," + d + "}\r\n   \r\n" },
            { "utf8-bom", "\xEF\xBB\xBF{" + t + "," + d + "}" },
            { "trailing-comma",
              R"({"tiers":{"Common":[{"type":"always"}],)"
              R"("Uncommon":[{"type":"level","min":20}],},)" + d + "}" },
            { "leading-line-comment", "// notes\n{" + t + "," + d + "}" },
            { "leading-line-comment-block",
              Header(kHeaderLines, kHeaderBare) + "{" + t + "," + d + "}" },
            { "inner-line-comment", "{" + t + ",\n// overrides\n" + d + "}" },
            { "inner-block-comment", "{" + t + ",\n/* overrides */\n" + d + "}" },
            { "trailing-line-comment", "{" + t + "," + d + "}\n// end\n" },
            { "trailing-block-comment", "{" + t + "," + d + "}\n/* end */\n" },
        };
        {
            const auto& body = cases[7].body;   // "leading-line-comment-block"
            CHECK(std::string_view(cases[7].name) == "leading-line-comment-block");
            const auto  run  = body.substr(0, body.find('{'));
            CHECK(static_cast<std::size_t>(std::ranges::count(run, '\n')) ==
                  kHeaderLines);
            std::size_t bare = 0, at = 0;
            while ((at = run.find("//\n", at)) != std::string::npos) {
                ++bare;
                at += 3;
            }
            CHECK(bare == kHeaderBare);
            CHECK(kHeaderLines >= 30 && kHeaderBare >= 4);
        }
        for (const auto& c : cases) {
            const Sandbox box(c.name);
            CHECK(box.Ok());
            box.Write("eso.json", c.body);
            const auto report = DyeRules::Load();
            if (report.filesFailed != 0) {
                std::printf("FAIL clean shape rejected: %s\n", c.name);
                ++g_failures;
                for (const auto& why : report.failures) {
                    std::printf("     %s\n", why.c_str());
                }
            }
            CHECK(report.filesScanned == 1);
            CHECK(DyeRules::Healthy());
        }
    }

    {  // A present but empty section is not a failure, and must not become
        const Sandbox box("empty-sections");
        CHECK(box.Ok());
        box.Write("eso.json", R"({"tiers":{},"dyes":{}})");
        const auto report = DyeRules::Load();
        CHECK(report.filesScanned == 1);
        CHECK(report.filesFailed == 0);
        CHECK(DyeRules::Healthy());
        CHECK(report.notes.size() == 2);
        CHECK(Holds(report.notes,
                    "eso.json: \"tiers\" is present and empty, no tier rules "
                    "from this file"));
        CHECK(Holds(report.notes,
                    "eso.json: \"dyes\" is present and empty, no dye rules "
                    "from this file"));
        CHECK(GoldIsFree());
    }

    {  // An empty rule is free and was reported nowhere. The empty section
        const Sandbox box("empty-rules");
        CHECK(box.Ok());
        box.Write(
            "eso.json",
            R"({"tiers":{"Common":[],"Uncommon":[{"type":"level","min":20}]},)"
            R"("dyes":{"eso:master-gold":[]}})");
        const auto report = DyeRules::Load();
        CHECK(report.filesScanned == 1);
        CHECK(report.filesFailed == 0);
        CHECK(DyeRules::Healthy());
        CHECK(report.notes.size() == 2);
        CHECK(Holds(report.notes,
                    "eso.json: tier \"Common\" is present and empty, so "
                    "nothing gates it"));
        CHECK(Holds(report.notes,
                    "eso.json: dye \"eso:master-gold\" is present and empty, "
                    "so nothing gates it"));
        CHECK(GoldIsFree());
    }

    {  // a healthy file says nothing. A note on every ordinary load would be
       // noise, and noise is how a real warning stops being read.
        const Sandbox box("no-notes-when-healthy");
        CHECK(box.Ok());
        box.Write("eso.json", std::string("{") + kTiers + "," + kDyes + "}");
        const auto report = DyeRules::Load();
        CHECK(report.filesFailed == 0);
        CHECK(report.notes.empty());
    }

    {  // a failed file gets its failure and no note. The empty-section note is
        const Sandbox box("no-notes-when-failed");
        CHECK(box.Ok());
        box.Write("eso.json", std::string("{") + kTiers + R"(,"dyes":"oops"})");
        const auto report = DyeRules::Load();
        CHECK(report.filesFailed == 1);
        CHECK(report.notes.empty());
    }

    {   // The parent of every sandbox, which each case's own destructor never
        // touched. It was left in %temp% forever, one directory per run.
        std::error_code ec;
        const auto      parent = SandboxParent(ec);
        if (!ec) {
            fs::remove_all(parent, ec);
            CHECK(!fs::exists(parent, ec));
        }
    }

    if (g_failures == 0) {
        std::printf("DyeRulesTests: all passed\n");
        return 0;
    }
    std::printf("DyeRulesTests: %d failure(s)\n", g_failures);
    return 1;
}
