#pragma once

#include "Outfit.h"  // StyleRefKey

#include <optional>
#include <set>
#include <string>
#include <string_view>

// The looks found by any character, in one file beside the settings, so a new character does not have to re-find a
// wardrobe the account already owns
namespace OS::SharedCollection {
    // Beside the other FittingRoom data, through DataPath, so the isolated
    // Body Studio dev channel gets its own file for free.
    inline constexpr std::string_view kFileName = "collection-shared.json";

    // The array of ids
    inline constexpr std::string_view kRootKey = "known";

    // ---- the pure half ---------------------------------------------------

    [[nodiscard]] std::string KeyText(const StyleRefKey& a_key);

    // False on anything that is not exactly "mod|HEX"
    [[nodiscard]] bool ParseKeyText(std::string_view a_text, StyleRefKey& a_out);

    [[nodiscard]] std::string EncodeSharedLooks(const std::set<std::string>& a_ids);

    // All or nothing, DecodeSharedUnlocks' contract
    [[nodiscard]] bool DecodeSharedLooks(std::string_view        a_text,
                                         std::set<std::string>& a_out);

    // ---- the filesystem half ---------------------------------------------

    // Nullopt means "A FILE IS THERE AND I COULD NOT READ IT", which is not an empty set
    [[nodiscard]] std::optional<std::set<std::string>> Load();

    // Write the file whole
    [[nodiscard]] bool Save(const std::set<std::string>& a_ids);

    [[nodiscard]] bool Unreadable();

    // Delete the file and forget the unreadable latch
    [[nodiscard]] bool Forget();
}  // namespace OS::SharedCollection
