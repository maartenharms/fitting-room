#include "PreviewScopes.h"

#include "BuildChannel.h"

#include <json/json.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <system_error>

namespace OS::PreviewScopes {
    namespace {
        std::mutex g_lock;
        ScopeSet   g_set;

        [[nodiscard]] std::string Fold(std::string_view a_in) {
            std::string out;
            out.reserve(a_in.size());
            for (const char c : a_in) {
                out.push_back(c == '\\'
                                  ? '/'
                                  : static_cast<char>(std::tolower(
                                        static_cast<unsigned char>(c))));
            }
            return out;
        }

        void ReadStrings(const Json::Value& a_arr, std::vector<std::string>& a_out) {
            if (!a_arr.isArray()) {
                return;
            }
            for (const auto& v : a_arr) {
                if (v.isString()) {
                    auto folded = Fold(v.asString());
                    if (!folded.empty()) {
                        a_out.push_back(std::move(folded));
                    }
                }
            }
        }
    }  // namespace

    ScopeSet Snapshot() {
        const std::lock_guard lock{ g_lock };
        return g_set;
    }

    std::size_t Load() {
        const auto dir = BuildChannel::DataPath("PreviewFilters");

        ScopeSet        built;
        std::size_t     files = 0;
        std::error_code ec;
        if (!std::filesystem::exists(dir, ec) || ec) {
            const std::lock_guard lock{ g_lock };
            g_set = std::move(built);
            return 0;
        }

        std::vector<std::filesystem::path> paths;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) {
                break;
            }
            if (!entry.is_regular_file(ec) || ec) {
                continue;
            }
            auto ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (ext == ".json") {
                paths.push_back(entry.path());
            }
        }
        std::sort(paths.begin(), paths.end());

        for (const auto& path : paths) {
            std::ifstream in(path, std::ios::binary);
            if (!in) {
                spdlog::warn("PreviewScopes: could not open '{}'; skipped.",
                             path.string());
                continue;
            }
            Json::Value             root;
            Json::CharReaderBuilder rb;
            std::string             errs;
            if (!Json::parseFromStream(rb, in, &root, &errs) || !root.isObject()) {
                spdlog::warn("PreviewScopes: '{}' did not parse and was skipped: {}",
                             path.string(), errs);
                continue;
            }
            ++files;
            const auto& arr = root["scopes"];
            if (!arr.isArray()) {
                continue;
            }
            for (const auto& s : arr) {
                if (!s.isObject()) {
                    continue;
                }
                Scope scope;
                if (s["path"].isString()) {
                    scope.path = Fold(s["path"].asString());
                }
                if (scope.path.empty()) {
                    spdlog::warn(
                        "PreviewScopes: a scope in '{}' has no \"path\" and was dropped, as it would cover every "
                        "model",
                                 path.string());
                    continue;
                }
                ReadStrings(s["hide"], scope.hide);
                ReadStrings(s["show"], scope.show);
                if (scope.hide.empty() && scope.show.empty()) {
                    continue;
                }
                built.scopes.push_back(std::move(scope));
            }
        }

        spdlog::info("PreviewScopes: {} scope(s) from {} file(s) in {}.",
                     built.scopes.size(), files, dir.string());
        const auto count = built.scopes.size();
        {
            const std::lock_guard lock{ g_lock };
            g_set = std::move(built);
        }
        return count;
    }
}  // namespace OS::PreviewScopes
