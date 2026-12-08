#pragma once

#include <atomic>
#include <cstdint>

namespace OS::PreviewFrame {
    inline std::atomic<std::uint64_t> g_present{ 0 };

    inline void BeginPresentFrame() {
        g_present.fetch_add(1, std::memory_order_relaxed);
    }

    [[nodiscard]] inline std::uint64_t Current() {
        return g_present.load(std::memory_order_relaxed);
    }
}  // namespace OS::PreviewFrame
