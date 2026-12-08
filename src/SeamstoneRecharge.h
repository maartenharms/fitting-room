#pragma once
#include "PCH.h"

namespace OS::SeamstoneRecharge {
    // Let Skyrim's own soul-gem recharge fill the Seamstone, without writing anything to anybody's save
    void Install();

    [[nodiscard]] bool Installed();
}  // namespace OS::SeamstoneRecharge
