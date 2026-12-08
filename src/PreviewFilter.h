#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace OS::PreviewFilter {
    // The spec's census-derived helper list, copied whole
    inline constexpr std::array<std::string_view, 24> kHelperTokens{
        "bhk", "bounding box", "boundingbox", "bsbound", "camera", "capsule",
        "collision", "collider", "constraint", "dummy", "editor marker",
        "editormarker", "helper", "inventory marker", "inventorymarker",
        "invmarker", "multibound", "occlusion", "portal", "ragdoll",
        "room marker", "roommarker", "virtual ground", "virtualground"
    };

    [[nodiscard]] inline bool PathHasHelperToken(std::string_view a_foldedPath) {
        for (const auto token : kHelperTokens) {
            if (a_foldedPath.find(token) != std::string_view::npos) {
                return true;
            }
        }
        return false;
    }

    // CBBE and 3BA outfit NIFs ship a full body under these exact leaf names; drawn, it z-fights the garment it sits
    // inside
    inline constexpr std::array<std::string_view, 8> kEmbeddedBodyLeaves{
        "3ba", "3ba_anus", "3ba_vagina", "cbbe", "virtual", "virtualbody",
        "virtualhead", "virtualtop"
    };

    [[nodiscard]] inline bool IsEmbeddedBodyLeaf(std::string_view a_foldedLeaf) {
        for (const auto leaf : kEmbeddedBodyLeaves) {
            if (a_foldedLeaf == leaf) {
                return true;
            }
        }
        return false;
    }

    // A weapon's blood, a shape the game shows only once it's struck something, which a card would draw as a dark crust
    // e.g. EdgeBlood and EdgeBlood11 on the vanilla weapons, so a trailing number or :segment is looked past
    [[nodiscard]] inline bool IsBloodLeaf(std::string_view a_foldedLeaf) {
        if (const auto colon = a_foldedLeaf.find(':'); colon != std::string_view::npos) {
            a_foldedLeaf = a_foldedLeaf.substr(0, colon);
        }
        while (!a_foldedLeaf.empty() && a_foldedLeaf.back() >= '0' && a_foldedLeaf.back() <= '9') {
            a_foldedLeaf.remove_suffix(1);
        }
        return a_foldedLeaf.ends_with("blood");
    }

    [[nodiscard]] inline bool IsPhysicsProxyLeaf(std::string_view a_foldedLeaf) {
        return a_foldedLeaf.starts_with("virtual");
    }

    inline constexpr std::size_t kNoShapeMorph = static_cast<std::size_t>(-1);

    struct ShapeMorphChoice {
        std::size_t index{ kNoShapeMorph };
        bool        drop{ false };           // this geometry is not the subject
    };

    [[nodiscard]] inline ShapeMorphChoice ChooseShapeMorph(
        std::span<const std::string_view> a_foldedShapes,
        std::string_view                  a_foldedLeaf) {
        if (a_foldedShapes.empty()) {
            return {};
        }
        if (IsPhysicsProxyLeaf(a_foldedLeaf)) {
            return { kNoShapeMorph, true };
        }
        for (std::size_t i = 0; i < a_foldedShapes.size(); ++i) {
            if (a_foldedShapes[i] == a_foldedLeaf) {
                return { i, false };
            }
        }
        return { kNoShapeMorph, true };
    }

    // Hands and feet meshes embedded in a garment NIF draw only when the item actually occupies that slot
    inline constexpr std::uint32_t kHandsSlotBit = 1u << 3;  // biped slot 33
    inline constexpr std::uint32_t kFeetSlotBit  = 1u << 7;  // biped slot 37

    // The torso's slot, and it is here to EXCLUDE rather than to hide
    inline constexpr std::uint32_t kBodySlotBit = 1u << 2;  // biped slot 32

    // The head's slot, for the mannequin rather than for a hide rule
    inline constexpr std::uint32_t kHeadSlotBit = 1u << 0;  // biped slot 30

    // Generic scalp caps leave a hair scene by NIF path, at resolution rather than per geometry: the whole file is the
    // scaffolding
    [[nodiscard]] inline bool IsScalpPath(std::string_view a_foldedPath) {
        return a_foldedPath.find("scalp") != std::string_view::npos;
    }

    // The shield's slot, for the pose rule rather than a hide rule: a shield lies flat along the forearm in bind pose,
    // so the upright framing worn gear uses shows the disc edge-on
    inline constexpr std::uint32_t kShieldSlotBit = 1u << 9;  // biped slot 39

    [[nodiscard]] inline bool IsHandsLeaf(std::string_view a_foldedLeaf) {
        return a_foldedLeaf == "hands";
    }
    [[nodiscard]] inline bool IsFeetLeaf(std::string_view a_foldedLeaf) {
        return a_foldedLeaf == "feet";
    }

    [[nodiscard]] inline bool ShouldRetryKeepingEffects(std::size_t   a_meshCount,
                                                        std::uint32_t a_effectSkipped,
                                                        std::uint32_t a_blendSkipped   = 0,
                                                        std::uint32_t a_fxNameSkipped = 0) {
        return a_meshCount == 0 &&
               (a_effectSkipped != 0 || a_blendSkipped != 0 || a_fxNameSkipped != 0);
    }

    // ---- blend modes the thumbnail pass cannot reproduce --------------------

    // `NiAlphaProperty::AlphaFunction`, as plain numbers so this stays engine
    // free and testable. The order is the NIF format's own.
    inline constexpr int kBlendOne         = 0;
    inline constexpr int kBlendSrcAlpha    = 6;
    inline constexpr int kBlendInvSrcAlpha = 7;

    // Whether a geometry's alpha blend is one the preview pass has no state for, which makes it an overlay to skip
    // rather than an item to draw
    [[nodiscard]] inline constexpr bool IsUnreproducibleBlend(bool a_blending, int a_src,
                                                              int a_dst) {
        return a_blending && (a_src != kBlendSrcAlpha || a_dst != kBlendInvSrcAlpha);
    }

    // Whether a geometry belongs in the pass's alpha draw rather than its opaque one
    [[nodiscard]] inline constexpr bool DrawsInAlphaPass(bool a_blending, bool a_testing,
                                                         int a_src, int a_dst) {
        if (!a_blending) {
            return false;
        }
        return !(IsUnreproducibleBlend(a_blending, a_src, a_dst) && a_testing);
    }

    // An overlay this pass cannot draw: an unreproducible blend with no alpha test to shape it
    [[nodiscard]] inline constexpr bool IsOverlayBlend(bool a_blending, bool a_testing,
                                                       int a_src, int a_dst) {
        return !a_testing && IsUnreproducibleBlend(a_blending, a_src, a_dst);
    }

    // ---- FX geometry named as FX -------------------------------------------

    inline constexpr std::array<std::string_view, 9> kFxTokens{
        "flamesmesh", "flameshit", "blurmesh",  "quiverfx", "fxmesh",
        "refractmesh", "refrecthit", "enblight", "trailshort",
    };

    [[nodiscard]] inline bool IsFxName(std::string_view a_foldedNamePath) {
        for (const auto token : kFxTokens) {
            if (a_foldedNamePath.find(token) != std::string_view::npos) {
                return true;
            }
        }
        return false;
    }

    // The bone node a hair NIF and a head mesh both carry, folded
    inline constexpr std::string_view kHeadBoneName = "npc head";

    [[nodiscard]] inline bool IsHeadBoneName(std::string_view a_foldedName) {
        return a_foldedName.rfind(kHeadBoneName, 0) == 0;
    }

    // How far apart two skeletons must be before a scene is moved
    inline constexpr float kAnchorEpsilon = 0.05f;

    [[nodiscard]] inline bool ShouldAlignToHead(float a_dx, float a_dy, float a_dz) {
        const float d2 = a_dx * a_dx + a_dy * a_dy + a_dz * a_dz;
        return d2 > kAnchorEpsilon * kAnchorEpsilon;
    }
}  // namespace OS::PreviewFilter
