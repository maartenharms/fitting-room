#pragma once

#include "BodyMorphCatalogParse.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// The installed body's slider vocabulary, read off disk
namespace OS::BodyMorphCatalog {
    struct Snapshot {
        std::vector<BodyMorphCatalogParse::Category> categories;

        // Every slider name the installed bodies describe, before the filter, and it is not a diagnostic
        std::vector<std::string> allNames;

        // The slider set the body was built from
        std::string resolvedSet;
        std::string sourcePreset;  // the OBody preset the set was resolved from
        std::string namedSet;

        std::size_t triFilesRead{ 0 };
        std::size_t builtNames{ 0 };
        bool        fromMeshes{ false };

        std::size_t categoryFilesRead{ 0 };
        std::size_t availableNames{ 0 };
        std::size_t slidersBeforeFilter{ 0 };
        std::string diagnostic;
        std::uint64_t generation{ 0 };

        [[nodiscard]] bool Filtered() const { return fromMeshes || !resolvedSet.empty(); }
    };

    // Walk the disk and publish a new snapshot. a_wornMeshes are the subject's skin mesh paths, as the engine spells
    // them (relative to meshes\, weight suffix and all)
    void RequestScan(std::string a_presetName, std::vector<std::string> a_wornMeshes);

    [[nodiscard]] std::shared_ptr<const Snapshot> Get();
    [[nodiscard]] bool                            Scanning();

    // The pure half, exposed for the scan and for tests to drive with a temporary tree rather than the live install.
    // a_meshRoot is the Data\meshes directory the worn paths are relative to
    [[nodiscard]] Snapshot ScanRoot(const std::filesystem::path&    a_calienteRoot,
                                    const std::string&              a_presetName,
                                    const std::filesystem::path&    a_meshRoot,
                                    const std::vector<std::string>& a_wornMeshes);
}  // namespace OS::BodyMorphCatalog
