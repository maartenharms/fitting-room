#include "LegacyFiles.h"

#include <array>
#include <fstream>
#include <string_view>
#include <system_error>

namespace OS::LegacyFiles {
    namespace {
        // What the player made. Shipped packs stay behind, as 2.0 ships its own
        constexpr std::array<std::string_view, 15> kOwned{
            "outfits.json",       "favorites.txt",           "known_plugins.txt",
            "default-looks.json", "default-bodies.json",     "rules.json",
            "crashed_styles.txt", "collection-shared.json",  "dye-unlocks-shared.json",
            "Dyes/custom.json",   "DyeSchemes",              "Exports",
            "Profiles",           "BodyShapes",              "BodyPresets",
        };

        constexpr std::string_view kStamp{ "copied-from-1x.txt" };

        void CopyFile(const std::filesystem::path& a_from, const std::filesystem::path& a_to, Result& a_result) {
            std::error_code ec;
            if (std::filesystem::exists(a_to, ec)) {
                ++a_result.kept;
                return;
            }
            std::filesystem::create_directories(a_to.parent_path(), ec);
            if (std::filesystem::copy_file(a_from, a_to, ec) && !ec) {
                ++a_result.copied;
            } else {
                ++a_result.failed;
            }
        }
    }

    Result CopyOnce(const std::filesystem::path& a_oldRoot, const std::filesystem::path& a_newRoot) {
        Result          result;
        std::error_code ec;
        if (!std::filesystem::is_directory(a_oldRoot, ec) || std::filesystem::exists(a_newRoot / kStamp, ec)) {
            return result;
        }
        result.ran = true;
        for (const auto item : kOwned) {
            const auto from = a_oldRoot / std::filesystem::path{ item };
            const auto to   = a_newRoot / std::filesystem::path{ item };
            if (std::filesystem::is_regular_file(from, ec)) {
                CopyFile(from, to, result);
            } else if (std::filesystem::is_directory(from, ec)) {
                for (std::filesystem::recursive_directory_iterator it{ from, ec }, end; !ec && it != end;
                     it.increment(ec)) {
                    if (it->is_regular_file(ec)) {
                        CopyFile(it->path(), to / std::filesystem::relative(it->path(), from, ec), result);
                    }
                }
            }
        }
        if (result.failed == 0) {
            std::filesystem::create_directories(a_newRoot, ec);
            std::ofstream{ a_newRoot / kStamp } << "Fitting Room copied " << result.copied
                                                << " file(s) from " << a_oldRoot.generic_string() << '\n';
        }
        return result;
    }
}
