#include "Diagnostics.h"

#include <wchar.h>  // _wcsicmp: the name compare that cannot throw
#include <filesystem>
#include <string>
#include <vector>

namespace OS::Diagnostics {
    void WarnOnConflicts() {
        struct Conflict {
            const wchar_t* wide;
            const char*    narrow;
        };
        static constexpr Conflict kConflicting[]{
            { L"SkyrimOutfitSystemSE.dll", "SkyrimOutfitSystemSE.dll" },
            { L"SkyrimOutfitEquipmentSystemNG.dll", "SkyrimOutfitEquipmentSystemNG.dll" },
            { L"SkyrimVanitySystem.dll", "SkyrimVanitySystem.dll" },
        };

        std::error_code                 ec;
        std::filesystem::directory_iterator it{ "Data/SKSE/Plugins", ec };
        if (ec) {
            return;
        }
        const std::filesystem::directory_iterator end{};
        std::vector<std::string>                   found;
        for (; it != end; it.increment(ec)) {
            if (ec) {
                return;
            }
            const std::wstring name = it->path().filename().native();
            for (const auto& candidate : kConflicting) {
                if (_wcsicmp(name.c_str(), candidate.wide) == 0) {
                    found.push_back(candidate.narrow);
                }
            }
        }
        if (found.empty()) {
            return;
        }
        std::string list;
        for (const auto& f : found) {
            if (!list.empty()) {
                list += ", ";
            }
            list += f;
        }
        spdlog::warn("CONFLICT: these plugins override worn-armor rendering too: {}. "
                     "Expect visual glitches. Use only one.",
                     list);
        const std::string msg = "Fitting Room detected a conflicting mod:\n\n" + list +
                                "\n\nBoth change how worn armor is rendered. Please use only one.";
        RE::DebugMessageBox(msg.c_str());
    }
}  // namespace OS::Diagnostics
