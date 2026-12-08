#pragma once

#include "RuleModel.h"

#include <json/json.h>

#include <string>
#include <vector>

namespace OS::RuleCodec {
    inline constexpr int kRulesVersion = 1;

    [[nodiscard]] Json::Value RuleToJson(const Rules::Rule& a_rule);

    // Fills a_out from a rule object
    bool JsonToRule(const Json::Value& a_json, Rules::Rule& a_out,
                     std::vector<std::string>* a_warnings = nullptr);

    // The whole file: { "version": 1, "rules": [ ... ] }.
    [[nodiscard]] Json::Value RulesToJson(const Rules::RuleSet& a_rules);

    // Reads a rules document
    bool JsonToRules(const Json::Value& a_root, Rules::RuleSet& a_out, std::string& a_error,
                       std::vector<std::string>* a_warnings = nullptr);
}  // namespace OS::RuleCodec
