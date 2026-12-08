#pragma once

#include <string>
#include <vector>

namespace OS::DyeUnlockCard {
    // Register the window. Once, at kDataLoaded, after SettingsUI::Register
    // (which is what calls FUCK::Connect).
    void Register();

    // Announce colours that were just earned, by palette id
    void Announce(const std::vector<std::string>& a_ids);

    void Arm();
    [[nodiscard]] bool Armed();

    // Drop every card and disarm
    void Forget();

    // Re-read dwell, stack height and the on/off switch from the INI. Called at
    // startup and whenever the settings panel commits.
    void ApplySettings();

    void Preview();
}  // namespace OS::DyeUnlockCard
