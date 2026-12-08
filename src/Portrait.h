#pragma once

#include <imgui.h>

#include <optional>
#include <string>

// Portraits: a backbuffer crop of the framed head, saved as a PNG and shown on the Looks page's preset and look rows
namespace OS::Portrait {
    // The two namespaces a portrait can belong to. Separate folders, so a
    // preset and a look sharing a name never share a file.
    enum class Kind : std::uint8_t { kPreset, kLook };

    // Ask for a capture of the current framing, saved for a_name
    void RequestCapture(Kind a_kind, const std::string& a_name,
                        std::uint32_t a_delayPresents = 2);

    [[nodiscard]] bool CapturePending();

    // The owed half of the preset-load flow: loading a preset closes the editor, so its portrait is taken on the next
    // editor open, after the open framing settles
    void NoteOwed(Kind a_kind, const std::string& a_name);
    [[nodiscard]] std::optional<std::pair<Kind, std::string>> TakeOwed();

    // The portrait texture for a name, or 0 while none exists
    [[nodiscard]] ImTextureID TextureFor(Kind a_kind, const std::string& a_name);

    // The per-present pump: finishes pending captures, drains queued texture loads, releases replaced images one
    // present later
    void Pump(void* a_swapChain);
}  // namespace OS::Portrait
