#pragma once

#include "OverlayPlan.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace OS::OverlayLocations {
    // A set of locations, one bit per OverlayPlan::Location, plus one bit that
    // is not a location at all.
    using Mask = std::uint8_t;

    inline constexpr Mask kNone = 0;
    inline constexpr Mask kAll  = 0x0Fu;

    // The warpaint bit is not a location and nothing may treat it as one
    inline constexpr Mask kWarpaint = 0x10u;

    [[nodiscard]] inline constexpr Mask Bit(OverlayPlan::Location a_location) {
        return static_cast<Mask>(1u << static_cast<std::uint8_t>(a_location));
    }

    [[nodiscard]] inline constexpr bool Allows(Mask a_mask, OverlayPlan::Location a_location) {
        return (a_mask & Bit(a_location)) != 0;
    }

    // The four location bits on their own.
    [[nodiscard]] inline constexpr Mask LocationBits(Mask a_mask) {
        return static_cast<Mask>(a_mask & kAll);
    }

    [[nodiscard]] inline constexpr bool HasLocation(Mask a_mask) {
        return LocationBits(a_mask) != kNone;
    }

    [[nodiscard]] inline constexpr bool IsWarpaint(Mask a_mask) {
        return (a_mask & kWarpaint) != 0;
    }

    // ---- the table's own vocabulary ----------------------------------------

    // Parse the comma separated list value the generator writes, e.g
    [[nodiscard]] Mask FromLists(std::string_view a_lists);

    [[nodiscard]] std::string MaskToLists(Mask a_mask);

    // ---- the scrape's vocabulary -------------------------------------------
    [[nodiscard]] std::vector<std::string> PathsInEntry(std::string_view a_entry);

    // ---- the fallback, which only ever runs when the table said nothing ----

    [[nodiscard]] Mask FromPathTokens(std::string_view a_overridePath);

    // The whole rule, in order: the pack's own registration, then the name and
    // folder words, then every location.
    [[nodiscard]] Mask Resolve(Mask a_registered, std::string_view a_overridePath);

    [[nodiscard]] std::string MaskTwinOf(std::string_view a_overridePath);

    // Whether the table knows this path at all
    [[nodiscard]] bool Known(std::string_view a_overridePath);

    // Whether a_overridePath is a redundant copy of a_twinPath
    [[nodiscard]] bool MaskTwinIsRedundant(std::string_view a_overridePath,
                                           std::string_view a_twinPath);

    // ---- the shipped table -------------------------------------------------

    struct LoadReport {
        std::size_t entries{ 0 };    // rows read, including warpaint-only ones
        std::size_t placed{ 0 };     // rows naming at least one overlay location, after fixups
        std::size_t corrected{ 0 };  // rows a fixup moved onto a location
        std::size_t fixups{ 0 };     // fixups that named a script the table knows
        std::size_t scraped{ 0 };    // rows read from the scraped file
        std::size_t scrapedAdded{ 0 };
        std::size_t scrapedOverrode{ 0 };  // of those, keys it held and disagreed with
        // Rows whose value was not text, so nothing could be read from them
        std::size_t scrapedSkipped{ 0 };
        bool        loaded{ false };
        std::string diagnostic;
    };

    LoadReport Load();

    // Load the table alone from a given file, for tests and for a second
    // install layout. No scrape and no corrections are applied.
    LoadReport LoadFrom(const std::filesystem::path& a_file);

    // ---- the corrections ---------------------------------------------------
    LoadReport LoadFrom(const std::filesystem::path& a_file,
                        const std::filesystem::path& a_fixups);

    LoadReport LoadFrom(const std::filesystem::path& a_file,
                        const std::filesystem::path& a_scraped,
                        const std::filesystem::path& a_fixups);

    // Where the three files live
    [[nodiscard]] std::filesystem::path TableFile();
    [[nodiscard]] std::filesystem::path ScrapedFile();
    [[nodiscard]] std::filesystem::path FixupsFile();

    // What the table alone says, kNone when it has never heard of the path.
    [[nodiscard]] Mask Registered(std::string_view a_overridePath);

    // Every path whose pack registered it as a warpaint, which is the Makeup section's library: 1062 of the 1846 rows
    // on the reference load order, and the makeup packs by name
    [[nodiscard]] std::vector<std::string> WarpaintPaths();

    [[nodiscard]] std::vector<std::string> TablePaths();

    [[nodiscard]] Mask For(std::string_view a_overridePath);

    [[nodiscard]] bool Loaded();

    // The key the table is stored under: lower case, backslashes, no leading separator and no textures\ prefix
    [[nodiscard]] std::string Key(std::string_view a_overridePath);
}  // namespace OS::OverlayLocations
