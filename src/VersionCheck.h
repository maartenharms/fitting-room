#pragma once

// Startup address self-check - the whole diagnosis for a runtime we do not have
namespace OS::VersionCheck {
    // Run once from SKSEPluginLoad, before any hook installs.
    void Run();

    // True when both biped hook sites were located. They are what Fitting Room
    // is, so a false here means "do not load".
    bool CriticalOk();

    // Exact-membership test against the running build's Address Library
    bool IdOk(std::uint64_t a_id);
    bool IdOk(const REL::RelocationID& a_id);

    // Located call sites, relative to their containing function. 0 = absent,
    // and callers must treat it as "do not install this hook".
    std::ptrdiff_t WornPassCallOffset();   // BipedHooks::InstallInjection
    std::ptrdiff_t WornMaskCallOffset();   // BipedHooks::InstallWornMaskShim
    std::ptrdiff_t InputBlockCallOffset(); // ImGuiOverlay input-block hook
    std::ptrdiff_t WeaponPlayerCallOffset(); // WeaponHooks, player equip
    std::ptrdiff_t WeaponNpcCallOffset();    // WeaponHooks, NPC equip
    std::ptrdiff_t QuiverCallOffset();       // WeaponHooks, quiver
}
