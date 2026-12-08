#pragma once

#include "NpcAssignments.h"  // NpcKey

#include <optional>
#include <string>

namespace OS {
    // A base NPC's load-order-independent key, or nullopt when it has none
    [[nodiscard]] inline std::optional<NpcKey> NpcKeyFor(RE::TESNPC* a_base) {
        if (!a_base) {
            return std::nullopt;
        }
        auto* file = a_base->GetFile(0);
        if (!file) {
            return std::nullopt;
        }
        return NpcKey{ std::string{ file->GetFilename() }, a_base->GetLocalFormID() };
    }
}  // namespace OS
