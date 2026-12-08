#pragma once

#include "PreviewGrid.h"

#include <imgui.h>

#include <string>
#include <string_view>

namespace OS::PreviewCache {
    // Called by every card during its own draw; request-on-draw is the visibility calculation, there is no viewport
    // pass. The label is the card's name, which only names its file
    std::string Request(const PreviewGrid::SceneIdentity& a_id, std::uint32_t a_orderHint,
                        std::string_view a_label = {});

    // The display handle for a key, or 0 while queued, failed or missing
    [[nodiscard]] ImTextureID Texture(const std::string& a_diskKey);

    // True when the entry is known failed, so the card draws its cross.
    [[nodiscard]] bool Failed(const std::string& a_diskKey);

    // 0..1: the fade-in ramp for a thumbnail that just became ready, so a filling page reads as arrival rather than
    // flicker. 1 for anything settled or unknown; pair with Texture as the image tint's alpha
    [[nodiscard]] float RevealAlpha(const std::string& a_diskKey);

    // Once per present, from the thunk: prune stale requests, then build or load at most one entry
    void Drain();

    void ReleasePending();

    // Drop every card held in memory, so a disk rebuild is visible in the browser this session instead of the next one
    void ForgetAll();

    // Editor close: flush the manifest, report the frame harness and the
    // session stats.
    void OnEditorClose();
}  // namespace OS::PreviewCache
