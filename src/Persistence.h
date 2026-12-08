#pragma once

#include <cstdint>

namespace OS::Persistence {
    // The largest payload one co-save record may carry
    inline constexpr std::uint32_t kMaxRecordBytes = 1u << 20;

    // Call once from SKSEPluginLoad, before kDataLoaded.
    void Register();

    // Load the global library into the session. Call at kDataLoaded, before
    // any save loads.
    void LoadLibraryFileAtStartup();

    // Debounced, main-thread-marshaled save of the global library
    void QueueLibrarySave(bool a_pairRules = true);

    void SyncSharedDyeUnlocks(const char* a_reason, bool a_publish = true);

    void SyncSharedCollection(const char* a_reason, bool a_publish = true);
}
