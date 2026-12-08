#pragma once

#include <functional>
#include <set>
#include <string>

namespace OS::DyeTick {
    // The pass to run on each tick. plugin.cpp installs it, because promotion and the stats request both live beside
    // the messaging handler
    void SetPass(std::function<void()> a_pass);

    // A save is live and the tick may run. kPostLoadGame and kNewGame
    void Start();

    // Stop ticking and forget where we were. kPreLoadGame, and the setting
    // going to 0.
    void Stop();

    // Ask for a pass soon rather than at the next tick
    void Poke(const char* a_why);

    // The engine events that poke, registered once at kDataLoaded.
    void InstallEventSinks();

    void SetStatFilter(std::set<std::string, std::less<>> a_names);

    // Re-read the interval from the INI
    void ApplySettings();
}  // namespace OS::DyeTick
