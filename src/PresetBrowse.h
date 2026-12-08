#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace OS::PresetBrowse {
    // The three CharGen folders this feature touches, Data-relative the way ProfileCapture's jslot path is
    [[nodiscard]] std::filesystem::path PresetsDir();
    [[nodiscard]] std::filesystem::path ExportedDir();
    [[nodiscard]] std::filesystem::path ExportedMeshesDir();
    [[nodiscard]] std::filesystem::path ExportedTintsDir();

    // Make the three folders SaveExternalCharacter writes into, and say whether all three are there afterwards
    bool EnsureExportDirs();

    // One preset the browser shows: the CharGen name (stem, no extension)
    // exactly as the load native wants it.
    struct Entry {
        std::string stem;

        friend bool operator==(const Entry&, const Entry&) = default;
    };

    [[nodiscard]] std::vector<Entry> ListPresets(const std::filesystem::path& a_dir,
                                                 bool a_skipFrPrefix);

    [[nodiscard]] std::string NormalizeExportName(std::string a_name);
}  // namespace OS::PresetBrowse
