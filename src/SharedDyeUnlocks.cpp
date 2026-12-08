#include "SharedDyeUnlocks.h"

#include "BuildChannel.h"

#include <json/json.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <system_error>

namespace OS::SharedDyeUnlocks {
    namespace {
        [[nodiscard]] std::filesystem::path FilePath() {
            return BuildChannel::DataPath(kFileName);
        }

        constexpr std::uintmax_t kMaxFileBytes = 2ull * 1024ull * 1024ull;

        // Main thread only: RunDyePromotion at kPostLoadGame/kNewGame and the co-save SaveCallback
        bool g_unreadable = false;
    }  // namespace

    std::string EncodeSharedUnlocks(const std::set<std::string>& a_ids) {
        Json::Value root(Json::objectValue);
        root["_readme"] =
            "Dye colours earned on any character, shared across saves. The "
            "Seamstone charge and the deed counters are NOT here and never "
            "will be: they belong to one save, with the gold that bought them.";
        Json::Value arr(Json::arrayValue);
        for (const auto& id : a_ids) {
            arr.append(id);
        }
        root[std::string{ kRootKey }] = std::move(arr);

        Json::StreamWriterBuilder wb;
        wb["indentation"] = "  ";  // a player may want to read or prune it
        return Json::writeString(wb, root);
    }

    bool DecodeSharedUnlocks(std::string_view a_text, std::set<std::string>& a_out) {
        Json::Value                             root;
        Json::CharReaderBuilder                 rb;
        const std::unique_ptr<Json::CharReader> reader{ rb.newCharReader() };
        const char*                             begin = a_text.data();
        std::string                             errs;
        if (!reader || !begin ||
            !reader->parse(begin, begin + a_text.size(), &root, &errs)) {
            return false;
        }
        if (!root.isObject()) {
            return false;
        }
        const std::string key{ kRootKey };
        if (!root.isMember(key)) {
            a_out.clear();
            return true;
        }
        const Json::Value& arr = root[key];
        if (!arr.isArray()) {
            return false;
        }

        std::set<std::string> parsed;
        for (const auto& entry : arr) {
            if (!entry.isString()) {
                return false;
            }
            auto id = entry.asString();
            if (id.empty()) {
                return false;
            }
            parsed.insert(std::move(id));
        }
        a_out = std::move(parsed);
        return true;
    }

    MergeReport MergeInto(const std::set<std::string>& a_ids, DyeUnlockSet& a_set) {
        MergeReport report;
        for (const auto& id : a_ids) {
            if (a_set.Has(id)) {
                continue;
            }
            if (a_set.Add(id)) {
                ++report.gained;
            } else {
                ++report.refused;
            }
        }
        return report;
    }

    std::optional<std::set<std::string>> Load() {
        const auto      path = FilePath();
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || ec) {
            g_unreadable = false;
            return std::set<std::string>{};
        }
        const auto size = std::filesystem::file_size(path, ec);
        if (ec || size > kMaxFileBytes) {
            g_unreadable = true;
            return std::nullopt;
        }
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            g_unreadable = true;
            return std::nullopt;
        }
        const std::string text{ std::istreambuf_iterator<char>(in),
                                std::istreambuf_iterator<char>() };
        if (!in && !in.eof()) {
            g_unreadable = true;
            return std::nullopt;
        }
        std::set<std::string> ids;
        if (!DecodeSharedUnlocks(text, ids)) {
            g_unreadable = true;
            return std::nullopt;
        }
        g_unreadable = false;
        return ids;
    }

    bool Save(const std::set<std::string>& a_ids) {
        if (g_unreadable) {
            return false;
        }
        const auto      path = FilePath();
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out << EncodeSharedUnlocks(a_ids);
        if (!out) {
            return false;
        }
        out.close();
        return true;
    }

    bool Forget() {
        std::error_code ec;
        std::filesystem::remove(FilePath(), ec);
        const bool gone = !std::filesystem::exists(FilePath(), ec);
        if (gone) {
            g_unreadable = false;
        }
        return gone;
    }

    bool Unreadable() { return g_unreadable; }

    void ResetForTests() { g_unreadable = false; }
}  // namespace OS::SharedDyeUnlocks
