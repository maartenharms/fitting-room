#pragma once

#include <cstdint>

namespace OS::CbpcArmorClass {
    enum class Support : std::uint8_t { kUnknown, kPresent, kAbsent };

    [[nodiscard]] Support SupportState();

    // Register the equip sink. kDataLoaded.
    void Install();

    // Re-derive whether the shown chest should own the bounce read and dispatch ApplyBounceInterpolation on a change
    void AssertPlayer();

    void Reassert();
}  // namespace OS::CbpcArmorClass
