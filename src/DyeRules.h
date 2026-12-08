#pragma once

#include "DyeConditions.h"

#include <json/json.h>

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace OS {
    // What each dye requires, read from Data/FUCKs/Fitting Room/Unlocks/*.json
    class DyeRuleSet {
    public:
        struct MergeResult {
            std::size_t rejected{ 0 };
            std::vector<std::string> rejectedKeys;

            // How one of the two top level sections turned up. kWrongType is not a flavour of kAbsent, and collapsing
            // them was a real defect
            enum class Section { kAbsent, kObject, kWrongType };

            // Per section, and that is the whole point
            Section tiersState{ Section::kAbsent };
            Section dyesState{ Section::kAbsent };

            std::size_t tiersKeys{ 0 };
            std::size_t dyesKeys{ 0 };

            // Every top level key that is neither "tiers" nor "dyes", and the only thing that catches a misspelled
            // section
            std::vector<std::string> unknownKeys;

            // Keys whose rule parsed to an empty condition list, named as "tier \"Common\"" or "dye \"eso:x\"" so the
            // caller does not have to guess which section they came from
            std::vector<std::string> emptyKeys;

            // Whether either section was present and an object, so the file contributed something it could contribute
            [[nodiscard]] bool SawSection() const {
                return tiersState == Section::kObject ||
                       dyesState == Section::kObject;
            }
        };

        // Merge one file's "tiers" and "dyes" sections into this set
        [[nodiscard]] MergeResult MergeFromJson(const Json::Value& a_root);

        // The rule for one dye: its own entry, else its rarity's, else empty
        [[nodiscard]] std::vector<DyeCondition> For(std::string_view a_id,
                                                    std::string_view a_rarity) const;

        // Whether anything was authored for this dye at all: its own entry, or a tier entry for its rarity
        [[nodiscard]] bool Covers(std::string_view a_id,
                                  std::string_view a_rarity) const;

        // Every key authored in a "dyes" section, in sorted order
        [[nodiscard]] std::vector<std::string> DyeKeys() const;

        // Every quest any rule mentions. The bridge resolves these and only
        // these, rather than walking every quest in the load order.
        [[nodiscard]] std::set<QuestRef> QuestRefs() const;

        [[nodiscard]] std::set<QuestRef> LocationRefs() const;

        // Every skyrim MISC stat any rule mentions, with the "stat:" prefix already off, so the bridge dispatches
        // exactly these names and no others
        [[nodiscard]] std::set<std::string, std::less<>> StatNames() const;

        [[nodiscard]] std::size_t TierCount() const { return tiers_.size(); }
        [[nodiscard]] std::size_t DyeCount() const { return dyes_.size(); }

        void Clear();

    private:
        [[nodiscard]] const std::vector<DyeCondition>* Find(
            std::string_view a_id, std::string_view a_rarity) const;

        std::map<std::string, std::vector<DyeCondition>, std::less<>> tiers_;
        std::map<std::string, std::vector<DyeCondition>, std::less<>> dyes_;
    };

    namespace DyeRules {
        struct LoadReport {
            std::size_t filesScanned{ 0 };
            std::size_t filesFailed{ 0 };
            std::size_t rulesRejected{ 0 };
            std::vector<std::string> failures;
            std::vector<std::string> rejectedKeys;
            // Not failures, and they must never reach filesFailed
            std::vector<std::string> notes;
        };

        inline constexpr std::size_t kMaxReportedFailures = 20;

        // Scan the directory. Main thread only: kDataLoaded or a queued task.
        [[nodiscard]] LoadReport Load();

        // Consistent copy for anything off the main thread
        [[nodiscard]] DyeRuleSet SnapshotUnchecked();

        // Whether the last Load trusted what it read, meaning no file failed
        [[nodiscard]] bool Healthy();

        // A rule set and the bit that says whether to believe it, read under
        // one lock.
        struct Checked {
            DyeRuleSet rules;
            bool       healthy{ false };
        };

        // Take both at once or the pair means nothing
        [[nodiscard]] Checked SnapshotChecked();
    }  // namespace DyeRules
}  // namespace OS
