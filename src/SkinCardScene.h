#pragma once

#include "PreviewGrid.h"
#include "SkinPlan.h"

#include <string>
#include <vector>

namespace OS::SkinCardScene {
    [[nodiscard]] inline PreviewGrid::SceneIdentity Build(const std::vector<std::string>& a_paths,
                                                          const SkinPlan::Pack* a_pack) {
        PreviewGrid::SceneIdentity id;
        id.kind       = PreviewGrid::SceneKind::kSkin;
        id.editorId   = "skin:" + (a_pack ? a_pack->id : std::string{});
        id.modelPaths = a_paths;
        // No mannequin composed (MannequinFor says none for kSkin), no morph,
        // every path an ordinary form model path under meshes\.
        id.mannequinPathCount  = 0;
        id.morphPathCount      = 0;
        id.dataRootedPathCount = 0;
        if (a_pack && !a_pack->files.empty() && !a_paths.empty()) {
            // Every file the pack carries, as a by-name entry: whichever shape in whichever part reads a diffuse of
            // that name takes it
            std::vector<PreviewGrid::TextureSwapEntry> list;
            list.reserve(a_pack->files.size());
            for (const auto& [name, path] : a_pack->files) {
                PreviewGrid::TextureSwapEntry e;
                e.whenTex0Name = name;
                e.texPaths[0]  = path;
                list.push_back(std::move(e));
            }
            id.swaps.assign(a_paths.size(), list);
        }
        return id;
    }
}  // namespace OS::SkinCardScene
