#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace OS::BodyMorphData {
    // One slider's displacement list. Sparse: only the vertices it moves.
    struct DeltaSet {
        std::vector<std::uint16_t>        indices;
        std::vector<std::array<float, 3>> deltas;
    };

    using DeltaSets = std::unordered_map<std::string, DeltaSet>;

    // A delta set is addressed by its file and its name, never the name alone
    [[nodiscard]] std::string DeltaKey(std::string a_osdFile,
                                       const std::string& a_setName);

    // What a slider set's .osp says about one slider, which is what decides
    // how a preset's 0..1 value becomes a multiplier.
    struct SliderRule {
        std::string dataName;          // the <Data> set this slider drives
        float       small{ 0.0f };     // the .osp's own defaults, in 0..100
        float       big{ 0.0f };
        bool        invert{ false };
        bool        zap{ false };      // a toggle that deletes geometry, never morphs
        bool        uv{ false };       // moves texture coordinates, not vertices
    };

    // A preset names only what it changes, so a slider the preset never mentions takes the .osp's own default rather
    // than zero
    [[nodiscard]] inline float SliderWeight(const SliderRule& a_rule, bool a_named,
                                            float a_value, float a_weight01 = 1.0f) {
        const float dflt =
            (a_rule.small + (a_rule.big - a_rule.small) * a_weight01) / 100.0f;
        float t = a_named ? a_value : dflt;
        if (a_rule.invert) {
            t = 1.0f - t;
        }
        return t;
    }

    // One slider's value at a character's weight, 0..1 out of the preset's own 0..100 pair
    [[nodiscard]] inline float ValueAtWeight(float a_small, float a_big,
                                             float a_weight01) {
        return (a_small + (a_big - a_small) * a_weight01) / 100.0f;
    }

    // The card's weight is snapped and the picture is drawn at the snapped value, not at the exact one
    inline constexpr float kWeightStep01 = 0.05f;  // 5 of the game's 0..100

    [[nodiscard]] inline float SnapWeight(float a_weight01) {
        const float clamped =
            a_weight01 < 0.0f ? 0.0f : (a_weight01 > 1.0f ? 1.0f : a_weight01);
        return std::round(clamped / kWeightStep01) * kWeightStep01;
    }

    // zap and uv sliders are not shape
    [[nodiscard]] inline bool SliderMovesVertices(const SliderRule& a_rule) {
        return !a_rule.zap && !a_rule.uv && !a_rule.dataName.empty();
    }

    using SliderRules  = std::unordered_map<std::string, SliderRule>;  // by slider name
    using SliderValues = std::unordered_map<std::string, float>;       // 0..1, what a preset named

    // Every slider folded into one displacement per vertex, dense and indexed by the SHAPE's vertex index
    [[nodiscard]] std::vector<std::array<float, 3>> Accumulate(
        const DeltaSets& a_sets, const SliderRules& a_rules,
        const SliderValues& a_values, std::size_t a_vertexCount,
        float a_weight01 = 1.0f);

    // What a body card puts in SceneIdentity::editorId, which is already part of the disk key
    [[nodiscard]] std::string CardIdentity(std::string_view    a_presetName,
                                           const SliderValues& a_values,
                                           float               a_weight01 = 1.0f,
                                           std::string_view    a_setName  = {});

    // Parse a whole .osd
    [[nodiscard]] bool Parse(const std::byte* a_data, std::size_t a_size, DeltaSets& a_out);

    [[nodiscard]] bool ParseFile(const std::string& a_path, DeltaSets& a_out);

    [[nodiscard]] bool ParseTri(const std::byte* a_data, std::size_t a_size,
                                DeltaSets& a_out, std::string* a_shapeName = nullptr);

    [[nodiscard]] bool ParseTriFile(const std::string& a_path, DeltaSets& a_out,
                                    std::string* a_shapeName = nullptr);
}  // namespace OS::BodyMorphData
