#pragma once

#include "SkinPlan.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// The skin packs installed on this load order, read off disk
namespace OS::SkinPacks {
    struct Snapshot {
        std::vector<SkinPlan::Pack> packs;  // sorted by id, case folded
        std::size_t                 filesSeen{ 0 };
        std::string                 diagnostic;
        std::uint64_t               generation{ 0 };
    };

    void RequestScan();

    [[nodiscard]] std::shared_ptr<const Snapshot> Get();
    [[nodiscard]] bool                            Scanning();

    // The snapshot, walking the disk first if nothing has published one yet
    [[nodiscard]] std::shared_ptr<const Snapshot> EnsureScanned();

    // The pack with this id in a snapshot, or null.
    [[nodiscard]] const SkinPlan::Pack* Find(const Snapshot& a_snap, std::string_view a_id);

    // The pure half, exposed for the scan and for a test to drive with a
    // temporary tree rather than the live install.
    [[nodiscard]] Snapshot ScanRoot(const std::filesystem::path& a_texturesRoot);
}  // namespace OS::SkinPacks
