#include "DyeRules.h"

#include "BuildChannel.h"
#include "DyeStatDeed.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <utility>

namespace OS {
    namespace {
        const auto kRulesDir = BuildChannel::DataPath("Unlocks").string();
        constexpr std::uintmax_t kMaxRulesFileBytes = 256 * 1024;

        std::mutex g_lock;
        DyeRuleSet g_rules;
        bool       g_healthy = false;

        void Fail(DyeRules::LoadReport& a_report, std::string a_why) {
            ++a_report.filesFailed;
            if (a_report.failures.size() < DyeRules::kMaxReportedFailures) {
                a_report.failures.push_back(std::move(a_why));
            } else if (a_report.failures.size() == DyeRules::kMaxReportedFailures) {
                a_report.failures.emplace_back("... further failures not listed");
            }
        }

        void Note(DyeRules::LoadReport& a_report, std::string a_what) {
            if (a_report.notes.size() < DyeRules::kMaxReportedFailures) {
                a_report.notes.push_back(std::move(a_what));
            } else if (a_report.notes.size() == DyeRules::kMaxReportedFailures) {
                a_report.notes.emplace_back("... further notes not listed");
            }
        }

        std::string Lower(std::string a_s) {
            std::ranges::transform(a_s, a_s.begin(), [](unsigned char a_c) {
                return static_cast<char>(std::tolower(a_c));
            });
            return a_s;
        }

        void MergeSection(
            const Json::Value& a_section, const char* a_what,
            std::map<std::string, std::vector<DyeCondition>, std::less<>>& a_into,
            DyeRuleSet::MergeResult& a_result) {
            if (!a_section.isObject()) {
                return;
            }
            for (const auto& key : a_section.getMemberNames()) {
                std::vector<DyeCondition> conds;
                if (!ConditionsFromJson(a_section[key], conds)) {
                    ++a_result.rejected;
                    a_result.rejectedKeys.push_back(key);
                    a_into[key] = { DyeCondition{ DyeCondKind::kNever } };
                    continue;
                }
                if (conds.empty()) {
                    a_result.emptyKeys.push_back(std::string(a_what) + " \"" +
                                                 key + "\"");
                }
                a_into[key] = std::move(conds);
            }
        }
    }  // namespace

    DyeRuleSet::MergeResult DyeRuleSet::MergeFromJson(const Json::Value& a_root) {
        MergeResult result;
        if (!a_root.isObject()) {
            return result;
        }
        const auto& tiers = a_root["tiers"];
        const auto& dyes  = a_root["dyes"];
        const auto classify = [&a_root](const char*        a_key,
                                        const Json::Value& a_value) {
            if (!a_root.isMember(a_key)) {
                return MergeResult::Section::kAbsent;
            }
            return a_value.isObject() ? MergeResult::Section::kObject
                                      : MergeResult::Section::kWrongType;
        };
        result.tiersState = classify("tiers", tiers);
        result.dyesState  = classify("dyes", dyes);
        // Only meaningful where the section really is an object. size() on a
        // string or a number would answer something, and it would mean nothing.
        if (result.tiersState == MergeResult::Section::kObject) {
            result.tiersKeys = tiers.size();
        }
        if (result.dyesState == MergeResult::Section::kObject) {
            result.dyesKeys = dyes.size();
        }
        for (const auto& key : a_root.getMemberNames()) {
            if (key != "tiers" && key != "dyes") {
                result.unknownKeys.push_back(key);
            }
        }
        MergeSection(tiers, "tier", tiers_, result);
        MergeSection(dyes, "dye", dyes_, result);
        return result;
    }

    const std::vector<DyeCondition>* DyeRuleSet::Find(
        std::string_view a_id, std::string_view a_rarity) const {
        if (const auto it = dyes_.find(a_id); it != dyes_.end()) {
            return &it->second;
        }
        if (!a_rarity.empty()) {
            if (const auto it = tiers_.find(a_rarity); it != tiers_.end()) {
                return &it->second;
            }
        }
        return nullptr;
    }

