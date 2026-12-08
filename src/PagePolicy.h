#pragma once

#include "EditorGate.h"  // PaneMode

#include <optional>
#include <span>

namespace OS::PagePolicy {
    // EditorGate owns the enum and keeps it engine-free so its own suite can run
    using PaneMode = EditorGate::PaneMode;

    // The player's choice, one flag per page
    struct Visibility {
        bool styles{ true };
        bool presets{ true };
        bool dye{ true };
        bool rules{ true };
        bool bodies{ true };
        bool shape{ true };
        bool overlays{ true };
        bool looks{ true };

        friend bool operator==(const Visibility&, const Visibility&) = default;
    };

    [[nodiscard]] constexpr bool Wanted(const Visibility& a_v, PaneMode a_mode) {
        switch (a_mode) {
            case PaneMode::kStyles:     return a_v.styles;
            case PaneMode::kPresets:    return a_v.presets;
            case PaneMode::kDye:        return a_v.dye;
            case PaneMode::kRules:      return a_v.rules;
            case PaneMode::kBodyStudio: return a_v.bodies;
            case PaneMode::kShape:      return a_v.shape;
            case PaneMode::kOverlays:   return a_v.overlays;
            case PaneMode::kProfiles:   return a_v.looks;
        }
        // A pane this file has not been taught about is wanted
        return true;
    }

    // How many pages the player has asked for
    [[nodiscard]] constexpr int WantedCount(const Visibility& a_v) {
        int n = 0;
        for (const auto m : { PaneMode::kStyles, PaneMode::kPresets, PaneMode::kDye,
                              PaneMode::kRules, PaneMode::kBodyStudio, PaneMode::kShape,
                              PaneMode::kOverlays, PaneMode::kProfiles }) {
            if (Wanted(a_v, m)) {
                ++n;
            }
        }
        return n;
    }

    // Put Styles back when the player has turned every page off
    inline bool EnsureAtLeastOne(Visibility& a_v) {
        if (WantedCount(a_v) != 0) {
            return false;
        }
        a_v.styles = true;
        return true;
    }

    [[nodiscard]] inline std::optional<PaneMode> Correction(std::span<const PaneMode> a_drawn,
                                                            PaneMode                 a_current) {
        if (a_drawn.empty()) {
            return std::nullopt;
        }
        for (const auto m : a_drawn) {
            if (m == a_current) {
                return std::nullopt;
            }
        }
        return a_drawn.front();
    }
}  // namespace OS::PagePolicy
