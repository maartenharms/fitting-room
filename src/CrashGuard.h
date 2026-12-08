#pragma once

#include "Outfit.h"  // StyleRefKey

namespace OS::CrashGuard {
    // kDataLoaded, before StyleCatalog::Build(): load the crashers list and, if
    // a pending marker survived last session, promote its style to a crasher.
    void LoadAtStartup();

    // EditorUI: the style whose preview rebuild is about to run (set on stage,
    // cleared on close / real-gear / hide). Only a set key is ever blamed.
    void SetPreviewing(const StyleRefKey& a_key);
    void ClearPreviewing();

    // REAug::RefreshActor's player path brackets the biped rebuild that skins the meshes: BeginKick writes the pending
    // marker (if a preview key is set), EndKick deletes it (the rebuild survived)
    void BeginKick();
    void EndKick();

    // True if this style crashed a preview on a previous launch.
    [[nodiscard]] bool IsCrasher(const StyleRefKey& a_key);

    // How many styles are on the crashers list (for the load log line).
    [[nodiscard]] std::size_t Count();
}  // namespace OS::CrashGuard
