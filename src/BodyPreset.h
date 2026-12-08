#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace OS {
    enum class BodySex : std::uint8_t {
        kUnknown,
        kFemale,
        kMale,
    };

    enum class BodyFamily : std::uint8_t {
        kUnknown,
        k3BA,
        kUBE,
        kHIMBO,
        kGenericV1,
        // Appended, and it has to stay appended
        kCBBE,
    };

    // How much lift an outfit asks the body for
    enum class PushUpMode : std::uint8_t {
        kNone = 0,
        kSubtle = 1,
        kFull = 2,
    };

    struct BodySliderValue {
        std::string name;
        std::string displayName;
        std::string category{ "Other" };
        float       smallValue{ 0.0f };
        float       bigValue{ 0.0f };

        friend bool operator==(const BodySliderValue&, const BodySliderValue&) = default;
    };

    struct BodyPreset {
        static constexpr std::uint32_t kSchemaVersion = 1;

        std::uint32_t                version{ kSchemaVersion };
        std::string                  id;
        std::string                  name;
        BodySex                     sex{ BodySex::kUnknown };
        BodyFamily                  family{ BodyFamily::kUnknown };
        std::string                  sourceSet;
        std::string                  sourcePreset;
        std::vector<std::string>     groups;
        std::vector<BodySliderValue> sliders;

        friend bool operator==(const BodyPreset&, const BodyPreset&) = default;
    };

    [[nodiscard]] inline const char* BodySexName(BodySex a_sex) {
        switch (a_sex) {
            case BodySex::kFemale: return "Female";
            case BodySex::kMale: return "Male";
            case BodySex::kUnknown: return "Unknown";
        }
        return "Unknown";
    }

    [[nodiscard]] inline std::string_view BodySexId(BodySex a_sex) {
        switch (a_sex) {
            case BodySex::kFemale: return "female";
            case BodySex::kMale: return "male";
            case BodySex::kUnknown: return "unknown";
        }
        return "unknown";
    }

    [[nodiscard]] inline BodySex BodySexFromId(std::string_view a_id) {
        if (a_id == "female") return BodySex::kFemale;
        if (a_id == "male") return BodySex::kMale;
        return BodySex::kUnknown;
    }

    // Exposed so there is exactly one of these, and it lives in the header so the suite can reach it
    [[nodiscard]] inline BodyFamily FamilyFromSetSignature(std::string_view a_signature) {
        std::string lower{ a_signature };
        for (auto& c : lower) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        if (lower.find("himbo") != std::string::npos) return BodyFamily::kHIMBO;
        if (lower.find("ube") != std::string::npos) return BodyFamily::kUBE;
        if (lower.find("3ba") != std::string::npos ||
            lower.find("3bbb") != std::string::npos) {
            return BodyFamily::k3BA;
        }
        if (lower.find("cbbe") != std::string::npos) return BodyFamily::kCBBE;
        return BodyFamily::kGenericV1;
    }

    [[nodiscard]] inline const char* BodyFamilyName(BodyFamily a_family) {
        switch (a_family) {
            case BodyFamily::k3BA: return "3BA";
            case BodyFamily::kUBE: return "UBE";
            case BodyFamily::kHIMBO: return "HIMBO";
            case BodyFamily::kCBBE: return "CBBE";
            case BodyFamily::kGenericV1: return "Other";
            case BodyFamily::kUnknown: return "Unknown";
        }
        return "Unknown";
    }

    [[nodiscard]] inline std::string_view BodyFamilyId(BodyFamily a_family) {
        switch (a_family) {
            case BodyFamily::k3BA: return "3ba";
            case BodyFamily::kUBE: return "ube";
            case BodyFamily::kHIMBO: return "himbo";
            case BodyFamily::kCBBE: return "cbbe";
            case BodyFamily::kGenericV1: return "generic-v1";
            case BodyFamily::kUnknown: return "unknown";
        }
        return "unknown";
    }

    [[nodiscard]] inline BodyFamily BodyFamilyFromId(std::string_view a_id) {
        if (a_id == "3ba") return BodyFamily::k3BA;
        if (a_id == "ube") return BodyFamily::kUBE;
        if (a_id == "himbo") return BodyFamily::kHIMBO;
        if (a_id == "cbbe") return BodyFamily::kCBBE;
        if (a_id == "generic-v1") return BodyFamily::kGenericV1;
        return BodyFamily::kUnknown;
    }

    [[nodiscard]] inline bool BodyPresetApplicable(const BodyPreset& a_preset) {
        if (a_preset.id.empty() || a_preset.name.empty() || a_preset.sourceSet.empty() ||
            a_preset.sex == BodySex::kUnknown ||
            a_preset.family == BodyFamily::kUnknown || a_preset.sliders.empty()) {
            return false;
        }
        return std::ranges::all_of(a_preset.sliders, [](const BodySliderValue& a_slider) {
            return !a_slider.name.empty() && std::isfinite(a_slider.smallValue) &&
                   std::isfinite(a_slider.bigValue);
        });
    }

    [[nodiscard]] inline bool BodySexCompatible(BodySex a_preset, bool a_actorFemale) {
        return a_preset != BodySex::kUnknown &&
               ((a_preset == BodySex::kFemale) == a_actorFemale);
    }

    // ---- does this preset suit the body the character is actually on? -------

    // The body a character is wearing, as far as it could be worked out
    struct BuiltBody {
        // The mesh is the real answer and the other two are the fallback
        std::string meshKey;    // a BodyMeshKey, "" if not worked out
        std::string sourceSet;  // the BodySlide slider set, "" if not worked out
        BodyFamily  family{ BodyFamily::kUnknown };

        [[nodiscard]] bool Known() const {
            return !meshKey.empty() || !sourceSet.empty() ||
                   family != BodyFamily::kUnknown;
        }

        friend bool operator==(const BuiltBody&, const BuiltBody&) = default;
    };

    [[nodiscard]] inline bool BodySetNameEqual(std::string_view a_left,
                                               std::string_view a_right) {
        return std::ranges::equal(a_left, a_right, [](char a_l, char a_r) {
            return std::tolower(static_cast<unsigned char>(a_l)) ==
                   std::tolower(static_cast<unsigned char>(a_r));
        });
    }

    // This fails open at every unknown and that is the whole design
    [[nodiscard]] inline bool BodyFitCompatible(std::string_view a_presetSet,
                                                BodyFamily       a_presetFamily,
                                                std::string_view a_presetMesh,
                                                const BuiltBody& a_built) {
        if (!a_built.Known()) {
            return true;
        }
        // A different mesh proves a misfit
        if (!a_presetMesh.empty() && !a_built.meshKey.empty() &&
            a_presetMesh != a_built.meshKey) {
            return false;
        }
        if (!a_presetSet.empty() && !a_built.sourceSet.empty() &&
            BodySetNameEqual(a_presetSet, a_built.sourceSet)) {
            return true;
        }
        if (a_presetFamily == BodyFamily::kUnknown ||
            a_built.family == BodyFamily::kUnknown ||
            a_presetFamily == BodyFamily::kGenericV1 ||
            a_built.family == BodyFamily::kGenericV1) {
            return true;
        }
        return a_presetFamily == a_built.family;
    }

    [[nodiscard]] inline bool BodyFitCompatible(std::string_view a_presetSet,
                                                BodyFamily       a_presetFamily,
                                                const BuiltBody& a_built) {
        return BodyFitCompatible(a_presetSet, a_presetFamily, {}, a_built);
    }

    // A BodyPreset carries no mesh of its own, on purpose: it is written to disk and the mesh is a property of the
    // install, not of the preset
    [[nodiscard]] inline bool BodyFitCompatible(const BodyPreset& a_preset,
                                                const BuiltBody&  a_built) {
        return BodyFitCompatible(a_preset.sourceSet, a_preset.family, {}, a_built);
    }

    [[nodiscard]] inline bool BodyFitCompatible(const BodyPreset& a_preset,
                                                std::string_view  a_presetMesh,
                                                const BuiltBody&  a_built) {
        return BodyFitCompatible(a_preset.sourceSet, a_preset.family, a_presetMesh,
                                 a_built);
    }
}  // namespace OS
