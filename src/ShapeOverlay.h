#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The Shape overlay: node scales laid over a character, per character
namespace OS::ShapeOverlay {
    // Our key inside RaceMenu's transform store, matching the idiom RaceMenuMorphApi already uses for body morphs
    inline constexpr const char* kOwnedKey = "FittingRoom.Shape";

    // A scale of exactly this is "not adjusted" and is never written.
    inline constexpr float kDefaultScale = 1.0f;

    inline constexpr float kDefaultEpsilon = 0.0005f;

    enum class Group : std::uint8_t {
        kHeadNeck = 0,
        kTorso    = 1,
        kArms     = 2,
        kLegs     = 3,
    };

    [[nodiscard]] inline constexpr const char* GroupLabel(Group a_group) {
        switch (a_group) {
            case Group::kHeadNeck: return "Head and neck";
            case Group::kTorso:    return "Torso";
            case Group::kArms:     return "Arms";
            case Group::kLegs:     return "Legs";
        }
        return "";
    }

    struct Slider {
        const char* id;       // stable across renames, used in logs
        const char* label;    // the English, and the fallback if a key is missing
        const char* key;      // "$MFR_Shape_..." as the translations file spells it
        Group       group;
        const char* bones[2]; // second is nullptr for the unpaired ones
        float       minScale;
        float       maxScale;
    };

    // Clamps are per control and not global
    inline constexpr Slider kSliders[] = {
        { "head", "Head size", "$MFR_Shape_Head", Group::kHeadNeck,
          { "NPC Head [Head]", nullptr },                        0.90f, 1.10f },
        { "neck", "Neck", "$MFR_Shape_Neck", Group::kHeadNeck,
          { "NPC Neck [Neck]", nullptr },                        0.90f, 1.10f },

        { "chest", "Chest", "$MFR_Shape_Chest", Group::kTorso,
          { "NPC Spine2 [Spn2]", nullptr },                      0.92f, 1.08f },
        { "waist", "Waist", "$MFR_Shape_Waist", Group::kTorso,
          { "NPC Spine1 [Spn1]", nullptr },                      0.92f, 1.08f },
        { "shoulders", "Shoulders", "$MFR_Shape_Shoulders", Group::kTorso,
          { "NPC L Clavicle [LClv]", "NPC R Clavicle [RClv]" },   0.90f, 1.10f },

        { "arms", "Arms", "$MFR_Shape_Arms", Group::kArms,
          { "NPC L UpperArm [LUar]", "NPC R UpperArm [RUar]" },   0.90f, 1.10f },
        { "forearms", "Forearms", "$MFR_Shape_Forearms", Group::kArms,
          { "NPC L Forearm [LLar]", "NPC R Forearm [RLar]" },     0.90f, 1.10f },
        { "hands", "Hands", "$MFR_Shape_Hands", Group::kArms,
          { "NPC L Hand [LHnd]", "NPC R Hand [RHnd]" },           0.85f, 1.15f },

        { "thighs", "Thighs", "$MFR_Shape_Thighs", Group::kLegs,
          { "NPC L Thigh [LThg]", "NPC R Thigh [RThg]" },         0.90f, 1.10f },
        { "calves", "Calves", "$MFR_Shape_Calves", Group::kLegs,
          { "NPC L Calf [LClf]", "NPC R Calf [RClf]" },           0.90f, 1.10f },
        { "feet", "Feet", "$MFR_Shape_Feet", Group::kLegs,
          { "NPC L Foot [Lft ]", "NPC R Foot [Rft ]" },           0.85f, 1.15f },
    };

    inline constexpr std::size_t kSliderCount = sizeof(kSliders) / sizeof(kSliders[0]);

    // Every value the page holds, in kSliders order
    using Values = std::vector<float>;

    [[nodiscard]] inline Values DefaultValues() {
        return Values(kSliderCount, kDefaultScale);
    }

    [[nodiscard]] inline constexpr bool IsDefault(float a_scale) {
        const float d = a_scale - kDefaultScale;
        return (d < 0.0f ? -d : d) <= kDefaultEpsilon;
    }

    [[nodiscard]] inline constexpr float Clamp(const Slider& a_slider, float a_scale) {
        if (a_scale < a_slider.minScale) {
            return a_slider.minScale;
        }
        if (a_scale > a_slider.maxScale) {
            return a_slider.maxScale;
        }
        return a_scale;
    }

    // One bone's worth of work for the engine boundary to carry out. remove is not "write 1.0"
    struct Adjustment {
        std::string bone;
        float       scale{ kDefaultScale };
        bool        remove{ false };
    };

    // What one control's bones need, which is what a slider drag pushes
    [[nodiscard]] inline std::vector<Adjustment> PlanFor(std::size_t a_index,
                                                         float       a_scale) {
        std::vector<Adjustment> plan;
        if (a_index >= kSliderCount) {
            return plan;
        }
        const auto& slider = kSliders[a_index];
        const bool  drop   = IsDefault(a_scale);
        const float scale  = Clamp(slider, a_scale);
        for (const char* bone : slider.bones) {
            if (!bone) {
                continue;
            }
            Adjustment adj;
            adj.bone   = bone;
            adj.scale  = drop ? kDefaultScale : scale;
            adj.remove = drop;
            plan.push_back(std::move(adj));
        }
        return plan;
    }

    // What to push for a complete set of values
    [[nodiscard]] inline std::vector<Adjustment> BuildPlan(const Values& a_values) {
        std::vector<Adjustment> plan;
        plan.reserve(kSliderCount * 2);
        for (std::size_t i = 0; i < kSliderCount; ++i) {
            const float raw = i < a_values.size() ? a_values[i] : kDefaultScale;
            for (auto& adj : PlanFor(i, raw)) {
                plan.push_back(std::move(adj));
            }
        }
        return plan;
    }

    // Whether anything on the page differs from an untouched character. Drives
    // the reset control and the "this character is unshaped" line.
    [[nodiscard]] inline bool AnyAdjusted(const Values& a_values) {
        for (std::size_t i = 0; i < kSliderCount && i < a_values.size(); ++i) {
            if (!IsDefault(a_values[i])) {
                return true;
            }
        }
        return false;
    }

    // What one bone reported back, as the engine boundary read it.
    struct Reading {
        std::string bone;
        float       scale{ kDefaultScale };
        bool        present{ false };  // an override under our key exists
    };

    // Rebuild the page's values from what is actually on the character
    [[nodiscard]] inline Values ReadBack(const std::vector<Reading>& a_readings) {
        Values values = DefaultValues();
        for (std::size_t i = 0; i < kSliderCount; ++i) {
            const auto& slider = kSliders[i];
            for (const char* bone : slider.bones) {
                if (!bone) {
                    continue;
                }
                bool found = false;
                for (const auto& r : a_readings) {
                    if (r.present && r.bone == bone) {
                        values[i] = Clamp(slider, r.scale);
                        found     = true;
                        break;
                    }
                }
                if (found) {
                    break;  // the left side answered; the right is only a fallback
                }
            }
        }
        return values;
    }
}  // namespace OS::ShapeOverlay
