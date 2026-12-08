#pragma once

// Race-switch suspension sink (spec §6)
namespace OS::RaceSwitchSink {
    // Register the BSTEventSink against RE::ScriptEventSourceHolder. Call
    // once at kDataLoaded.
    void Register();

    // How many race switches the player has completed this session
    [[nodiscard]] std::uint32_t PlayerSwitchCount();
}  // namespace OS::RaceSwitchSink
