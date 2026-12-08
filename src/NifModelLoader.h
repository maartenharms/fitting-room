#pragma once

#include <string>

// Loads a NIF into a node that is never attached to the scene graph
namespace OS::NifModelLoader {
    [[nodiscard]] RE::NiPointer<RE::NiNode> Load(const std::string& a_modelPath);

    [[nodiscard]] RE::NiPointer<RE::NiNode> LoadDataRelative(const std::string& a_dataPath);

    // True once the guard bytes behind the hand-built stream have ever been found overwritten
    [[nodiscard]] bool Latched();
}  // namespace OS::NifModelLoader