    std::vector<DyeCondition> DyeRuleSet::For(std::string_view a_id,
                                              std::string_view a_rarity) const {
        const auto* found = Find(a_id, a_rarity);
        return found ? *found : std::vector<DyeCondition>{};
    }

    bool DyeRuleSet::Covers(std::string_view a_id,
                            std::string_view a_rarity) const {
        return Find(a_id, a_rarity) != nullptr;
    }

    std::vector<std::string> DyeRuleSet::DyeKeys() const {
        std::vector<std::string> keys;
        keys.reserve(dyes_.size());
        for (const auto& [id, conds] : dyes_) {
            keys.push_back(id);
        }
        return keys;   // sorted: dyes_ is a std::map, so the report is stable
    }

    namespace {
        template <typename Pick>
        void CollectRefs(const std::map<std::string, std::vector<DyeCondition>,
                                        std::less<>>& a_map,
                         DyeCondKind a_kind, Pick a_pick,
                         std::set<QuestRef>& a_refs) {
            for (const auto& [name, conds] : a_map) {
                for (const auto& c : conds) {
                    if (c.kind == a_kind) {
                        a_refs.insert(a_pick(c));
                    }
                }
            }
        }
    }  // namespace

    std::set<QuestRef> DyeRuleSet::QuestRefs() const {
        std::set<QuestRef> refs;
        const auto pick = [](const DyeCondition& a_c) { return a_c.quest; };
        CollectRefs(tiers_, DyeCondKind::kQuest, pick, refs);
        CollectRefs(dyes_, DyeCondKind::kQuest, pick, refs);
        return refs;
    }

    std::set<QuestRef> DyeRuleSet::LocationRefs() const {
        std::set<QuestRef> refs;
        const auto pick = [](const DyeCondition& a_c) { return a_c.location; };
        CollectRefs(tiers_, DyeCondKind::kLocationCleared, pick, refs);
        CollectRefs(dyes_, DyeCondKind::kLocationCleared, pick, refs);
        return refs;
    }

    std::set<std::string, std::less<>> DyeRuleSet::StatNames() const {
        std::set<std::string, std::less<>> names;
        const auto collect =
            [&names](const std::map<std::string, std::vector<DyeCondition>,
                                    std::less<>>& a_map) {
                for (const auto& [key, conds] : a_map) {
                    for (const auto& c : conds) {
                        if (c.kind != DyeCondKind::kDeed) {
                            continue;
                        }
                        if (const auto stat = StatNameFromDeed(c.deed)) {
                            names.emplace(*stat);
                        }
                    }
                }
            };
        collect(tiers_);
        collect(dyes_);
        return names;
    }

    void DyeRuleSet::Clear() {
        tiers_.clear();
        dyes_.clear();
    }

