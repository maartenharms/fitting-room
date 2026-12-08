#pragma once

// The engine's own hair painter, detoured so Fitting Room finds out when a head build has just overwritten its colour
namespace OS::HeadBuildHook {
    void Install();

    bool RebakeForeignPresetTintNow(const char* a_edge);
}  // namespace OS::HeadBuildHook
