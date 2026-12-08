#pragma once

#include <cmath>
#include <cstdint>
#include <span>

// How many times a look's sculpt landed on a built head: none, once or twice
namespace OS::SculptCheck {
    // One sparse sculpt entry, already divided by the file's divisor.
    struct Delta {
        std::uint32_t index{ 0 };
        float         x{ 0.0f };
        float         y{ 0.0f };
        float         z{ 0.0f };
    };

    enum class Verdict : std::uint8_t { kNoData, kZero, kOnce, kTwice, kOther };

    struct Reading {
        Verdict       verdict{ Verdict::kNoData };
        double        k{ 0.0 };         // the fitted scale of the sculpt
        double        residual{ 0.0 };  // |what the fit leaves| over |sculpt|
        double        moved{ 0.0 };     // Σ|after - before|², on the fitted entries
        double        energy{ 0.0 };    // Σ|sculpt|², how much this part has to say
        std::uint32_t used{ 0 };        // entries that joined the fit
    };

    // A scale this close to a whole count is that count.
    inline constexpr double kTolerance = 0.25;
    inline constexpr std::uint32_t kMinEntries = 8;
    inline constexpr double        kMinEnergy  = 1.0e-9;

    // `a_before` and `a_after` are xyz triples, `a_count` vertices each.
    // Entries past the end of the buffers are skipped, not read.
    [[nodiscard]] inline Reading Classify(const float* a_before, const float* a_after,
                                          std::uint32_t          a_count,
                                          std::span<const Delta> a_sculpt) {
        Reading out;
        if (!a_before || !a_after || a_count == 0) {
            return out;
        }
        double ds = 0.0;  // Σ d·s
        double ss = 0.0;  // Σ s·s
        double dd = 0.0;  // Σ d·d
        for (const auto& s : a_sculpt) {
            if (s.index >= a_count) {
                continue;
            }
            const float* const b = a_before + static_cast<std::size_t>(s.index) * 3;
            const float* const a = a_after + static_cast<std::size_t>(s.index) * 3;
            const double d[3] = { double(a[0]) - b[0], double(a[1]) - b[1],
                                  double(a[2]) - b[2] };
            ds += d[0] * s.x + d[1] * s.y + d[2] * s.z;
            ss += double(s.x) * s.x + double(s.y) * s.y + double(s.z) * s.z;
            dd += d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            ++out.used;
        }
        out.moved  = dd;
        out.energy = ss;
        if (out.used < kMinEntries || ss < kMinEnergy) {
            return out;
        }
        out.k = ds / ss;
        // Σ|d - k s|² = dd - k² ss at the least-squares k.
        const double left = dd - out.k * out.k * ss;
        out.residual      = std::sqrt((left > 0.0 ? left : 0.0) / ss);
        if (std::fabs(out.k) < kTolerance) {
            out.verdict = Verdict::kZero;
        } else if (std::fabs(out.k - 1.0) < kTolerance) {
            out.verdict = Verdict::kOnce;
        } else if (std::fabs(out.k - 2.0) < kTolerance) {
            out.verdict = Verdict::kTwice;
        } else {
            out.verdict = Verdict::kOther;
        }
        return out;
    }

    // ---- the decision: did skee leave this look's sculpt off the head? -------
    enum class Decision : std::uint8_t { kNoVerdict, kPresent, kAbsent };

    inline constexpr double kCleanResidual = 0.6;
    inline constexpr double kVoteShare     = 0.01;

    inline constexpr double kMovedEnergy = 1.0e-6;

    [[nodiscard]] inline Decision Decide(std::span<const Reading> a_parts,
                                         bool a_needMovement = false) {
        if (a_needMovement) {
            double moved = 0.0;
            for (const auto& r : a_parts) {
                moved += r.moved;
            }
            if (moved < kMovedEnergy) {
                return Decision::kNoVerdict;
            }
        }
        // A whisper does not get A VETO
        double loudest = 0.0;
        for (const auto& r : a_parts) {
            loudest = r.energy > loudest ? r.energy : loudest;
        }
        std::uint32_t on = 0, off = 0;
        for (const auto& r : a_parts) {
            if (r.verdict == Verdict::kNoData || r.residual > kCleanResidual ||
                r.energy < loudest * kVoteShare) {
                continue;  // no vote
            }
            if (r.verdict == Verdict::kOnce) {
                ++on;
            } else if (r.verdict == Verdict::kZero) {
                ++off;
            } else {
                return Decision::kNoVerdict;  // a clean part reads 2x or other
            }
        }
        if (off > 0 && on == 0) {
            return Decision::kAbsent;
        }
        if (on > 0 && off == 0) {
            return Decision::kPresent;
        }
        return Decision::kNoVerdict;
    }

    // Lays the sculpt onto xyz triples, once. Entries past the end are skipped.
    // Returns how many entries landed.
    inline std::uint32_t Add(float* a_verts, std::uint32_t a_count,
                             std::size_t a_stride, std::span<const Delta> a_sculpt) {
        if (!a_verts || a_stride < 3) {
            return 0;
        }
        std::uint32_t landed = 0;
        for (const auto& s : a_sculpt) {
            if (s.index >= a_count) {
                continue;
            }
            float* const v = a_verts + static_cast<std::size_t>(s.index) * a_stride;
            v[0] += s.x;
            v[1] += s.y;
            v[2] += s.z;
            ++landed;
        }
        return landed;
    }

    [[nodiscard]] inline const char* Label(Verdict a_verdict) {
        switch (a_verdict) {
        case Verdict::kZero:  return "0x";
        case Verdict::kOnce:  return "1x";
        case Verdict::kTwice: return "2x";
        case Verdict::kOther: return "other";
        default:              return "no data";
        }
    }
}  // namespace OS::SculptCheck
