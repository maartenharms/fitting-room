#pragma once

#include "PreviewManifest.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

// The thumbnail store on disk: PNG files named for their items under one root, plus one JSON manifest
namespace OS::PreviewDiskCache {
    struct Hit {
        PreviewManifest::Status status{ PreviewManifest::Status::kMissing };
        std::filesystem::path   file;           // absolute, set when kReady
        std::string             failureReason;  // set when kFailed
    };

    // The size cards are drawn at: the setting's, or the tooltip's at this resolution where that's larger, so the enlarged card is never
    // stretched. Whole 64s, at most 1024
    [[nodiscard]] std::uint32_t ThumbnailPx();

    // What the store knows about a disk key
    [[nodiscard]] Hit Lookup(const std::string& a_diskKey);

    // The absolute path the PNG for this key must be written to, named for the plugin and the card's name
    [[nodiscard]] std::filesystem::path PathFor(const std::string& a_diskKey, std::string_view a_plugin,
                                                std::string_view a_label);

    void MarkReady(const std::string& a_diskKey, std::uint32_t a_w, std::uint32_t a_h);
    void MarkFailed(const std::string& a_diskKey, const std::string& a_reason);

    // The manifest write is BATCHED: mutations set a dirty flag and this flushes it
    void FlushIfDirty();

    // The settings button: wipe every image and the manifest, start empty
    void RebuildAll();
}  // namespace OS::PreviewDiskCache
