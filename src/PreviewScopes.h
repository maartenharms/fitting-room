#pragma once

#include "PreviewGrid.h"  // FoldPath, SceneIdentity (both pure)

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace OS::PreviewScopes {
    // One fixup: the paths it covers and what to do inside them.
    struct Scope {
        // Folded substring of the model path
        std::string              path;
        std::vector<std::string> hide;
        std::vector<std::string> show;
    };

    struct ScopeSet {
        std::vector<Scope> scopes;
    };

    enum class Verdict : std::uint8_t {
        kNoOpinion,  // no scope covers this, the default rules decide alone
        kHide,
        kShow,
    };

    [[nodiscard]] inline bool MatchesPattern(std::string_view a_folded,
                                             std::string_view a_pattern) {
        if (a_pattern.empty()) {
            // An empty pattern matches nothing
            return false;
        }
        const bool openLeft  = a_pattern.front() == '*';
        const bool openRight = a_pattern.size() > 1 && a_pattern.back() == '*';
        std::string_view core = a_pattern;
        if (openLeft) {
            core.remove_prefix(1);
        }
        if (openRight && !core.empty()) {
            core.remove_suffix(1);
        }
        if (core.empty()) {
            // "*" or "**": the scope's author asking for all of it.
            return true;
        }
        if (openLeft && openRight) {
            return a_folded.find(core) != std::string_view::npos;
        }
        if (openLeft) {
            return a_folded.size() >= core.size() &&
                   a_folded.compare(a_folded.size() - core.size(), core.size(), core) == 0;
        }
        if (openRight) {
            return a_folded.compare(0, core.size(), core) == 0;
        }
        return a_folded == core;
    }

    [[nodiscard]] inline bool ScopeCovers(const Scope&     a_scope,
                                          std::string_view a_foldedModelPath) {
        return !a_scope.path.empty() &&
               a_foldedModelPath.find(a_scope.path) != std::string_view::npos;
    }

    [[nodiscard]] inline Verdict VerdictFor(const ScopeSet&  a_set,
                                            std::string_view a_foldedModelPath,
                                            std::string_view a_foldedName) {
        bool hidden = false;
        for (const auto& scope : a_set.scopes) {
            if (!ScopeCovers(scope, a_foldedModelPath)) {
                continue;
            }
            for (const auto& pattern : scope.show) {
                if (MatchesPattern(a_foldedName, pattern)) {
                    return Verdict::kShow;
                }
            }
            for (const auto& pattern : scope.hide) {
                if (MatchesPattern(a_foldedName, pattern)) {
                    hidden = true;
                    break;
                }
            }
        }
        return hidden ? Verdict::kHide : Verdict::kNoOpinion;
    }

    // The tag a scene's disk key carries for this path, empty when no scope covers it
    [[nodiscard]] inline std::string ScopeTagFor(const ScopeSet&  a_set,
                                                 std::string_view a_foldedModelPath) {
        std::uint32_t h       = 2166136261u;
        bool          covered = false;
        const auto    eat     = [&h](std::string_view a_s) {
            for (const char c : a_s) {
                h ^= static_cast<std::uint8_t>(c);
                h *= 16777619u;
            }
            // A separator, so ["ab","c"] and ["a","bc"] do not collide.
            h ^= 0xFFu;
            h *= 16777619u;
        };
        for (const auto& scope : a_set.scopes) {
            if (!ScopeCovers(scope, a_foldedModelPath)) {
                continue;
            }
            covered = true;
            eat(scope.path);
            for (const auto& p : scope.hide) {
                eat(p);
            }
            // The two lists are separated, so moving a pattern from hide to show changes the tag
            eat("|show|");
            for (const auto& p : scope.show) {
                eat(p);
            }
        }
        if (!covered) {
            return {};
        }
        char out[9]{};
        std::snprintf(out, sizeof out, "%08x", h);
        return std::string{ out };
    }

    // Every path's tag for one scene, or an empty vector when no scope covers any of them
    [[nodiscard]] inline std::vector<std::string> TagsFor(
        const ScopeSet& a_set, const std::vector<std::string>& a_modelPaths) {
        std::vector<std::string> tags(a_modelPaths.size());
        bool                     any = false;
        for (std::size_t i = 0; i < a_modelPaths.size(); ++i) {
            tags[i] = ScopeTagFor(a_set, PreviewGrid::FoldPath(a_modelPaths[i]));
            any     = any || !tags[i].empty();
        }
        if (!any) {
            // Empty, not a vector of empty strings
            return {};
        }
        return tags;
    }

    // ---- the loaded set (PreviewScopes.cpp, engine side) ---------------

    // Read Data/FUCKs/Fitting Room/PreviewFilters/*.json, replacing the live set
    std::size_t Load();

    // A consistent copy, the contract every other store in this codebase has.
    // Take it once per pass, never once per geometry.
    [[nodiscard]] ScopeSet Snapshot();
}  // namespace OS::PreviewScopes
