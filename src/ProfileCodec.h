#pragma once

#include "BodyPreset.h"
#include "MakeupPlan.h"
#include "Outfit.h"
#include "OverlayPlan.h"

#include <json/json.h>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

// The character profile file codec (the parity spec's section 5): one JSON file per named look under Data/FUCKs/Fitting
// Room/Profiles/
namespace OS::ProfileCodec {
    inline constexpr int kProfileVersion = 1;

    // Whether the profile's jslot is FR's own capture (deleted with the profile) or a file the player exported
    // themselves (never touched)
    enum class FaceSource : std::uint8_t { kCaptured, kReferenced };

    enum class FaceFolder : std::uint8_t { kExported, kPresets };

    struct FaceBlock {
        std::string   jslot;  // CharGen name, no path, no extension
        FaceSource    source{ FaceSource::kReferenced };
        std::uint32_t flags{ 0 };  // RaceMenu ApplyTypes; 0 = face only
        FaceFolder    folder{ FaceFolder::kExported };

        std::optional<HairTint> hairColour{};

        friend bool operator==(const FaceBlock&, const FaceBlock&) = default;
    };

    struct OverlayEntry {
        std::uint32_t           index{ 0 };  // layer index within its location
        OverlayPlan::LayerState state;

        friend bool operator==(const OverlayEntry&, const OverlayEntry&) = default;
    };

    struct OverlaysBlock {
        // Page order (kFace first), indexed by OverlayPlan::Slot(location).
        std::array<std::vector<OverlayEntry>, OverlayPlan::kLocationCount> byLocation;

        friend bool operator==(const OverlaysBlock&, const OverlaysBlock&) = default;
    };

    struct MakeupEntry {
        std::uint32_t          index{ 0 };  // position in the engine tint list
        std::uint32_t          type{ 0 };
        MakeupPlan::LayerState state;

        friend bool operator==(const MakeupEntry&, const MakeupEntry&) = default;
    };

    struct BodyBlock {
        // The OBody preset name, and/or the embedded slider payload
        std::string               obodyPreset;
        std::optional<BodyPreset> custom;

        friend bool operator==(const BodyBlock&, const BodyBlock&) = default;
    };

    struct ShapeBlock {
        std::map<std::string, float> morphs;  // owned-key body morphs
        std::map<std::string, float> scales;  // proportion group id -> factor

        friend bool operator==(const ShapeBlock&, const ShapeBlock&) = default;
    };

    struct SkinBlock {
        // Skin pack folder name
        std::string pack;

        friend bool operator==(const SkinBlock&, const SkinBlock&) = default;
    };

    // Who the look was captured on: the race and sex it assumes
    struct CharacterBlock {
        StyleRefKey race;  // {modName, localFormID}, resolved at read time
        bool        female{ false };

        friend bool operator==(const CharacterBlock&, const CharacterBlock&) = default;
    };

    struct Profile {
        std::string              name;
        std::string              author;
        std::string              description;
        std::vector<std::string> requires_;  // top-level hard gate, author-opted

        std::optional<FaceBlock>                face;
        std::optional<Outfit>                   outfit;
        std::optional<OverlaysBlock>            overlays;
        std::optional<std::vector<MakeupEntry>> makeup;
        std::optional<BodyBlock>                body;
        std::optional<ShapeBlock>               shape;
        std::optional<SkinBlock>                skin;
        std::optional<float>                    weight;  // 0..100
        std::optional<CharacterBlock>           character;

        Json::Value extras{ Json::objectValue };
    };

    struct ProfileParse {
        Profile profile;
        std::vector<std::string> dropped;
        // False when known blocks were present and every one of them failed: such a file is never rewritten, so a
        // broken-but-newer file cannot be flattened into an empty one
        bool rewritable{ true };
    };

    // Parses a profile file's root object
    bool ParseProfile(const Json::Value& a_root, ProfileParse& a_out,
                      std::string& a_error);

    // The exact file ParseProfile accepts, plus the preserved extras.
    [[nodiscard]] Json::Value ProfileToJson(const Profile& a_profile);
}  // namespace OS::ProfileCodec
