#pragma once

#include "PCH.h"

#include "OverlayTransform.h"

#include <functional>
#include <string>

namespace OS::OverlayBake {
    using Transform = OverlayTransform::Transform;

    void Preview(RE::ActorHandle a_actor, const std::string& a_node,
                 const std::string& a_source, const Transform& a_t);

    // Make sure the baked file for (a_source, a_t) exists, then run a_then on the game thread with true; on a bake that
    // could not be made, with false
    void Ensure(const std::string& a_source, const Transform& a_t,
                std::function<void(bool)> a_then);

    void ProbeLater(RE::ActorHandle a_actor, const std::string& a_node,
                    const std::string& a_expectedPath);

    // Render thread, every present, beside DyeTexture::Pump
    void Pump();

    // The full path on disk of a baked file, for a log line or a check.
    [[nodiscard]] std::string DiskPath(const std::string& a_overridePath);

    // Read the sidecar beside a baked path off disk. ok false when there is
    // none or it is another version's.
    [[nodiscard]] OverlayTransform::Decoded ReadSidecar(const std::string& a_bakedPath);

    struct Stats {
        std::size_t previews{ 0 };   // transient builds
        std::size_t commits{ 0 };    // files written
        std::size_t hits{ 0 };       // Ensure found the file already there
        std::size_t failed{ 0 };
        std::size_t evicted{ 0 };
        std::size_t superseded{ 0 }; // previews replaced before they ran
    };
    [[nodiscard]] Stats GetStats();
}  // namespace OS::OverlayBake
