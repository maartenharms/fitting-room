#pragma once

#include "BodyPreset.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace OS::CoveredSets {
    // What the catalog knows about one declared slider set.
    struct Candidate {
        std::string_view name;
        BodyFamily       family{ BodyFamily::kUnknown };
        std::string_view outputFile;  // the .osp's <OutputFile>
    };

    // Tokens that mark a set as the covered build of a body
    [[nodiscard]] inline bool NameMarksCovered(std::string_view a_lowerName) {
        for (const auto token : { "nevernude", "never nude", "underwear",
                                  "undies" }) {
            if (a_lowerName.find(token) != std::string_view::npos) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] inline std::string LowerOf(std::string_view a_text) {
        std::string out{ a_text };
        for (auto& c : out) {
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        return out;
    }

    [[nodiscard]] inline std::size_t SharedPrefix(std::string_view a_lhs,
                                                  std::string_view a_rhs) {
        std::size_t n = 0;
        while (n < a_lhs.size() && n < a_rhs.size() && a_lhs[n] == a_rhs[n]) {
            ++n;
        }
        return n;
    }

    // Whether an <OutputFile> names a body rather than a garment
    [[nodiscard]] inline bool OutputIsBody(std::string_view a_outputFile) {
        const auto low = LowerOf(a_outputFile);
        return low.starts_with("femalebody") || low.starts_with("malebody");
    }

    // The best covered body set for a family, with no nude set to compare against
    [[nodiscard]] inline std::string_view BestCoveredForFamily(
        BodyFamily a_family, std::span<const Candidate> a_candidates) {
        if (a_family == BodyFamily::kUnknown) {
            return {};
        }
        std::string_view best;
        bool             bestNever = false;
        for (const auto& cand : a_candidates) {
            if (cand.name.empty() || cand.family != a_family ||
                !OutputIsBody(cand.outputFile)) {
                continue;
            }
            const auto low = LowerOf(cand.name);
            if (!NameMarksCovered(low)) {
                continue;
            }
            const bool never = low.find("nevernude") != std::string::npos ||
                               low.find("never nude") != std::string::npos;
            const bool better =
                best.empty() || (never && !bestNever) ||
                (never == bestNever &&
                 (cand.name.size() < best.size() ||
                  (cand.name.size() == best.size() && cand.name < best)));
            if (better) {
                best      = cand.name;
                bestNever = never;
            }
        }
        return best;
    }

    // The covered sibling of a_nudeSet, or empty when the install has none
    [[nodiscard]] inline std::string_view CoveredSiblingFor(
        std::string_view a_nudeSet, BodyFamily a_family,
        std::string_view a_outputFile, std::span<const Candidate> a_candidates) {
        if (a_nudeSet.empty() || a_outputFile.empty()) {
            return {};
        }
        const auto nudeLower   = LowerOf(a_nudeSet);
        const auto outputLower = LowerOf(a_outputFile);

        std::string_view best;
        std::size_t      bestPrefix = 0;
        bool             bestNever  = false;
        for (const auto& cand : a_candidates) {
            if (cand.name.empty() || cand.name == a_nudeSet ||
                cand.family != a_family) {
                continue;
            }
            if (LowerOf(cand.outputFile) != outputLower) {
                continue;
            }
            const auto candLower = LowerOf(cand.name);
            if (!NameMarksCovered(candLower)) {
                continue;
            }
            const auto prefix = SharedPrefix(nudeLower, candLower);
            const bool never  = candLower.find("nevernude") != std::string::npos ||
                               candLower.find("never nude") != std::string::npos;
            const bool better =
                best.empty() || prefix > bestPrefix ||
                (prefix == bestPrefix &&
                 ((never && !bestNever) ||
                  (never == bestNever &&
                   (cand.name.size() < best.size() ||
                    (cand.name.size() == best.size() && cand.name < best)))));
            if (better) {
                best       = cand.name;
                bestPrefix = prefix;
                bestNever  = never;
            }
        }
        return best;
    }
}  // namespace OS::CoveredSets
