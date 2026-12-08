#pragma once
#include "PCH.h"

namespace OS::LoreModule {
    void Init();  // kDataLoaded: resolve the ESP + forms, register the equip sink
    void OnPostLoadGame();  // reclaim the retired note; ask for a stock check

    [[nodiscard]] bool Available();     // ESP + forms resolved
    [[nodiscard]] bool HasSeamstone();  // the player carries a Seamstone

    // Whether the Seamstone requirement is in force at all: the setting is on and the ESP that supplies the stone is
    // actually loaded
    [[nodiscard]] bool RequirementActive();

    // Whether the player may open the editor under that requirement. Always
    // true when the requirement is not active.
    [[nodiscard]] bool GateSatisfied();

    // The Seamstone base form, or null in pure-UI mode
    [[nodiscard]] RE::TESObjectMISC* Stone();
}  // namespace OS::LoreModule
