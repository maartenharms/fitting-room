#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace OS::RecentMods {
    // kDataLoaded, before StyleCatalog::Build(): load last launch's plugin set.
    void LoadAtStartup();

    // Was this plugin absent last launch? Always false on the first run (no
    // baseline to diff against). Queried per style during Build().
    [[nodiscard]] bool IsNewPlugin(std::string_view a_plugin);

    // Persist this launch's plugin set (the sources that have styles) as the new baseline, so today's "new" plugins are
    // known next launch
    void CommitSeen(const std::vector<std::string>& a_plugins);

    [[nodiscard]] std::size_t NewCount();
}  // namespace OS::RecentMods
