#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace OS::NpcHairNames {
    inline constexpr std::string_view kOwnPrefix = "FR|";

    // What ApplyNow names a root it attached for the part with this editor id.
    [[nodiscard]] inline std::string OwnRootName(std::string_view a_edid) {
        std::string out{ kOwnPrefix };
        out += a_edid;
        return out;
    }

    // The editor id under one of our root names, or nothing when the name is not ours: hers (engine named), empty, or
    // the prefix over nothing, which no part could have produced
    [[nodiscard]] inline std::optional<std::string> EdidOfOwnRoot(std::string_view a_name) {
        if (a_name.size() <= kOwnPrefix.size() || !a_name.starts_with(kOwnPrefix)) {
            return std::nullopt;
        }
        return std::string{ a_name.substr(kOwnPrefix.size()) };
    }
}  // namespace OS::NpcHairNames
