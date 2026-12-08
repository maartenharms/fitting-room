#pragma once

#include <cstddef>  // std::ptrdiff_t - every offset here is one
#include <cstdint>
#include <cstring>

namespace OS::TextEntry {
    inline constexpr std::ptrdiff_t kStackFromBase = 0x18;
    inline constexpr std::ptrdiff_t kCountFromBase = 0x38;

    // The two places the pair can start: where the header puts it (SE, and any AE build whose context array really is
    // kTotal long) and one pointer later (AE 1.6.1170, whose array has one more entry)
    inline constexpr std::ptrdiff_t kBaseCandidates[] = { 0xE8, 0xF0 };

    inline constexpr std::int32_t kMaxSaneCount = 64;

    // Does this triple read like a live BSTArray?
    [[nodiscard]] constexpr bool LooksLikeArray(std::uint64_t a_data,
                                                std::uint32_t a_capacity,
                                                std::uint32_t a_size) {
        constexpr std::uint64_t kLowestPointer = 0x10000;
        // Both arrays here are engine-sized: the context stack is a handful of entries and the linked-mapping table is
        // dozens
        constexpr std::uint32_t kMaxEntries = 4096;

        if (a_capacity > kMaxEntries || a_size > kMaxEntries) {
            return false;
        }
        if (a_size > a_capacity) {
            return false;
        }
        if (a_capacity == 0) {
            return a_data == 0 && a_size == 0;
        }
        return a_data >= kLowestPointer;
    }

    [[nodiscard]] inline bool ArrayAt(const std::uint8_t* a_at) {
        std::uint64_t data{};
        std::uint32_t capacity{};
        std::uint32_t size{};
        std::memcpy(&data, a_at, sizeof(data));
        std::memcpy(&capacity, a_at + 0x08, sizeof(capacity));
        std::memcpy(&size, a_at + 0x10, sizeof(size));
        return LooksLikeArray(data, capacity, size);
    }

    [[nodiscard]] inline std::ptrdiff_t ResolveArrayBase(const std::uint8_t* a_object) {
        std::ptrdiff_t found = 0;
        int            hits  = 0;
        for (const auto candidate : kBaseCandidates) {
            if (ArrayAt(a_object + candidate) &&
                ArrayAt(a_object + candidate + kStackFromBase)) {
                found = candidate;
                ++hits;
            }
        }
        return hits == 1 ? found : 0;
    }

    // Whether a counter read at the resolved offset means "somebody is typing"
    [[nodiscard]] constexpr bool CountMeansTyping(std::int32_t a_count) {
        return a_count > 0 && a_count <= kMaxSaneCount;
    }

    [[nodiscard]] bool Active();
}  // namespace OS::TextEntry
