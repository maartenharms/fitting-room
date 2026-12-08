#include "AdvancedCondition.h"

#include "AdvancedConditionParse.h"

#include <unordered_map>

namespace OS::AdvancedCondition {
    namespace {
        // ---- hazard 2: sanity-check the table-index assumption once --------

        bool g_sanityChecked = false;
        bool g_disabled      = false;

        constexpr const char* kDisabledMessage =
            "Advanced conditions are disabled: this game build's condition-function table did "
            "not match what this parser expects (see log).";

        bool AdvancedUsable() {
            if (g_sanityChecked) {
                return !g_disabled;
            }
            g_sanityChecked = true;

            auto* base = RE::SCRIPT_FUNCTION::GetFirstScriptCommand();
            auto* dist = RE::SCRIPT_FUNCTION::LocateScriptCommand("GetDistance");
            const std::ptrdiff_t index = (base && dist) ? (dist - base) : -1;
            if (index != 1) {
                g_disabled = true;
                spdlog::error(
                    "AdvancedCondition: GetDistance is at table index {}, not 1, so FunctionIDs don't map to the "
                    "table on this game build. Advanced conditions are off for this session",
                    index);
            }
            return !g_disabled;
        }

        struct CacheKey {
            std::string ruleId;
            std::size_t clauseIndex{ 0 };
            std::string text;

            friend bool operator==(const CacheKey&, const CacheKey&) = default;
        };

        struct CacheKeyHash {
            std::size_t operator()(const CacheKey& a_key) const noexcept {
                std::size_t h = std::hash<std::string>{}(a_key.ruleId);
                h             = h * 31 + std::hash<std::size_t>{}(a_key.clauseIndex);
                h             = h * 31 + std::hash<std::string>{}(a_key.text);
                return h;
            }
        };

        struct CacheEntry {
            std::shared_ptr<RE::TESCondition> condition;  // null on parse failure
            std::string                       error;      // set when condition is null
        };

        std::unordered_map<CacheKey, CacheEntry, CacheKeyHash> g_cache;

        // ---- operator mapping ----------------------------------------------

        [[nodiscard]] RE::CONDITION_ITEM_DATA::OpCode ToEngineOpCode(
            AdvancedConditionParse::Op a_op) {
            using Op     = AdvancedConditionParse::Op;
            using OpCode = RE::CONDITION_ITEM_DATA::OpCode;
            switch (a_op) {
            case Op::kEq:
                return OpCode::kEqualTo;
            case Op::kNe:
                return OpCode::kNotEqualTo;
            case Op::kGt:
                return OpCode::kGreaterThan;
            case Op::kGe:
                return OpCode::kGreaterThanOrEqualTo;
            case Op::kLt:
                return OpCode::kLessThan;
            case Op::kLe:
                return OpCode::kLessThanOrEqualTo;
            }
            return OpCode::kEqualTo;  // unreachable - Op has no other value
        }
    }  // namespace

    std::shared_ptr<RE::TESCondition> Parse(const std::string& a_text, std::string& a_error) {
        if (!AdvancedUsable()) {
            a_error = kDisabledMessage;
            return nullptr;
        }

        const auto parsed = AdvancedConditionParse::Parse(a_text, a_error);
        if (!parsed) {
            return nullptr;  // a_error already set by the pure parser
        }

        auto* entry = RE::SCRIPT_FUNCTION::LocateScriptCommand(parsed->functionName);
        if (!entry) {
            a_error = fmt::format("Unknown condition function '{}'", parsed->functionName);
            return nullptr;
        }
        if (!entry->conditionFunction) {
            a_error = fmt::format("'{}' cannot be used as a condition", parsed->functionName);
            return nullptr;
        }
        if (entry->numParams != 0) {
            a_error = fmt::format(
                "'{}' takes parameters, which are not supported. Only parameterless conditions "
                "can be used here.",
                parsed->functionName);
            return nullptr;
        }

        auto* base = RE::SCRIPT_FUNCTION::GetFirstScriptCommand();
        if (!base) {
            a_error = kDisabledMessage;
            return nullptr;
        }
        const auto functionId = static_cast<RE::FUNCTION_DATA::FunctionID>(entry - base);

        auto* item                        = new RE::TESConditionItem();
        item->next                        = nullptr;  // one clause, not a chain
        item->data.comparisonValue.f      = parsed->value;
        item->data.functionData.function  = functionId;
        item->data.functionData.params[0] = nullptr;  // parameterless only - never written
        item->data.functionData.params[1] = nullptr;  // parameterless only - never written
        item->data.flags.isOR             = false;
        item->data.flags.global           = false;  // comparisonValue.f, never .g
        item->data.flags.opCode           = ToEngineOpCode(parsed->op);
        item->data.object                 = RE::CONDITIONITEMOBJECT::kSelf;

        auto* condition = new RE::TESCondition();
        condition->head = item;

        return std::shared_ptr<RE::TESCondition>(condition, [](RE::TESCondition* a_c) { delete a_c; });
    }

    void Resolve(Rules::RuleSet& a_rules, Rules::WorldSnapshot& a_snapshot) {
        try {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                // BuildSnapshot already gates on the player existing before
                // it ever reaches this call; defensive only.
                return;
            }

            for (auto& rule : a_rules) {
                bool        anyAdvanced = false;
                bool        allParsed   = true;
                std::string firstFailureReason;

                for (std::size_t i = 0; i < rule.conditions.size(); ++i) {
                    if (rule.conditions[i].kind != Rules::ConditionKind::kAdvanced) {
                        continue;
                    }
                    anyAdvanced = true;

                    CacheKey key{ rule.id, i, rule.conditions[i].advancedText };
                    auto     it = g_cache.find(key);
                    if (it == g_cache.end()) {
                        CacheEntry entry;
                        entry.condition = Parse(key.text, entry.error);
                        it              = g_cache.emplace(std::move(key), std::move(entry)).first;
                    }

                    const CacheEntry& cached = it->second;
                    if (!cached.condition) {
                        allParsed = false;
                        if (firstFailureReason.empty()) {
                            firstFailureReason = cached.error;
                        }
                        a_snapshot.advanced[{ rule.id, i }] = false;
                        continue;
                    }

                    RE::TESObjectREFR* actor            = player;
                    a_snapshot.advanced[{ rule.id, i }] = cached.condition->IsTrue(actor, actor);
                }

                if (anyAdvanced) {
                    if (!allParsed) {
                        rule.invalid       = true;
                        rule.invalidReason = firstFailureReason;
                    } else {
                        rule.invalid = false;
                        rule.invalidReason.clear();
                    }
                }
            }
        } catch (const std::exception& e) {
            spdlog::error("AdvancedCondition::Resolve threw: {}", e.what());
        } catch (...) {
            spdlog::error("AdvancedCondition::Resolve threw a non-standard exception.");
        }
    }

    void ClearCache() {
        g_cache.clear();
    }
}  // namespace OS::AdvancedCondition
