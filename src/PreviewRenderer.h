#pragma once

#include <cstdint>
#include <vector>

#include <d3d11.h>

#include "MeshExtractor.h"
#include "PreviewFraming.h"

// One offscreen draw of an extracted mesh set into a square target, then a readback of the pixels
namespace OS::PreviewRenderer {
    struct Timings {
        double renderMs{ 0.0 };
        double readbackMs{ 0.0 };
    };

    [[nodiscard]] bool RenderThumbnail(ID3D11Device* a_device, ID3D11DeviceContext* a_ctx,
                                       const std::vector<MeshExtractor::RenderMesh>& a_meshes,
                                       std::uint32_t a_size, PreviewFraming::Pose a_pose,
                                       float a_bgLift, PreviewFraming::Crop a_crop,
                                       // Only an item worn in the unnamed slots, a backpack, is ever shot from behind
                                       bool a_mayShowBack,
                                       std::vector<std::uint8_t>& a_outRgba,
                                       Timings& a_outTimings);
}  // namespace OS::PreviewRenderer
