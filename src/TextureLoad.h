#pragma once

#include "PCH.h"

#include <string>
#include <string_view>

// Loading a texture by path through the engine's own loader, from anywhere in the plugin that needs a texture it can
// name and does not already hold
namespace OS::TextureLoad {
    // Whether the loader can run on this runtime at all (the create id is present in the Address Library)
    [[nodiscard]] bool LoaderOk();

    // a_rooted is the full "Data\Textures\..." spelling.
    [[nodiscard]] RE::NiPointer<RE::NiSourceTexture> LoadRooted(const std::string& a_rooted);

    // a_relative is an override path, relative to textures\, either slash,
    // with or without a leading "textures\" segment.
    [[nodiscard]] RE::NiPointer<RE::NiSourceTexture> LoadRelative(std::string_view a_relative);

    // The rooted spelling LoadRelative would use, for a log line or an
    // existence check on disk.
    [[nodiscard]] std::string Rooted(std::string_view a_relative);
}  // namespace OS::TextureLoad
