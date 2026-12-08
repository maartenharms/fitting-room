#pragma once

#include <string>
#include <string_view>

namespace OS::HostGuard {
    inline constexpr std::string_view kInventoryMenu = "InventoryMenu";
    inline constexpr std::string_view kMagicMenu     = "MagicMenu";

    // Grid Inventory's own menu
    inline constexpr std::string_view kGridInventoryMenu = "GridInventoryMenu";

    struct Host {
        std::string name;
        bool isSam = false;

        [[nodiscard]] bool Present() const { return !name.empty(); }
    };

    // The pure half: which of the three is hosting, given who is open
    [[nodiscard]] inline Host ClassifyHost(bool a_inventoryOpen, bool a_gridOpen,
                                           bool a_magicOpen, bool a_samOpen,
                                           std::string_view a_samMenuName) {
        if (a_inventoryOpen) {
            return Host{ std::string(kInventoryMenu), false };
        }
        if (a_gridOpen) {
            return Host{ std::string(kGridInventoryMenu), false };
        }
        if (a_magicOpen) {
            return Host{ std::string(kMagicMenu), false };
        }
        if (a_samOpen && !a_samMenuName.empty()) {
            return Host{ std::string(a_samMenuName), true };
        }
        return Host{};
    }

    [[nodiscard]] Host CurrentHost();

    [[nodiscard]] bool HostMenuOpen();

    // Not while riding, a horse or a dragon, as the editor's camera and the mount's controls fight, nor over a menu SPII shows the
    // character in for its own work (a container, a trade, a gift, a bench)
    [[nodiscard]] bool Blocked();

    void Register();

    void OnPreLoadGame();
}  // namespace OS::HostGuard
