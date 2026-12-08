#pragma once
#include "PCH.h"

namespace OS::ItemCardCharge {
    // Spike: put a charge meter on the Seamstone's vanilla item card
    void Install();

    [[nodiscard]] bool Installed();
}  // namespace OS::ItemCardCharge
