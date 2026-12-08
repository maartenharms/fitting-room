#pragma once

#include <cstdint>

// What committing an outfit costs, split out of Settings.h so a test can reach it
namespace OS {
    // A mode, and bUseGold is not REPURPOSED into it
    enum class CostMode : std::uint32_t {
        kFree   = 0,  // nothing is billed
        kGold   = 1,
        kCharge = 2,  // the Seamstone's charge, iChargePerSlot per changed slot
    };

    // An unrecognised value falls back to gold, not to free
    [[nodiscard]] constexpr CostMode CostModeFrom(long a_raw) {
        switch (a_raw) {
            case 0:
                return CostMode::kFree;
            case 2:
                return CostMode::kCharge;
            default:
                return CostMode::kGold;
        }
    }
}  // namespace OS
