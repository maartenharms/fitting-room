#pragma once
#include "PCH.h"

namespace OS::SceneGuard {
    // True while a scene has asked us to stand down. Read on the render thread
    // (OutfitSession::EffectiveLocked) and the input thread - a lock-free atomic.
    [[nodiscard]] bool Active() noexcept;

    // Register the ModCallbackEvent sink. Call once at kDataLoaded, after
    // Settings::Load (it reads the event-name configuration).
    void Init();
}  // namespace OS::SceneGuard
