#pragma once

#include "Outfit.h"

#include <json/json.h>

#include <string>
#include <vector>

namespace OS::JsonCodec {
    [[nodiscard]] std::string  ColourToHex(const DyeChannel& a_colour);
    [[nodiscard]] DyeChannel   ColourFromHex(const std::string& a_hex);

    [[nodiscard]] Json::Value OutfitToJson(const Outfit& a_outfit);

    // Fills a_out from an outfit object
    bool JsonToOutfit(const Json::Value& a_json, Outfit& a_out);

    struct Preset {
        std::string              name;         // required; the imported outfit's name
        std::string              author;       // optional
        std::string              description;  // optional
        std::vector<std::string> requires_;    // optional; absent plugin = preset skipped
        Outfit                   outfit;
        std::string              file;  // set by the store, not the codec
    };

    inline constexpr int kPresetVersion = 1;

    // Parses a preset file's root object
    bool ParsePreset(const Json::Value& a_root, Preset& a_out, std::string& a_error);

    // The exact file ParsePreset accepts, from a built outfit. a_requires
    // should hold the non-vanilla plugins the outfit's styles reference.
    [[nodiscard]] Json::Value PresetToJson(const Outfit& a_outfit,
                                           const std::string& a_author,
                                           const std::string& a_description,
                                           const std::vector<std::string>& a_requires);

    [[nodiscard]] Json::Value UnsupportedHairToJson(
        const std::vector<StyleRefKey>& a_keys);

    // Skips junk entries; returns false when a_json is not an object or is not schema v2.
    bool JsonToUnsupportedHair(const Json::Value& a_json,
                               std::vector<StyleRefKey>& a_out);
}  // namespace OS::JsonCodec
