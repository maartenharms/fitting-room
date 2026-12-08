#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// The skins this load order installed and then hid
namespace OS::SkinRivals {
    struct Rival {
        std::string              mod;        // the folder name, as its author spelled it
        std::vector<std::string> relatives;  // the texture paths it supplies

        friend bool operator==(const Rival&, const Rival&) = default;
    };

    struct Snapshot {
        std::vector<Rival> rivals;    // sorted by mod, case folded
        std::string        modsRoot;  // empty when the layout is not Mod Organizer's
        std::string        diagnostic;
        std::uint64_t      generation{ 0 };

        // Whether the scan could run at all
        [[nodiscard]] bool Usable() const { return !modsRoot.empty(); }
    };

    void RequestScan(std::vector<std::string> a_virtualPaths, std::string a_bodyDiffuse);

    [[nodiscard]] std::shared_ptr<const Snapshot> Get();
    [[nodiscard]] bool                            Scanning();

    std::size_t Link(std::string_view a_mod, std::string& a_why);

    // Whether Link has already run for this mod in this session, which is what
    // separates "installed, link it" from "linked, restart to wear".
    [[nodiscard]] bool Linked(std::string_view a_mod);

    // How many hard links Link actually created for this mod in this session, as opposed to finding already there from
    // an earlier one
    [[nodiscard]] std::size_t FreshLinks(std::string_view a_mod);
}  // namespace OS::SkinRivals
