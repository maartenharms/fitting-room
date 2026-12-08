#pragma once

#include "PersistenceCodec.h"  // DefaultBodyRecord, the 'DFBD' row shape

#include <cstddef>
#include <vector>

#include <string>
#include <string_view>

namespace RE {
    class Actor;
}

// A character's default body: the preset they wear whenever the outfit they have on does not name one of its own
namespace OS::DefaultBody {
    struct Entry {
        std::string installed;  // an installed OBody preset name
        std::string customId;   // or a Body Studio custom preset's stable id
        [[nodiscard]] bool Empty() const { return installed.empty() && customId.empty(); }
    };

    [[nodiscard]] std::vector<DefaultBodyRecord> Snapshot();
    void Restore(const std::vector<DefaultBodyRecord>& a_rows);
    void ClearAll();
    std::size_t ImportLegacyFile();

    // The default for this actor, or an empty Entry when they have none.
    [[nodiscard]] Entry For(RE::Actor* a_actor);

    // Custom ID wins when both are given, matching RestoreStagedBody's own
    // precedence, so the two cannot disagree about which preset a character has.
    void Set(RE::Actor* a_actor, std::string_view a_installed, std::string_view a_customId);

    // Removing the default falls the character back to their captured baseline, which is exactly what they did before
    // one was ever set
    void Clear(RE::Actor* a_actor);

    [[nodiscard]] bool Has(RE::Actor* a_actor);
}  // namespace OS::DefaultBody
