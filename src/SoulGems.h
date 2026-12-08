#pragma once
#include "PCH.h"

#include <cstdint>
#include <vector>

#include "SeamstoneCharge.h"

namespace OS::SoulGems {
    // One size of gem the player is carrying, and how many.
    struct Held {
        SeamstoneCharge::SoulSize size{ SeamstoneCharge::SoulSize::kNone };
        std::uint32_t             count{ 0 };
    };

    [[nodiscard]] std::vector<Held> Available();

    [[nodiscard]] bool ConsumeOne(SeamstoneCharge::SoulSize a_size);

    // The display name for a size, for the refill list
    [[nodiscard]] const char* Name(SeamstoneCharge::SoulSize a_size);

    // The size as the player reads it, from the translation files. Name() stays English for the log
    [[nodiscard]] const char* DisplayName(SeamstoneCharge::SoulSize a_size);
}  // namespace OS::SoulGems
