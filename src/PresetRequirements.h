#pragma once

#include "ProfileCodec.h"

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// What a preset needs installed before it can apply properly
namespace OS::PresetRequirements {
    namespace detail {
        // Case-insensitive, and hand-rolled rather than `_stricmp` so this header stays free of platform includes and
        // the tests can drive it anywhere
        [[nodiscard]] inline int CmpNoCase(std::string_view a_lhs, std::string_view a_rhs) {
            const auto n = std::min(a_lhs.size(), a_rhs.size());
            for (std::size_t i = 0; i < n; ++i) {
                const auto l = std::tolower(static_cast<unsigned char>(a_lhs[i]));
                const auto r = std::tolower(static_cast<unsigned char>(a_rhs[i]));
                if (l != r) {
                    return l < r ? -1 : 1;
                }
            }
            if (a_lhs.size() == a_rhs.size()) {
                return 0;
            }
            return a_lhs.size() < a_rhs.size() ? -1 : 1;
        }

        inline void Add(std::vector<std::string>& a_out, std::string_view a_name) {
            if (a_name.empty()) {
                return;
            }
            for (const auto& have : a_out) {
                if (CmpNoCase(have, a_name) == 0) {
                    return;
                }
            }
            a_out.emplace_back(a_name);
        }

        inline void Sort(std::vector<std::string>& a_out) {
            std::sort(a_out.begin(), a_out.end(),
                      [](const std::string& a_lhs, const std::string& a_rhs) {
                          return CmpNoCase(a_lhs, a_rhs) < 0;
                      });
        }

        // "KS Hairdo's.esp|01D8F9" names a plugin. Empty for anything else,
        // including a bare form id with no plugin in front of it.
        [[nodiscard]] inline std::string PluginOf(std::string_view a_identifier) {
            const auto bar = a_identifier.find('|');
            if (bar == std::string_view::npos || bar == 0) {
                return {};
            }
            return std::string{ a_identifier.substr(0, bar) };
        }
    }  // namespace detail

    // Every plugin a RaceMenu preset names, sorted and deduped
    [[nodiscard]] inline std::vector<std::string> PluginsFromJslot(const Json::Value& a_root,
                                                                   std::string& a_why) {
        a_why.clear();
        if (!a_root.isObject()) {
            a_why = "the file is not a JSON object";
            return {};
        }

        std::vector<std::string> out;

        if (const auto& names = a_root["modNames"]; names.isArray()) {
            for (const auto& entry : names) {
                if (entry.isString()) {
                    detail::Add(out, entry.asString());
                }
            }
        }

        if (const auto& parts = a_root["headParts"]; parts.isArray()) {
            for (const auto& part : parts) {
                if (!part.isObject()) {
                    continue;
                }
                if (const auto& id = part["formIdentifier"]; id.isString()) {
                    detail::Add(out, detail::PluginOf(id.asString()));
                }
            }
        }

        if (const auto& actor = a_root["actor"]; actor.isObject()) {
            if (const auto& tex = actor["headTexture"]; tex.isString()) {
                detail::Add(out, detail::PluginOf(tex.asString()));
            }
        }

        if (out.empty()) {
            a_why = "no modNames array and no head part naming a plugin";
            return {};
        }
        detail::Sort(out);
        return out;
    }

    // Every plugin a Looks preset names, sorted and deduped
    [[nodiscard]] inline std::vector<std::string> PluginsFromProfile(
        const ProfileCodec::Profile& a_profile) {
        std::vector<std::string> out;

        for (const auto& required : a_profile.requires_) {
            detail::Add(out, required);
        }

        if (a_profile.outfit) {
            a_profile.outfit->ForEachStyle([&](std::uint32_t, const StyleRefKey& a_key) {
                detail::Add(out, a_key.modName);
            });
            a_profile.outfit->ForEachWeaponStyle([&](WeaponClass, const StyleRefKey& a_key) {
                detail::Add(out, a_key.modName);
            });
            a_profile.outfit->ForEachHeadPartDye(
                [&](std::uint32_t, const StyleRefKey& a_part, const SlotDye&) {
                    detail::Add(out, a_part.modName);
                });
        }

        // The race the look was captured on. A look from a custom race is
        // unapplyable without it, and the Character block is what says so.
        if (a_profile.character) {
            detail::Add(out, a_profile.character->race.modName);
        }

        detail::Sort(out);
        return out;
    }
}  // namespace OS::PresetRequirements
