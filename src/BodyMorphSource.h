#pragma once

#include "BodyMorphData.h"

#include <cstddef>
#include <string>
#include <vector>

namespace OS::BodyMorphSource {
    // One geometry inside the reference mesh, and the slider rules that drive that geometry
    struct ShapeRules {
        std::string                shape;  // the .osp's <Shape target="...">
        BodyMorphData::SliderRules rules;  // this shape's own <Data> runs
    };

    struct Source {
        // Data-relative, for NifModelLoader::LoadDataRelative.
        std::string              referenceMesh;
        std::vector<ShapeRules>  shapes;
        BodyMorphData::DeltaSets deltas;

        [[nodiscard]] bool Usable() const {
            return !referenceMesh.empty() && !shapes.empty() && !deltas.empty();
        }

        [[nodiscard]] std::size_t RuleCount() const {
            std::size_t n = 0;
            for (const auto& s : shapes) {
                n += s.rules.size();
            }
            return n;
        }
    };

    // The set named by a_setName inside the .osp at a_projectFile
    [[nodiscard]] const Source* For(const std::string& a_projectFile,
                                    const std::string& a_setName);

    [[nodiscard]] const Source* ForRuntime(const std::string& a_bodyMeshPath);

    // Drop everything. For a catalog rescan, so an install that changed on
    // disk is not served from a stale parse.
    void Clear();
}  // namespace OS::BodyMorphSource
