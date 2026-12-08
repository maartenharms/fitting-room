#pragma once

#include "BodyPreset.h"         // BodySliderValue
#include "BodySlideCatalog.h"   // BodySlideCatalogSnapshot
#include "PreviewGrid.h"        // SceneIdentity

#include <string>
#include <string_view>
#include <vector>

namespace RE {
    class Actor;
}

namespace OS::BodyCardScene {
    struct Context {
        const BodySlideCatalogSnapshot* catalog{ nullptr };
        // The head, hands and feet a BodySlide reference mesh does not carry.
        std::vector<std::string> extras;
        // The torso the character is actually wearing, which is the fallback
        // subject when a preset's slider set is not installed.
        std::string bodyPath;
        // Snapped, so a weight drag does not rebuild every card at every value the handle passes through
        float weight01{ 1.0f };
        // The catalog scan is async
        bool ready{ false };
    };

    [[nodiscard]] Context MakeContext(const BodySlideCatalogSnapshot* a_catalog,
                                      RE::Actor*                      a_target);

    struct Scene {
        PreviewGrid::SceneIdentity id;
        bool                       ok{ false };
        const char* noCardKey{ nullptr };
    };

    [[nodiscard]] Scene Build(const Context& a_ctx, std::string_view a_presetName,
                              const std::vector<BodySliderValue>& a_sliders,
                              const std::string&                  a_setName);
}  // namespace OS::BodyCardScene
