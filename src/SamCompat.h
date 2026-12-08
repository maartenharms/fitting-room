#pragma once

#include "PCH.h"

#include "Settings.h"

namespace OS::SamCompat {
    // True while Screen Archer Menu's Scaleform menu is open
    [[nodiscard]] inline bool IsMenuOpen() {
        auto*       ui   = RE::UI::GetSingleton();
        const auto& name = Settings::GetSingleton().samMenuName;
        return ui && !name.empty() && ui->IsMenuOpen(name);
    }

    void Register();

    // Put the Escape guard back at the front of MenuControls' handler list
    void ArmEscapeGuard();
}  // namespace OS::SamCompat
