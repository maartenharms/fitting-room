#pragma once

#include <imgui.h>

#include <cstdint>
#include <string>

// Thumbnails for the overlay picker: a DDS on disk turned into something the editor can draw
namespace OS::OverlayThumbs {
    // The handle for a texture path, or 0 while queued, failed or missing
    [[nodiscard]] ImTextureID Texture(const std::string& a_texturePath);

    // True when this one is known to have failed, so the card can draw its
    // cross rather than spin forever.
    [[nodiscard]] bool Failed(const std::string& a_texturePath);

    // ---- art or mask -------------------------------------------------------
    enum class Alpha : std::uint8_t {
        kUnknown,    // never decoded, or the decode failed
        kArt,        // has transparency and colour: a real overlay
        kMask,       // no transparency at all: a tint mask, and a black square on the body
        kWhiteMask,  // transparency over near-white RGB: a tint mask with a shape
    };

    [[nodiscard]] Alpha AlphaKind(const std::string& a_texturePath);

    void Pump();

    // Drop every decoded handle, so a rebuilt cache is visible this session.
    void ForgetAll();
}  // namespace OS::OverlayThumbs
