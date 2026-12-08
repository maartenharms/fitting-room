#pragma once

#include "JsonCodec.h"  // Outfit.h (DyeChannel) + the shared RRGGBB colour rule

#include <json/json.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace OS {
    // A named set of colours, reusable across outfits and characters
    struct DyeScheme {
        std::string             name;
        std::vector<DyeChannel> colours;
    };

    namespace DyeSchemes {
        [[nodiscard]] Json::Value ToJson(const DyeScheme& a_scheme);

        bool FromJson(const Json::Value& a_json, DyeScheme& a_out);

        // The file a scheme's name maps to
        [[nodiscard]] std::string FileNameFor(std::string_view a_name);

        void Load();

        // Consistent copy for the render thread (the editor draw loop).
        [[nodiscard]] std::vector<DyeScheme> Snapshot();
        [[nodiscard]] std::size_t            Count();

        [[nodiscard]] bool Save(const DyeScheme& a_scheme);

        // Delete one scheme by name. False when it was not there.
        [[nodiscard]] bool Remove(std::string_view a_name);
    }  // namespace DyeSchemes
}  // namespace OS
