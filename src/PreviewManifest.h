#pragma once

#include <json/json.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace OS::PreviewManifest {
    inline constexpr std::uint32_t kFormatVersion = 1;

    // Four storage states; the UI sees three, because kStale reports to
    // callers as missing so the card re-renders instead of reading as failed.
    enum class Status : std::uint8_t { kReady, kFailed, kStale, kMissing };

    struct Entry {
        std::string   key;      // the full disk key, re-compared on every read:
                                // hash collisions are detected, not ignored
        Status        status{ Status::kMissing };
        std::string   file;     // root-relative UTF-8, "Skyrim-Steel Armor-a3f.png"
        std::uint32_t width{ 0 };
        std::uint32_t height{ 0 };
        std::string   failureReason;
        std::uint64_t updatedTick{ 0 };  // the eviction clock
        // The image file's size, recorded when it was written
        std::uint64_t bytes{ 0 };
    };

    struct Manifest {
        std::uint32_t                 thumbnailSize{ 0 };
        std::string                   rendererVersion;
        std::map<std::string, Entry>  entries;  // keyed by the 16-hex hash
    };

    [[nodiscard]] inline const char* StatusName(Status a_s) {
        switch (a_s) {
            case Status::kReady:  return "ready";
            case Status::kFailed: return "failed";
            case Status::kStale:  return "stale";
            case Status::kMissing: break;
        }
        return "missing";
    }

    [[nodiscard]] inline Status StatusFrom(std::string_view a_s) {
        if (a_s == "ready")  { return Status::kReady; }
        if (a_s == "failed") { return Status::kFailed; }
        if (a_s == "stale")  { return Status::kStale; }
        return Status::kMissing;
    }

    [[nodiscard]] inline std::string ToText(const Manifest& a_m) {
        Json::Value root(Json::objectValue);
        root["version"]         = kFormatVersion;
        root["thumbnailSize"]   = a_m.thumbnailSize;
        root["rendererVersion"] = a_m.rendererVersion;
        Json::Value entries(Json::objectValue);
        for (const auto& [hash, e] : a_m.entries) {
            Json::Value o(Json::objectValue);
            o["key"]           = e.key;
            o["status"]        = StatusName(e.status);
            o["file"]          = e.file;
            o["width"]         = e.width;
            o["height"]        = e.height;
            o["failureReason"] = e.failureReason;
            o["updatedTick"]   = static_cast<Json::UInt64>(e.updatedTick);
            o["bytes"]         = static_cast<Json::UInt64>(e.bytes);
            entries[hash] = std::move(o);
        }
        root["entries"] = std::move(entries);
        Json::StreamWriterBuilder wb;
        wb["indentation"] = "  ";
        return Json::writeString(wb, root);
    }

    // Nullopt on: unparseable text, a non-object root, a version mismatch, a thumbnail-size mismatch or a renderer
    // mismatch
    [[nodiscard]] inline std::optional<Manifest> FromText(
        std::string_view a_text, std::uint32_t a_thumbnailSize,
        std::string_view a_rendererVersion) {
        Json::Value             root;
        Json::CharReaderBuilder rb;
        const std::unique_ptr<Json::CharReader> reader{ rb.newCharReader() };
        const char*                             begin = a_text.data();
        std::string                             errs;
        if (!reader || !begin ||
            !reader->parse(begin, begin + a_text.size(), &root, &errs)) {
            return std::nullopt;
        }
        // isObject() before operator[]: jsoncpp throws on an array root.
        if (!root.isObject()) {
            return std::nullopt;
        }
        if (!root["version"].isUInt() || root["version"].asUInt() != kFormatVersion) {
            return std::nullopt;
        }
        if (!root["thumbnailSize"].isUInt() ||
            root["thumbnailSize"].asUInt() != a_thumbnailSize) {
            return std::nullopt;
        }
        if (!root["rendererVersion"].isString() ||
            root["rendererVersion"].asString() != a_rendererVersion) {
            return std::nullopt;
        }
        Manifest m;
        m.thumbnailSize   = a_thumbnailSize;
        m.rendererVersion = std::string{ a_rendererVersion };
        const auto& entries = root["entries"];
        if (entries.isObject()) {
            for (const auto& hash : entries.getMemberNames()) {
                const auto& o = entries[hash];
                // A malformed entry costs that entry and the file survives:
                // DyesFromJson's split between an entry and a file.
                if (!o.isObject() || !o["key"].isString() || !o["status"].isString()) {
                    continue;
                }
                Entry e;
                e.key    = o["key"].asString();
                e.status = StatusFrom(o["status"].asString());
                e.file   = o["file"].isString() ? o["file"].asString() : std::string{};
                e.width  = o["width"].isUInt() ? o["width"].asUInt() : 0u;
                e.height = o["height"].isUInt() ? o["height"].asUInt() : 0u;
                e.failureReason =
                    o["failureReason"].isString() ? o["failureReason"].asString()
                                                  : std::string{};
                e.updatedTick =
                    o["updatedTick"].isUInt64() ? o["updatedTick"].asUInt64() : 0u;
                e.bytes = o["bytes"].isUInt64() ? o["bytes"].asUInt64() : 0u;
                m.entries[hash] = std::move(e);
            }
        }
        return m;
    }
}  // namespace OS::PreviewManifest