    namespace DyeRules {
        LoadReport Load() {
            LoadReport                         report;
            std::vector<std::filesystem::path> files;

            std::error_code existsEc;
            const bool      present = std::filesystem::exists(kRulesDir, existsEc);
            if (existsEc) {
                Fail(report, std::string(kRulesDir) +
                                 ": could not be checked, " + existsEc.message());
            } else if (!present) {
                std::error_code linkEc;
                const auto      linkSt =
                    std::filesystem::symlink_status(kRulesDir, linkEc);
                if (std::filesystem::exists(linkSt)) {
                    Fail(report,
                         std::string(kRulesDir) +
                             ": the name exists but its target could not be "
                             "resolved, so the rules could not be read");
                }
            }

            std::error_code ec;
            if (!existsEc && present) {
                std::filesystem::directory_iterator       it(kRulesDir, ec);
                const std::filesystem::directory_iterator end;
                while (!ec && it != end) {
                    std::error_code entryEc;
                    const auto&     entry   = *it;
                    const bool      regular = entry.is_regular_file(entryEc);
                    const bool wantsJson =
                        Lower(entry.path().extension().string()) == ".json";
                    if (!wantsJson) {
                    } else if (entryEc) {
                        Fail(report, entry.path().filename().string() +
                                         ": could not be examined, " +
                                         entryEc.message());
                    } else if (!regular) {
                        Fail(report, entry.path().filename().string() +
                                         ": named like a rules file but is not "
                                         "a regular file");
                    } else {
                        files.push_back(entry.path());
                    }
                    it.increment(ec);
                }
                if (ec) {
                    Fail(report, std::string(kRulesDir) + ": scan failed, " +
                                     ec.message());
                }
            }
            std::sort(files.begin(), files.end());

            DyeRuleSet loaded;
            for (const auto& path : files) {
                ++report.filesScanned;
                const auto name = path.filename().string();

                std::error_code sizeEc;
                const auto      size = std::filesystem::file_size(path, sizeEc);
                if (sizeEc) {
                    Fail(report, name + ": could not be measured, " + sizeEc.message());
                    continue;
                }
                if (size > kMaxRulesFileBytes) {
                    Fail(report, name + ": " + std::to_string(size) +
                                     " bytes, over the " +
                                     std::to_string(kMaxRulesFileBytes) +
                                     " byte cap");
                    continue;
                }

                std::ifstream in(path);
                if (!in) {
                    Fail(report, name + ": could not be opened");
                    continue;
                }

                Json::Value             root;
                Json::CharReaderBuilder rb;
                std::string             errs;
                rb["failIfExtra"]   = true;
                rb["rejectDupKeys"] = true;
                try {
                    if (!Json::parseFromStream(rb, in, &root, &errs)) {
                        Fail(report, name + ": " + errs);
                        continue;
                    }
                } catch (const std::exception& e) {
                    Fail(report, name + ": " + e.what());
                    continue;
                }
                const auto merged = loaded.MergeFromJson(root);
                report.rulesRejected += merged.rejected;
                report.rejectedKeys.insert(report.rejectedKeys.end(),
                                           merged.rejectedKeys.begin(),
                                           merged.rejectedKeys.end());

                using Section = DyeRuleSet::MergeResult::Section;
                if (merged.tiersState == Section::kWrongType ||
                    merged.dyesState == Section::kWrongType) {
                    const char* which =
                        merged.tiersState != Section::kWrongType
                            ? "\"dyes\" is present but not an object"
                        : merged.dyesState != Section::kWrongType
                            ? "\"tiers\" is present but not an object"
                            : "\"tiers\" and \"dyes\" are present but not "
                              "objects";
                    Fail(report, name + ": " + which);
                } else if (!merged.unknownKeys.empty()) {
                    std::string why = name + ": unknown top level key \"" +
                                      merged.unknownKeys.front() + "\"";
                    if (merged.unknownKeys.size() > 1) {
                        why += " and " +
                               std::to_string(merged.unknownKeys.size() - 1) +
                               " more";
                    }
                    why += ", only \"tiers\" and \"dyes\" are read";
                    Fail(report, std::move(why));
                } else if (!merged.SawSection()) {
                    // The oldest route: no usable section at all. A root that
                    // is a JSON array or a string, or an empty object.
                    Fail(report, name + ": parsed, but has no tiers or dyes object");
                } else {
                    if (merged.tiersState == Section::kObject &&
                        merged.tiersKeys == 0) {
                        Note(report, name +
                                         ": \"tiers\" is present and empty, no "
                                         "tier rules from this file");
                    }
                    if (merged.dyesState == Section::kObject &&
                        merged.dyesKeys == 0) {
                        Note(report, name +
                                         ": \"dyes\" is present and empty, no "
                                         "dye rules from this file");
                    }
                    for (const auto& key : merged.emptyKeys) {
                        Note(report, name + ": " + key +
                                         " is present and empty, so nothing "
                                         "gates it");
                    }
                }
            }

            {
                std::scoped_lock l(g_lock);
                g_rules   = std::move(loaded);
                g_healthy = report.filesFailed == 0;
            }
            return report;
        }

        DyeRuleSet SnapshotUnchecked() {
            std::scoped_lock l(g_lock);
            return g_rules;
        }

        bool Healthy() {
            std::scoped_lock l(g_lock);
            return g_healthy;
        }

        Checked SnapshotChecked() {
            std::scoped_lock l(g_lock);
            return Checked{ g_rules, g_healthy };
        }
    }  // namespace DyeRules
}  // namespace OS
