#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace RE {
    class Actor;
}

namespace OS::MeasuredGhosts {
    // The two bits engine 24220 actually reads, and the only ones the shim may drop
    inline constexpr std::uint32_t kEngineHideMask = (1u << 0) | (1u << 1);

    inline constexpr std::uint32_t kHeadFamilyMask = kEngineHideMask |
                                                     (1u << 11) |  // 41 long hair
                                                     (1u << 12) |  // 42 circlet
                                                     (1u << 13);   // 43 ears
    inline constexpr std::uint32_t kTrackedBits = 14;

    namespace detail {
        struct Entry {
            std::atomic<std::uint32_t> actorID{ 0 };  // 0 = empty
            std::atomic<std::uint32_t> ghosts{ 0 };   // worn & ~drawn, engine bits
            std::atomic<std::uint32_t> family{ 0 };   // ditto, whole head family
        };
        inline constexpr std::size_t     kSlots = 8;
        inline std::array<Entry, kSlots> g_table{};
    }  // namespace detail

    inline constexpr double kGhostDwellSeconds = 6.0;

    namespace detail {
        // Publisher-side only, and the sweep is game-thread, so this needs no atomics: when each head-part bit was
        // first seen not drawn on this race, or 0 for "it was drawn last time we looked"
        struct Dwell {
            std::uint32_t actorID{ 0 };
            std::uint32_t raceID{ 0 };
            std::uint64_t seen{ 0 };  // eviction order; 0 is an unused entry
            double        since[kTrackedBits]{};
            std::uint32_t occupant[kTrackedBits]{};
            std::uint32_t settled{ 0 };              // what this race has confirmed
        };
        // One per (actor, race). The player plus a handful of followers, at two
        // races each while a look applies, sits well inside this.
        inline constexpr std::size_t      kDwells = 16;
        inline std::array<Dwell, kDwells> g_dwell{};
        inline std::uint64_t              g_seen = 0;

        inline Dwell& FindDwell(std::uint32_t a_actorID,
                                std::uint32_t a_raceID) noexcept {
            std::size_t oldest = 0;
            for (std::size_t i = 0; i < kDwells; ++i) {
                if (g_dwell[i].actorID == a_actorID &&
                    g_dwell[i].raceID == a_raceID) {
                    return g_dwell[i];
                }
                if (g_dwell[i].seen < g_dwell[oldest].seen) {
                    oldest = i;
                }
            }
            g_dwell[oldest]         = Dwell{};
            g_dwell[oldest].actorID = a_actorID;
            g_dwell[oldest].raceID  = a_raceID;
            return g_dwell[oldest];
        }
    }  // namespace detail

    inline void Publish(std::uint32_t a_actorID, std::uint32_t a_raceID,
                        std::uint32_t a_drawn, const std::uint32_t* a_occupants,
                        double a_now) noexcept {
        if (a_actorID == 0) {
            return;
        }
        auto& dwell = detail::FindDwell(a_actorID, a_raceID);
        dwell.seen  = ++detail::g_seen;
        std::uint32_t worn = 0;
        for (std::uint32_t bit = 0; bit < kTrackedBits; ++bit) {
            const auto mask = 1u << bit;
            if ((kHeadFamilyMask & mask) == 0) {
                continue;  // not a head-family slot; nothing here reads it
            }
            const std::uint32_t occupant = a_occupants ? a_occupants[bit] : 0u;
            if (occupant == 0) {
                continue;
            }
            worn |= mask;
            if (dwell.occupant[bit] != occupant) {
                // A different piece. Whatever its predecessor earned says
                // nothing about this one.
                dwell.occupant[bit] = occupant;
                dwell.since[bit]    = 0.0;
                dwell.settled &= ~mask;
            }
            if ((a_drawn & mask) != 0) {
                dwell.since[bit] = 0.0;
                dwell.settled &= ~mask;
                continue;
            }
            if (dwell.since[bit] == 0.0) {
                dwell.since[bit] = a_now;
            }
            if (a_now - dwell.since[bit] >= kGhostDwellSeconds) {
                dwell.settled |= mask;
            }
        }
        // Only what is actually worn
        const auto published = dwell.settled & worn;
        auto&      slot      = detail::g_table[a_actorID % detail::kSlots];
        slot.actorID.store(0, std::memory_order_relaxed);  // invalid while writing
        slot.ghosts.store(published & kEngineHideMask, std::memory_order_relaxed);
        slot.family.store(published & kHeadFamilyMask, std::memory_order_relaxed);
        slot.actorID.store(a_actorID, std::memory_order_release);
    }

    [[nodiscard]] inline bool Read(std::uint32_t a_actorID,
                                   std::uint32_t& a_out) noexcept {
        if (a_actorID == 0) {
            return false;
        }
        const auto& slot = detail::g_table[a_actorID % detail::kSlots];
        if (slot.actorID.load(std::memory_order_acquire) != a_actorID) {
            return false;
        }
        const auto ghosts = slot.ghosts.load(std::memory_order_relaxed);
        if (slot.actorID.load(std::memory_order_acquire) != a_actorID) {
            return false;
        }
        a_out = ghosts;
        return true;
    }

    [[nodiscard]] inline bool ReadHeadFamily(std::uint32_t  a_actorID,
                                             std::uint32_t& a_out) noexcept {
        if (a_actorID == 0) {
            return false;
        }
        const auto& slot = detail::g_table[a_actorID % detail::kSlots];
        if (slot.actorID.load(std::memory_order_acquire) != a_actorID) {
            return false;
        }
        const auto family = slot.family.load(std::memory_order_relaxed);
        if (slot.actorID.load(std::memory_order_acquire) != a_actorID) {
            return false;
        }
        a_out = family;
        return true;
    }

    // A load boundary tears down every actor these ids name.
    inline void Clear() noexcept {
        for (auto& slot : detail::g_table) {
            slot.actorID.store(0, std::memory_order_relaxed);
            slot.ghosts.store(0, std::memory_order_relaxed);
            slot.family.store(0, std::memory_order_relaxed);
        }
        for (auto& dwell : detail::g_dwell) {
            dwell = detail::Dwell{};
        }
        detail::g_seen = 0;
    }
}  // namespace OS::MeasuredGhosts
