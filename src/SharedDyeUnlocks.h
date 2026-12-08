#pragma once

#include "DyeUnlocks.h"

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>

// The colours earned on any character, in one file beside the settings, so a new character does not re-earn the whole
// palette
namespace OS::SharedDyeUnlocks {
    // Beside the other FittingRoom data, through DataPath, so the isolated Body Studio dev channel gets its own file
    // for free
    inline constexpr std::string_view kFileName = "dye-unlocks-shared.json";

    // The array of ids
    inline constexpr std::string_view kRootKey = "unlocked";

    // What one merge did. Two numbers, because they have different meanings
    // and only one of them is good news.
    struct MergeReport {
        std::size_t gained{ 0 };
        // Ids Add turned down: empty, over kMaxStrLen, or past kMaxUnlocks
        std::size_t refused{ 0 };
    };

    // The file's ids as JSON text.
    [[nodiscard]] std::string EncodeSharedUnlocks(const std::set<std::string>& a_ids);

    // All or nothing, the contract DyeUnlockSet::Decode has
    [[nodiscard]] bool DecodeSharedUnlocks(std::string_view        a_text,
                                           std::set<std::string>& a_out);

    // Add every id the character does not already hold
    [[nodiscard]] MergeReport MergeInto(const std::set<std::string>& a_ids,
                                        DyeUnlockSet&               a_set);

    // ---- the filesystem half ------------------------------------------

    // Nullopt means "A FILE IS THERE AND I COULD NOT READ IT", which is not an empty set, and the difference is the
    // whole safety of the feature
    [[nodiscard]] std::optional<std::set<std::string>> Load();

    // Write the file whole
    [[nodiscard]] bool Save(const std::set<std::string>& a_ids);

    // Whether this session has seen an unreadable file
    [[nodiscard]] bool Unreadable();

    // Delete the file and forget the unreadable latch
    [[nodiscard]] bool Forget();

    // Testing seam: forget the unreadable latch. Not for production use, and
    // there is no production caller.
    void ResetForTests();
}  // namespace OS::SharedDyeUnlocks
