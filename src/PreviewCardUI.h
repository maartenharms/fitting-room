#pragma once

#include "FuckCompat.h"   // FUCK
#include "PreviewGrid.h"  // SceneIdentity

#include <imgui.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace OS::PreviewCardUI {
    // What a card is told
    struct PreviewCardDesc {
        std::uint32_t                     pushId{ 0 };  // FormID scopes the id stack
        float                             side{ 0.0f };
        const std::string*                name{ nullptr };
        ImU32                             nameCol{ 0 };
        const PreviewGrid::SceneIdentity* scene{ nullptr };  // null draws the cross
        std::uint32_t                     orderHint{ 0 };
        bool                              selected{ false };
        bool showStar{ false };
        bool favourite{ false };
        // The new-content mark: a gold triangle in the card's top right corner, opposite the star, for a style whose
        // plugin was not there last launch
        bool isNew{ false };

        // The character-default pin: a thumbtack in the bottom left of the picture, on the card this character's stored
        // default names
        bool isDefault{ false };

        bool needsRestart{ false };

        // ---- a picture that is not a rendered scene ------------------------
        bool        flat{ false };
        ImTextureID flatImage{ 0 };
        bool        flatFailed{ false };

        // What an empty tile says, and a cross only says one thing
        const char* emptyGlyph{ nullptr };
    };

    struct PreviewCardResult {
        bool clicked{ false };
        bool hovered{ false };
        bool nameTrimmed{ false };
        bool starHovered{ false };
        // The star clicked, or Y pressed on a starred card, to toggle it
        bool favouriteAsked{ false };
    };

    // The scene pointer is read synchronously (Request copies), so a caller may
    // point it at a stack-local identity.
    [[nodiscard]] PreviewCardResult DrawPreviewCard(const PreviewCardDesc& a_desc);

    // FUCK's card grid, square cards with their names
    template <class DrawOne>
    void DrawCardGrid(std::size_t a_count, float a_side, DrawOne&& a_drawOne) {
        FUCK::CardGrid(a_count, a_side, 1.0f, true, std::forward<DrawOne>(a_drawOne));
    }
}  // namespace OS::PreviewCardUI
