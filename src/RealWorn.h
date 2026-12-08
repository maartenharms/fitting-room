#pragma once

#include "PCH.h"

#include <cstdint>

namespace OS {
    struct RealWorn {
        RE::TESObjectARMO* armo[32]{};
        std::uint32_t      coverage{ 0 };
    };

    // One walk over the actor's worn inventory
    [[nodiscard]] inline RealWorn SnapshotRealWorn(RE::InventoryChanges* a_changes) {
        RealWorn r;
        if (!a_changes || !a_changes->entryList) {
            return r;
        }
        for (auto* entry : *a_changes->entryList) {
            if (!entry || !entry->object || !entry->object->IsArmor() || !entry->IsWorn()) {
                continue;
            }
            auto* armo = entry->object->As<RE::TESObjectARMO>();
            if (!armo) {
                continue;
            }
            const auto mask = armo->GetSlotMask().underlying();
            r.coverage |= mask;
            for (std::uint32_t bit = 0; bit < 32; ++bit) {
                if (((mask >> bit) & 1u) && !r.armo[bit]) {
                    // First worn ARMO seen wins the slot
                    r.armo[bit] = armo;
                }
            }
        }
        return r;
    }
}  // namespace OS
