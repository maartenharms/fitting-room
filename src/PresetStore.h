#pragma once

#include "PCH.h"

#include "JsonCodec.h"

#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace OS {
    class PresetStore {
    public:
        static PresetStore& GetSingleton();

        // Scan + parse + filter. Main thread (kDataLoaded or a queued task) -
        // needs TESDataHandler for the `requires` check.
        void Load();

        // Consistent copy for the render thread (editor draw loop).
        [[nodiscard]] std::vector<JsonCodec::Preset> Snapshot() const;
        [[nodiscard]] std::vector<JsonCodec::Preset> SnapshotExports() const;
        [[nodiscard]] std::size_t                    Count() const;

        // Bumped once per Load(), which is the only place either vector is replaced
        [[nodiscard]] std::uint64_t Generation() const;

        static void RequestRescan();

        [[nodiscard]] static std::string ExportOutfit(const Outfit& a_outfit);

        // Remove one user-created preset. The argument must be a plain .json
        // filename from SnapshotExports; paths and curated files are rejected.
        [[nodiscard]] static bool DeleteExport(std::string_view a_file);

    private:
        PresetStore() = default;

        mutable std::mutex             lock_;
        std::vector<JsonCodec::Preset> presets_;
        std::vector<JsonCodec::Preset> exports_;
        std::uint64_t                  generation_{ 0 };
    };
}  // namespace OS
