#pragma once

namespace OS::ScrollReset {
    inline int g_frames = 0;

    // Called by whatever changes the editor's mode.
    inline void Request() { g_frames = 2; }

    // Call immediately after BeginChild, before any item in that child
    [[nodiscard]] inline bool Pending() { return g_frames > 0; }

    // Once per frame, after everything has drawn.
    inline void Tick() {
        if (g_frames > 0) {
            --g_frames;
        }
    }
}  // namespace OS::ScrollReset
