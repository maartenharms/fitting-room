#pragma once

#include "JsonCodec.h"  // Outfit.h (DyeChannel) + the one strict RRGGBB rule

#include <json/json.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace OS {
    // One curated colour: an identity, a display name, the colour itself, and what it costs to unlock
    struct Dye {
        std::string   id;
        std::string   name;
        DyeChannel    colour;
        std::uint32_t cost{ 0 };
        // ESO's own rarity bucket: Common, Uncommon, Rare, Material, Dye Stamp
        std::string   rarity;
        // Loaded from custom.json, the My Dyes pack, so the grid knows which swatches are the player's own
        bool          custom{ false };
    };

    // The curated palette, read from Data/FUCKs/Fitting Room/Dyes/*.json
    namespace DyePalette {
        bool DyeFromJson(const Json::Value& a_json, std::uint32_t a_defaultCost,
                         Dye& a_out);

        // What one file's "dyes" array cost, in the two ways it can cost something
        struct EntryTally {
            // No id, no name, or a colour that failed the strict hex check.
            std::size_t rejected{ 0 };
            // Entries that wrote a "rarity" and got the type wrong, on a dye that otherwise parsed
            std::size_t raritiesDropped{ 0 };
        };

        // Parse a file's "dyes" array and append every entry that parses to a_out; this does not clear a_out first, so
        // Load can fold one file's entries onto what earlier files already contributed
        EntryTally DyesFromJson(const Json::Value& a_root, std::uint32_t a_defaultCost,
                                std::vector<Dye>& a_out);

        // Add a_dye to a_into unless its id is already taken
        bool MergeDye(std::vector<Dye>& a_into, const Dye& a_dye);

        struct LoadReport {
            std::size_t filesScanned{ 0 };
            std::size_t dyesAccepted{ 0 };
            // Rejected by DyeFromJson: no id, no name, or a colour that
            // failed the strict hex check.
            std::size_t entriesRejected{ 0 };
            // Refused by MergeDye: an earlier file already claimed the id.
            std::size_t idCollisions{ 0 };
            // Dyes that loaded but lost their "rarity" to a wrong type
            std::size_t raritiesDropped{ 0 };
            // One entry per file skipped whole, "'filename': reason"
            std::vector<std::string> fileSkips;
        };

        LoadReport Load(std::uint32_t a_defaultCost);

        // Consistent copy for the render thread (the editor draw loop).
        [[nodiscard]] std::vector<Dye> Snapshot();
        [[nodiscard]] std::size_t      Count();

        // Search a caller-supplied list
        [[nodiscard]] std::optional<Dye> FindIn(const std::vector<Dye>& a_dyes,
                                                std::string_view        a_id);

        // The dye with this id, or nullopt
        [[nodiscard]] std::optional<Dye> Find(std::string_view a_id);

        // The reverse question: which curated dye, if any, is this channel currently showing?
        struct AppliedMatch {
            // Set only on an unambiguous match
            std::optional<Dye> dye;
            std::size_t        matches{ 0 };
        };

        [[nodiscard]] AppliedMatch FindAppliedIn(const std::vector<Dye>& a_dyes,
                                                 const DyeChannel&       a_channel);

        // Where a colour sits when the grid is ordered by hue rather than by the pack's own order
        struct HueKey {
            // Neutrals sort as one run after the colours
            bool          neutral{ false };
            // 0..255 around the wheel, starting at red. Meaningless and left at
            // 0 when neutral.
            std::uint8_t  hue{ 0 };
            // Within one hue: strong before washed out, so a run of blues walks
            // from the blue you would call blue toward the pale ones.
            std::uint8_t  saturation{ 0 };
            // Last term, and the only ordering the neutral run has. Light first,
            // so white leads and black closes the grid.
            std::uint8_t  value{ 0 };

            friend bool operator==(const HueKey&, const HueKey&) = default;
        };

        // Pure, so the ordering is testable without a palette, a grid or a rendering context
        [[nodiscard]] HueKey HueKeyOf(const DyeChannel& a_colour);

        // Strict weak ordering over HueKey, for the grid's comparator.
        [[nodiscard]] bool HueKeyLess(const HueKey& a_l, const HueKey& a_r);
    }  // namespace DyePalette
}  // namespace OS
