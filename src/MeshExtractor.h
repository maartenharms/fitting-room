#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <span>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "PreviewGrid.h"    // TextureSwapEntry, SwapFor (pure)
#include "PreviewScopes.h"  // per-path hide/show fixups (pure)

namespace OS::MeshExtractor {
    struct PreviewVertex {
        float Px{ 0.0f }, Py{ 0.0f }, Pz{ 0.0f };
        float U{ 0.0f }, V{ 0.0f };
        float Nx{ 0.0f }, Ny{ 0.0f }, Nz{ 1.0f };
        // The vertex's colour where its shader asks for it, else white, and its own alpha, so a shape that fades by its vertices
        // does, while hair's tint, which reads the green, stays as it was
        float R{ 1.0f }, G{ 1.0f }, B{ 1.0f }, A{ 1.0f };
    };

    // Where a NIF's own skeleton puts the head bone, in the root's space
    struct NodeAnchor {
        bool  valid{ false };
        float x{ 0.0f };
        float y{ 0.0f };
        float z{ 0.0f };
    };

    struct ShapeMorph {
        std::string_view                      shape;
        std::span<const std::array<float, 3>> deltas;
    };

    // An effect shader's shell, drawn unlit as the game draws it, e.g. a Ghostblade's glow
    struct EffectLook {
        bool                                             on{ false };
        std::array<float, 4>                             colour{ 1.0f, 1.0f, 1.0f, 1.0f };  // its base colour and alpha
        float                                            scale{ 1.0f };                     // its base colour scale
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> palette;                           // what its texture's green picks a colour from
        bool                                             paletteAlpha{ false };
        bool                                             falloff{ false };
        std::array<float, 4>                             falloffData{ 1.0f, 0.0f, 1.0f, 1.0f };  // the two cosines, then the opacity at each
        bool                                             additive{ false };
    };

    struct RenderMesh {
        Microsoft::WRL::ComPtr<ID3D11Buffer>             VertexBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer>             IndexBuffer;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> Diffuse;  // null = flat shading
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> Glow;     // a glow map, where the emissive colour shows
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> EnvMap;   // a cube map it reflects
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> EnvMask;  // where it reflects
        bool                                             EnvMaskInAlpha{ false };  // in EnvMask's alpha, a normal map's gloss
        float                                            EnvScale{ 0.0f };
        bool                                             EnvUntinted{ false };  // reflects untinted, as an eye's cornea
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> NormalMap;  // a tangent space one, its alpha where it shines
        std::array<float, 4>                             UvTransform{ 0.0f, 0.0f, 1.0f, 1.0f };  // the material's offset, then scale
        std::uint32_t                                    IndexCount{ 0 };
        bool                                             UseAlpha{ false };
        bool                                             BlendAlpha{ false };
        float                                            MaterialAlpha{ 1.0f };
        float                                            AlphaCutoff{ 0.0f };
        float                                            SpecularStrength{ 0.10f };
        float                                            SpecularPower{ 42.0f };
        std::array<float, 3>                             EmissiveColor{ 0.0f, 0.0f, 0.0f };
        float                                            EmissiveStrength{ 0.0f };
        bool                                             UseHairTint{ false };  // hair and beards, coloured as the game's hair shader does
        std::array<float, 3>                             HairTint{ 1.0f, 1.0f, 1.0f };
        bool                                             TwoSided{ true };  // its back drawn too, else culled as the game does
        bool                                             VertexAlpha{ false };  // faded by its vertices' alpha, as Vertex_Alpha asks
        EffectLook                                       Effect;
        std::array<float, 3>                             BoundsMin{};
        std::array<float, 3>                             BoundsMax{};
        bool                                             HaveBounds{ false };
        // A sample of its vertices, so a scene can tell which end of a weapon carries its head
        std::vector<std::array<float, 3>>                Points;
        // Whether this mesh is the mannequin rather than the item
        bool                                             Mannequin{ false };
        bool                                             MannequinHead{ false };
        bool                                             MannequinFeet{ false };
        bool                                             MannequinHands{ false };  // the mannequin's hands, all a ring card draws of it
    };

