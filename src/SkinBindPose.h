#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace OS::SkinBindPose {
    // A NiTransform without the engine: row-major 3x3, translation, uniform scale.
    struct Transform {
        std::array<float, 9> rotate{ 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
        std::array<float, 3> translate{ 0.0f, 0.0f, 0.0f };
        float                scale{ 1.0f };
    };

    [[nodiscard]] inline Transform Compose(const Transform& a_outer,
                                           const Transform& a_inner) {
        Transform out{};
        for (std::size_t r = 0; r < 3; ++r) {
            for (std::size_t c = 0; c < 3; ++c) {
                float sum = 0.0f;
                for (std::size_t k = 0; k < 3; ++k) {
                    sum += a_outer.rotate[r * 3 + k] * a_inner.rotate[k * 3 + c];
                }
                out.rotate[r * 3 + c] = sum;
            }
        }
        for (std::size_t r = 0; r < 3; ++r) {
            float sum = 0.0f;
            for (std::size_t k = 0; k < 3; ++k) {
                sum += a_outer.rotate[r * 3 + k] * (a_outer.scale * a_inner.translate[k]);
            }
            out.translate[r] = sum + a_outer.translate[r];
        }
        out.scale = a_outer.scale * a_inner.scale;
        return out;
    }

    inline constexpr float kRotationEpsilon    = 0.01f;
    inline constexpr float kTranslationEpsilon = 0.50f;

    // How far the per-bone products disagree with each other. Returned as the pair
    // rather than one number so a log line can say which kind of disagreement.
    struct Disagreement {
        float rotation{ 0.0f };
        float translation{ 0.0f };
    };

    [[nodiscard]] inline Disagreement SpreadOf(std::span<const Transform> a_perBone) {
        Disagreement out{};
        if (a_perBone.size() < 2) {
            return out;
        }
        const auto& first = a_perBone.front();
        for (const auto& t : a_perBone.subspan(1)) {
            for (std::size_t i = 0; i < 9; ++i) {
                out.rotation =
                    (std::max)(out.rotation, std::fabs(t.rotate[i] - first.rotate[i]));
            }
            out.rotation = (std::max)(out.rotation, std::fabs(t.scale - first.scale));
            for (std::size_t i = 0; i < 3; ++i) {
                out.translation = (std::max)(
                    out.translation, std::fabs(t.translate[i] - first.translate[i]));
            }
        }
        return out;
    }

    [[nodiscard]] inline bool IsIdentity(const Transform& a_xf) {
        for (std::size_t i = 0; i < 9; ++i) {
            const float want = (i == 0 || i == 4 || i == 8) ? 1.0f : 0.0f;
            if (std::fabs(a_xf.rotate[i] - want) > kRotationEpsilon) {
                return false;
            }
        }
        if (std::fabs(a_xf.scale - 1.0f) > kRotationEpsilon) {
            return false;
        }
        for (std::size_t i = 0; i < 3; ++i) {
            // A tighter bar than kTranslationEpsilon on purpose
            if (std::fabs(a_xf.translate[i]) > 0.01f) {
                return false;
            }
        }
        return true;
    }

    enum class Verdict : std::uint8_t {
        kNoSkin,    // nothing to read: not skinned, or no bones resolved
        kAlready,   // the product is the identity, so the vertices are already right
        kApply,     // one rigid correction, agreed by every bone
        kPosed,     // the bones disagree, so no single correction is right
    };

    struct Decision {
        Verdict      verdict{ Verdict::kNoSkin };
        Transform    correction{};
        Disagreement spread{};
        std::size_t  bones{ 0 };
    };

    [[nodiscard]] inline Decision Decide(std::span<const Transform> a_perBone) {
        Decision out{};
        out.bones = a_perBone.size();
        if (a_perBone.empty()) {
            out.verdict = Verdict::kNoSkin;
            return out;
        }
        out.spread     = SpreadOf(a_perBone);
        out.correction = a_perBone.front();
        if (out.spread.rotation > kRotationEpsilon ||
            out.spread.translation > kTranslationEpsilon) {
            out.verdict = Verdict::kPosed;
            return out;
        }
        out.verdict = IsIdentity(out.correction) ? Verdict::kAlready : Verdict::kApply;
        return out;
    }

    [[nodiscard]] inline const char* NameOf(Verdict a_verdict) {
        switch (a_verdict) {
        case Verdict::kNoSkin:  return "no-skin";
        case Verdict::kAlready: return "already-bound";
        case Verdict::kApply:   return "apply";
        case Verdict::kPosed:   return "posed";
        default:                return "?";
        }
    }
}
