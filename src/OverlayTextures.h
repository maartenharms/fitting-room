#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// The overlay art installed on this load order, read off disk
namespace OS::OverlayTextures {
    struct Entry {
        std::string path;    // relative to textures\, backslashes, ready to write
        std::string name;    // the file's stem, for a button
        std::string folder;  // the containing folder under overlays\, for grouping
        std::uint8_t locations{ 0x0Fu };  // OverlayLocations::Mask, kAll
        // The black backgrounded second copy
        bool maskTwin{ false };
        bool tintMask{ false };
        // What the packs' own table said, unresolved
        std::uint8_t registered{ 0 };
        // The pack registered this as a warpaint, which is the Makeup section's library and not one of the four overlay
        // locations
        bool warpaint{ false };
    };

    struct Snapshot {
        std::vector<Entry> entries;  // sorted by folder then name
        std::size_t        filesSeen{ 0 };
        std::size_t        mapsSkipped{ 0 };
        std::size_t        masksHidden{ 0 };  // entries with maskTwin set
        std::size_t        tintMasks{ 0 };    // entries with tintMask set
        std::string        diagnostic;
        std::uint64_t      generation{ 0 };
    };

    // Walk the disk and publish a new snapshot
    void RequestScan();

    [[nodiscard]] std::shared_ptr<const Snapshot> Get();
    [[nodiscard]] bool                            Scanning();

    // The pure half, exposed for the scan and for tests to drive with a
    // temporary tree rather than the live install.
    [[nodiscard]] Snapshot ScanRoot(const std::filesystem::path& a_texturesRoot);
}  // namespace OS::OverlayTextures
