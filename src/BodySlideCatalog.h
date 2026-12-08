#pragma once

#include "BodyPreset.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace OS {
    struct BodyCatalogPreset {
        BodyPreset seed;
        bool       authorable{ false };
        bool       ambiguous{ false };
        // The mesh this preset's slider set builds, as a BodyMeshKey
        std::string outputMesh;
        // Whether that mesh is built as the _0 / _1 pair or as a bare .nif
        bool        genWeights{ false };
        std::string diagnostic;
        std::filesystem::path presetFile;
        std::filesystem::path projectFile;
    };

    struct BodySlideDropCounts {
        std::size_t missingNameOrSet{ 0 };  // no name= or an empty set=
        std::size_t oversizeName{ 0 };      // a name or set over the byte cap
        std::size_t malformedSlider{ 0 };   // a SetSlider row would not parse
        std::size_t notInRoster{ 0 };       // on disk, but OBody never named it
        std::size_t noXmlMatch{ 0 };        // OBody named it, no XML has it
        std::size_t duplicateName{ 0 };     // the name is in two XML entries
        std::size_t setNotInstalled{ 0 };   // set= names no .osp we can see
        std::size_t setViaGroup{ 0 };       // ...but a SliderGroup rescued it
        std::size_t tiedProjects{ 0 };      // two .osp score identically
    };

    struct BodySlideCatalogSnapshot {
        std::vector<BodyCatalogPreset> presets;
        float                          sliderMinimum{ 0.0f };
        float                          sliderMaximum{ 100.0f };
        std::size_t                    presetFilesScanned{ 0 };
        std::size_t                    projectFilesScanned{ 0 };
        std::size_t                    categoryFilesScanned{ 0 };
        std::size_t                    groupFilesScanned{ 0 };
        std::size_t                    rejectedFiles{ 0 };
        std::size_t                    excludedUvSliders{ 0 };
        BodySlideDropCounts            drops;
        std::string                    diagnostic;
        std::uint64_t                  generation{ 0 };

        // Every slider set any scanned .osp declares, mapped to that file
        std::unordered_map<std::string, std::string> projectForSet;

        std::unordered_map<std::string, std::string> outputForSet;

        std::unordered_map<std::string, std::string> meshForDeclaredSet;

        [[nodiscard]] const BodyCatalogPreset* Find(std::string_view a_name) const;

        // The mesh built by any preset using this slider set, or empty
        [[nodiscard]] std::string_view MeshForSet(std::string_view a_set) const;

        [[nodiscard]] BodyFamily FamilyForMesh(std::string_view a_mesh) const;

        // The slider set that builds this mesh, when exactly one declared set does
        [[nodiscard]] std::string_view SetForMesh(std::string_view a_mesh) const;
    };

    [[nodiscard]] BodySlideCatalogSnapshot ScanBodySlideCatalog(
        const std::filesystem::path& a_bodySlideRoot,
        const std::vector<std::string>& a_allowedPresetNames = {});

    class BodySlideCatalog {
    public:
        static BodySlideCatalog& GetSingleton();

        void RequestScan(std::vector<std::string> a_allowedPresetNames);
        [[nodiscard]] std::shared_ptr<const BodySlideCatalogSnapshot> Snapshot() const;
        [[nodiscard]] bool Scanning() const;

    private:
        BodySlideCatalog();

        std::atomic<std::shared_ptr<const BodySlideCatalogSnapshot>> snapshot_;
        std::atomic<std::uint32_t> activeScans_{ 0 };
        std::atomic<std::uint64_t> generation_{ 0 };
    };
}  // namespace OS
