#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

namespace OS {
    // One "deed" clause kind, two producers, and the name says which
    inline constexpr std::string_view kStatDeedPrefix = "stat:";

    // The Skyrim stat name inside a deed name, or nullopt when the deed is one of Fitting Room's own counters
    [[nodiscard]] constexpr std::optional<std::string_view> StatNameFromDeed(
        std::string_view a_deed) {
        if (!a_deed.starts_with(kStatDeedPrefix)) {
            return std::nullopt;
        }
        a_deed.remove_prefix(kStatDeedPrefix.size());
        // A bare "stat:" names no stat
        if (a_deed.empty()) {
            return std::nullopt;
        }
        return a_deed;
    }
}  // namespace OS
