#pragma once

// Hide the inventory's 3D item preview at the moment it is created, while the editor is open, so it is never drawn
// visible even once
namespace OS::Inventory3DHooks {
    // Install the appender entry detour
    void Install();

    // True when the detour is live
    [[nodiscard]] bool Installed();

    // How many models this has hidden at creation
    [[nodiscard]] std::uint32_t Hidden();
}  // namespace OS::Inventory3DHooks