    struct ExtractStats {
        std::uint32_t geometries{ 0 };
        std::uint32_t extracted{ 0 };
        std::uint32_t nodeCulled{ 0 };
        std::uint32_t faulted{ 0 };
        std::uint32_t skinPath{ 0 };
        std::uint32_t rendererPath{ 0 };
        std::uint32_t diffuseResolved{ 0 };
        std::uint32_t diffuseMissing{ 0 };
        std::uint32_t effectSkipped{ 0 };  // FX planes (BSEffectShaderProperty)
        // FX planes caught by what they do rather than what they wear: a blend this pass owns no state for, which is
        // anything but the straight (srcAlpha, invSrcAlpha) pair
        std::uint32_t blendSkipped{ 0 };
        std::uint32_t fxNameSkipped{ 0 };
        std::uint32_t nameFiltered{ 0 };   // helper tokens, embedded bodies, slot-gated hands/feet
        std::uint32_t faceFiltered{ 0 };   // kFace / kFaceGenRGBTint shader flags
        std::uint32_t swapApplied{ 0 };    // texture swaps applied
        std::uint32_t swapNoDiffuse{ 0 };  // swap promised a diffuse, none resolved
        // Hidden by an authored per-path scope (PreviewScopes.h)
        std::uint32_t scopeFiltered{ 0 };
        // The bind pose (SkinBindPose.h)
        std::uint32_t bindCorrected{ 0 };
        std::uint32_t bindPosed{ 0 };
        // Would have been corrected, but the head path had already moved this root and the two must not both fire
        std::uint32_t bindDeferred{ 0 };
        // Legacy NiGeometry leaves the walk found, and how many of them were actually drawn from their own CPU arrays
        // (the fourth source path)
        std::uint32_t legacyGeometry{ 0 };
        std::uint32_t legacyPath{ 0 };
        // Legacy shapes this pass could not draw
        std::uint32_t legacyDeclined{ 0 };
        // The pose's gating measurement, and it is answered
        std::uint32_t skinSpan{ 0 };        // bytes VA_SKINNING occupies
        std::uint32_t bonesPerVertex{ 0 };  // the partition's own count
        std::uint32_t skinBones{ 0 };       // bones the whole skin carries
        std::uint32_t effectKept{ 0 };
        // Roots moved onto the mannequin's head by the skeleton alignment
        std::uint32_t aligned{ 0 };
    };

    // a_modelPath and a_scopes carry the per-path fixups
    [[nodiscard]] bool Extract(ID3D11Device* a_device, ID3D11DeviceContext* a_ctx,
                               RE::NiAVObject* a_root, std::vector<RenderMesh>& a_out,
                               ExtractStats& a_stats, std::uint32_t a_slotMask,
                               bool a_headPartScene,
                               const std::vector<PreviewGrid::TextureSwapEntry>* a_swaps,
                               std::string_view                                  a_modelPath,
                               const PreviewScopes::ScopeSet*                    a_scopes,
                               bool a_mannequin = false, bool a_mannequinHead = false,
                               bool a_mannequinFeet = false,
                               // Align this root onto that head bone, when both
                               // it and this root carry one (hair only).
                               const NodeAnchor* a_alignTo = nullptr,
                               // Report this root's own head bone out.
                               NodeAnchor* a_anchorOut = nullptr,
                               bool a_keepEffect = false,
                               bool a_bodySubject = false,
                               // One entry per geometry the slider set builds, or empty for a scene that has no morphs
                               std::span<const ShapeMorph> a_morphs = {},
                               // A body subject that keeps its own diffuse (a skin card)
                               bool a_texturedBody = false,
                               // The rescue is tiered, and this is its first rung
                               bool a_keepBlend = false);
}  // namespace OS::MeshExtractor
