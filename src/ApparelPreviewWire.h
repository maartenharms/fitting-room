#pragma once

#include <cstddef>
#include <cstdint>

namespace OS {
    inline constexpr std::uint32_t kPreviewStateMsg = 'APPV';
    inline constexpr std::uint32_t kPreviewSlotsMsg = 'APSM';

    inline constexpr std::size_t kPreviewStatePayloadSize = 1;
    inline constexpr std::size_t kPreviewSlotsPayloadSize = 4;

    struct ApparelPreviewState {
        bool          active{ false };      // a preview is on the player
        bool          slotsKnown{ false };  // ...and this sender told us which slots
        std::uint32_t slotMask{ 0 };        // biped object bits, meaningless unless known
    };

    // What the dye walk must not paint while a preview is live
    [[nodiscard]] inline constexpr std::uint32_t DyeSkipMask(const ApparelPreviewState& a_state) {
        return (a_state.active && a_state.slotsKnown) ? a_state.slotMask : std::uint32_t{ 0 };
    }

    [[nodiscard]] inline bool DecodePreviewActive(const void* a_data, std::size_t a_length) {
        return a_data && a_length == kPreviewStatePayloadSize &&
               *static_cast<const std::uint8_t*>(a_data) != 0;
    }

    struct PreviewSlots {
        bool          known{ false };
        std::uint32_t mask{ 0 };
    };

    // Read byte by byte, never through a cast to uint32_t
    [[nodiscard]] inline PreviewSlots DecodePreviewSlots(const void* a_data, std::size_t a_length) {
        if (!a_data || a_length != kPreviewSlotsPayloadSize) {
            return {};
        }
        const auto* const b = static_cast<const std::uint8_t*>(a_data);
        return PreviewSlots{ true,
                             static_cast<std::uint32_t>(b[0]) |
                                 (static_cast<std::uint32_t>(b[1]) << 8) |
                                 (static_cast<std::uint32_t>(b[2]) << 16) |
                                 (static_cast<std::uint32_t>(b[3]) << 24) };
    }

    // ---- the packed word behind the atomic --------------------------------
    inline constexpr std::uint64_t kPreviewActiveBit     = std::uint64_t{ 1 } << 32;
    inline constexpr std::uint64_t kPreviewSlotsKnownBit = std::uint64_t{ 1 } << 33;

    [[nodiscard]] inline constexpr std::uint64_t PackPreviewState(const ApparelPreviewState& a_state) {
        return static_cast<std::uint64_t>(a_state.slotMask) |
               (a_state.active ? kPreviewActiveBit : std::uint64_t{ 0 }) |
               (a_state.slotsKnown ? kPreviewSlotsKnownBit : std::uint64_t{ 0 });
    }

    [[nodiscard]] inline constexpr ApparelPreviewState UnpackPreviewState(std::uint64_t a_packed) {
        return ApparelPreviewState{
            (a_packed & kPreviewActiveBit) != 0,
            (a_packed & kPreviewSlotsKnownBit) != 0,
            static_cast<std::uint32_t>(a_packed & 0xFFFFFFFFull)
        };
    }

    [[nodiscard]] inline constexpr std::uint64_t WithPreviewActive(std::uint64_t a_packed,
                                                                   bool          a_active) {
        return (a_packed & ~kPreviewActiveBit) |
               (a_active ? kPreviewActiveBit : std::uint64_t{ 0 });
    }

    // Sets the known bit as well: receiving a well-formed 'APSM' is the fact
    // that this sender names its slots.
    [[nodiscard]] inline constexpr std::uint64_t WithPreviewSlots(std::uint64_t a_packed,
                                                                  std::uint32_t a_mask) {
        return (a_packed & kPreviewActiveBit) | static_cast<std::uint64_t>(a_mask) |
               kPreviewSlotsKnownBit;
    }
}  // namespace OS
