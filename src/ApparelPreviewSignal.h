#pragma once

#include "PCH.h"

// The wire format itself, engine-free so a pure-logic target can test it.
#include "ApparelPreviewWire.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace OS {
    inline std::atomic<std::uint64_t> g_apparelPreviewState{ 0 };

    template <typename Fn>
    inline void MergeApparelPreviewState(Fn a_transform) {
        std::uint64_t cur = g_apparelPreviewState.load(std::memory_order_relaxed);
        while (!g_apparelPreviewState.compare_exchange_weak(cur, a_transform(cur),
                                                            std::memory_order_relaxed,
                                                            std::memory_order_relaxed)) {
        }
    }

    inline void SetApparelPreviewActive(const void* a_data, std::size_t a_length) {
        const bool active = DecodePreviewActive(a_data, a_length);
        MergeApparelPreviewState(
            [active](std::uint64_t a_cur) { return WithPreviewActive(a_cur, active); });
    }

    inline void SetApparelPreviewSlots(const void* a_data, std::size_t a_length) {
        const auto slots = DecodePreviewSlots(a_data, a_length);
        if (!slots.known) {
            // A malformed 'APSM' is not a statement that the preview covers nothing
            return;
        }
        MergeApparelPreviewState(
            [mask = slots.mask](std::uint64_t a_cur) { return WithPreviewSlots(a_cur, mask); });
    }

    // Read from inside the engine's GetWornMask frame, so relaxed and lock-free.
    [[nodiscard]] inline bool ApparelPreviewActive() {
        return (g_apparelPreviewState.load(std::memory_order_relaxed) & kPreviewActiveBit) != 0;
    }

    // The slots a live preview occupies, or zero when there is no preview or this Apparel Preview is too old to name
    // them
    [[nodiscard]] inline std::uint32_t ApparelPreviewKnownSlots() {
        return DyeSkipMask(
            UnpackPreviewState(g_apparelPreviewState.load(std::memory_order_relaxed)));
    }

    inline void NotifyApparelPreview(bool a_editorOpen) {
        static constexpr std::uint32_t kClearPreviewMsg = 'CLRP';
        g_apparelPreviewState.store(0, std::memory_order_relaxed);
        if (auto* messaging = SKSE::GetMessagingInterface()) {
            std::uint8_t open = a_editorOpen ? 1 : 0;
            messaging->Dispatch(kClearPreviewMsg, &open, sizeof(open), "ApparelPreview");
        }
    }
}  // namespace OS
