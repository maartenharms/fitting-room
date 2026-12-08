#pragma once

namespace OS::SettingsUI {
    // The settings page, a tool in FLICK's sidebar. Register() connects to FLICK
    // and loads the hotkeys, so it runs at kDataLoaded before Settings::Load()
    void Register();

    void DrawPanel();
    void SetWindowOpen(bool a_open);
    [[nodiscard]] bool IsWindowOpen();
}  // namespace OS::SettingsUI
