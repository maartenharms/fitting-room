#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

// The disk cache's image writer
namespace OS::PreviewPng {
    // Encode tightly packed RGBA8 straight to a PNG file
    [[nodiscard]] bool WriteRgba(const std::filesystem::path& a_dest,
                                 const std::vector<std::uint8_t>& a_rgba,
                                 std::uint32_t a_width, std::uint32_t a_height);
}  // namespace OS::PreviewPng
