#pragma once

#include "PCH.h"

#include "SlotClaims.h"

#include <cstdint>

namespace OS {
    // Every biped slot a style ARMO puts geometry on
    [[nodiscard]] inline std::uint32_t StyleCoverageOf(RE::TESObjectARMO* a_armo) {
        if (!a_armo) {
            return 0;
        }
        auto coverage = a_armo->GetSlotMask().underlying();
        for (auto* arma : a_armo->armorAddons) {
            if (arma) {
                coverage |= arma->GetSlotMask().underlying();
            }
        }
        return coverage;
    }

    // The editor's narrower answer, for row locks and evictions only
    [[nodiscard]] inline std::uint32_t StyleClaimCoverageOf(RE::TESObjectARMO* a_armo,
                                                           std::uint32_t      a_rowBit) {
        if (!a_armo) {
            return 0;
        }
        std::uint32_t armaUnion = 0;
        for (auto* arma : a_armo->armorAddons) {
            if (arma) {
                armaUnion |= arma->GetSlotMask().underlying();
            }
        }
        return ClaimCoverage(a_armo->GetSlotMask().underlying(), armaUnion, a_rowBit);
    }
}  // namespace OS
