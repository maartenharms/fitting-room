#pragma once

#include "DyePalette.h"  // Dye, and DyeChannel / Outfit through Outfit.h
#include "Outfit.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace OS {
    // One colour the player mixed themselves
    struct DyeHistoryEntry {
        std::uint8_t r{ 0 };
        std::uint8_t g{ 0 };
        std::uint8_t b{ 0 };
        friend bool operator==(const DyeHistoryEntry&, const DyeHistoryEntry&) = default;
    };

    // Part of the wire format
    inline constexpr std::uint32_t kMaxHistoryColours = 20;

    // The colours one character picked by hand, most recent first
    class DyeHistoryList {
    public:
        // Moves an existing colour to the front rather than storing it twice,
        // and evicts the oldest once the cap is reached.
        void Add(std::uint8_t a_r, std::uint8_t a_g, std::uint8_t a_b);

        [[nodiscard]] std::vector<DyeHistoryEntry> Entries() const;
        [[nodiscard]] std::size_t                  Size() const;
        void                                       Clear();

        // Wire: u32 count, then each entry as three bytes.
        [[nodiscard]] std::vector<std::byte> Encode() const;
        [[nodiscard]] bool Decode(std::span<const std::byte> a_bytes,
                                  std::uint32_t              a_version);

    private:
        std::vector<DyeHistoryEntry> entries_;  // front is most recent
    };

    inline constexpr std::uint32_t kDyeHistoryVersion = 1;

    // Whether a record of version a_record may be read by a build whose current version is a_current
    [[nodiscard]] constexpr bool DyeHistoryVersionLoadable(std::uint32_t a_record,
                                                           std::uint32_t a_current) {
        return a_record != 0 && a_record <= a_current;
    }

    static_assert(DyeHistoryVersionLoadable(1, 2),
                  "a v1 record must still load under a v2 build, or bumping the "
                  "version silently destroys every player's history");
    static_assert(DyeHistoryVersionLoadable(1, 1));
    static_assert(!DyeHistoryVersionLoadable(2, 1),
                  "a record from a newer build is refused");
    static_assert(!DyeHistoryVersionLoadable(0, 1), "0 was never written");

    [[nodiscard]] bool IsHandPicked(std::uint8_t a_r, std::uint8_t a_g, std::uint8_t a_b,
                                    std::span<const Dye> a_palette);

    [[nodiscard]] std::vector<DyeHistoryEntry> ChangedHandPickedColours(
        const Outfit& a_base, const Outfit& a_staged,
        std::span<const Dye> a_palette);

    // The live list for the current character, behind a lock
    namespace DyeHistory {
        void With(const std::function<void(DyeHistoryList&)>& a_fn);

        // Any thread. A consistent copy, the contract DyePalette::Snapshot has.
        // Take it once per editor open, not once per swatch per frame.
        [[nodiscard]] DyeHistoryList Snapshot();
    }  // namespace DyeHistory
}  // namespace OS
