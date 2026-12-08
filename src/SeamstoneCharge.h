#pragma once

#include <cstdint>

// The Seamstone's price list: what styling costs and what a soul gem is worth
namespace OS::SeamstoneCharge {
    // What a filled soul gem returns to the stone
    enum class SoulSize : std::uint8_t {
        kNone = 0,
        kPetty,
        kLesser,
        kCommon,
        kGreater,
        kGrand,
    };

    [[nodiscard]] constexpr std::uint32_t ValueOf(SoulSize a_size) {
        switch (a_size) {
            case SoulSize::kNone:
                return 0;
            case SoulSize::kPetty:
                return 250;
            case SoulSize::kLesser:
                return 500;
            case SoulSize::kCommon:
                return 1000;
            case SoulSize::kGreater:
                return 2000;
            case SoulSize::kGrand:
                return 3000;
        }
        return 0;
    }

    // What an edit costs
    struct Price {
        std::uint32_t perSlot{ 100 };
        std::uint32_t perDye{ 250 };
        std::uint32_t perLook{ 100 };
    };

    [[nodiscard]] constexpr std::uint32_t CostFor(const Price& a_price,
                                                  std::uint32_t a_slots,
                                                  std::uint32_t a_dyes,
                                                  std::uint32_t a_looks) {
        constexpr std::uint32_t kMax = 0xFFFFFFFFu;
        std::uint64_t total = static_cast<std::uint64_t>(a_price.perSlot) * a_slots +
                              static_cast<std::uint64_t>(a_price.perDye) * a_dyes +
                              static_cast<std::uint64_t>(a_price.perLook) * a_looks;
        return total > kMax ? kMax : static_cast<std::uint32_t>(total);
    }

    [[nodiscard]] constexpr float Fraction(std::uint32_t a_held, std::uint32_t a_capacity) {
        if (a_capacity == 0) {
            return 0.0f;
        }
        const std::uint32_t held = a_held > a_capacity ? a_capacity : a_held;
        return static_cast<float>(held) / static_cast<float>(a_capacity);
    }
}  // namespace OS::SeamstoneCharge
