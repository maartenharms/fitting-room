#pragma once

#include "Outfit.h"
#include "PersistenceCodec.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

// Per-NPC outfit assignments ('NPCO' co-save payload, pure logic - no engine coupling)
namespace OS {
    struct NpcKey {
        std::string   modName;
        std::uint32_t localFormID{ 0 };

        friend bool operator==(const NpcKey&, const NpcKey&) = default;
    };

    struct NpcKeyHash {
        std::size_t operator()(const NpcKey& a_key) const {
            const std::size_t h1 = std::hash<std::string>{}(a_key.modName);
            const std::size_t h2 = std::hash<std::uint32_t>{}(a_key.localFormID);
            // Standard boost-style combine - avoids the trivial XOR collision where two keys with equal hashes-of-parts
            // but swapped fields (or a zero half) would otherwise hash identically
            return h1 ^ (h2 + 0x9e3779b9U + (h1 << 6) + (h1 >> 2));
        }
    };

    struct NpcRecord {
        OutfitLibrary library;
        // Captured before Fitting Room first assigns an OBody preset to this follower
        std::string obodyBaseline;
        bool        obodyBaselineCaptured{ false };
        // Captured before Fitting Room first applies a hair colour to this follower, as a plugin plus local form ID
        // pair so the reference survives load-order changes
        std::string   hairBaselineMod;
        std::uint32_t hairBaselineLocalID{ 0 };
        bool          hairBaselineCaptured{ false };
    };

    using NpcAssignmentMap = std::unordered_map<NpcKey, NpcRecord, NpcKeyHash>;

    inline constexpr std::uint32_t kNpcRecordVersion   = 25;
    inline constexpr std::uint32_t kMaxNpcAssignments  = 512;  // guard vs corrupt count

    [[nodiscard]] inline std::vector<std::byte> EncodeNpcAssignments(const NpcAssignmentMap& a_map) {
        using namespace detail;
        std::vector<std::byte> out;
        PutU32(out, static_cast<std::uint32_t>(a_map.size()));
        for (const auto& [key, rec] : a_map) {
            PutStr(out, key.modName);
            PutU32(out, key.localFormID);
            const auto inner = Encode(rec.library);
            PutU32(out, static_cast<std::uint32_t>(inner.size()));
            out.insert(out.end(), inner.begin(), inner.end());
            PutU32(out, rec.obodyBaselineCaptured ? 1u : 0u);
            PutStr(out, rec.obodyBaseline);
            PutU32(out, rec.hairBaselineCaptured ? 1u : 0u);
            PutStr(out, rec.hairBaselineMod);
            PutU32(out, rec.hairBaselineLocalID);
        }
        return out;
    }

    [[nodiscard]] inline constexpr std::uint32_t NpcoInnerLibrVersion(std::uint32_t a_version) {
        return a_version == 1   ? 2u
               : a_version == 2 ? 3u
               : a_version == 3 ? 4u
               : a_version == 4 ? 5u
               : a_version == 5 ? 6u
               : a_version == 6 ? 6u
               : a_version == 7 ? 7u
               : a_version == 8 ? 8u
               : a_version == 9 ? 9u
               : a_version == 10 ? 10u
               : a_version == 11 ? 11u
               : a_version == 12 ? 12u
               : a_version == 13 ? 13u
               : a_version == 14 ? 14u // Frozen: NPCO v14 held the top spot for one day
               : a_version == 15 ? 15u
               // Frozen to 17, not 16, and that is A TRIAGE rather than a mapping
               : a_version == 16 ? 17u
               : a_version == 18 ? 18u
               : a_version == 19 ? 19u
               : a_version == 20 ? 20u
               : a_version == 21 ? 21u
               : a_version == 22 ? 22u
               : a_version == 23 ? 23u
               // Frozen: NPCO v24 is what 1.1.8 writes, the version live on Nexus, so every player's save carries it
               : a_version == 24 ? 24u
                                : kCodecVersion;
    }

    // Returns false only on a malformed outer structure (bad version, bad count, a truncated entry header, or an
    // innerLen that overruns the remaining bytes) - a_out is only mutated on a true return
    [[nodiscard]] inline bool DecodeNpcAssignments(std::span<const std::byte> a_bytes,
                                                    std::uint32_t a_version,
                                                    NpcAssignmentMap& a_out) {
        using namespace detail;
        if (a_version != 1 && a_version != 2 && a_version != 3 && a_version != 4 &&
            a_version != 5 && a_version != 6 && a_version != 7 && a_version != 8 &&
            a_version != 9 && a_version != 10 && a_version != 11 &&
            a_version != 12 && a_version != 13 && a_version != 14 &&
            a_version != 15 && a_version != 16 && a_version != 18 &&
            a_version != 19 && a_version != 20 && a_version != 21 &&
            a_version != 22 && a_version != 23 &&
            // 24 written down the day it stopped being current: the version 1.1.8 writes, live on Nexus, so every
            // player carries it
            a_version != 24 &&
            a_version != kNpcRecordVersion) {
            return false;
        }
        const std::uint32_t innerVersion = NpcoInnerLibrVersion(a_version);
        Reader r{ a_bytes };

        const auto count = r.U32();
        if (!r.ok || count > kMaxNpcAssignments) {
            return false;
        }

        NpcAssignmentMap tmp;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto modName     = r.Str();
            const auto localFormID = r.U32();
            const auto innerLen    = r.U32();
            if (!r.ok || !r.Need(innerLen)) {
                return false;  // truncated outer entry: reject, out left unmutated
            }
            const auto slice = a_bytes.subspan(r.pos, innerLen);
            r.pos += innerLen;  // skip past the inner library regardless of decode result

            OutfitLibrary lib;
            if (Decode(slice, innerVersion, lib)) {
                NpcRecord rec;
                rec.library = std::move(lib);
                if (a_version >= 2) {
                    rec.obodyBaselineCaptured = r.U32() != 0;
                    rec.obodyBaseline         = r.Str();
                    if (!r.ok) {
                        return false;
                    }
                }
                if (a_version >= 6) {
                    rec.hairBaselineCaptured = r.U32() != 0;
                    rec.hairBaselineMod      = r.Str();
                    rec.hairBaselineLocalID  = r.U32();
                    if (!r.ok) {
                        return false;
                    }
                }
                tmp[NpcKey{ modName, localFormID }] = std::move(rec);
            } else if (a_version >= 2) {
                // Even when the inner library is corrupt, consume the v2 baseline fields so the next outer entry stays
                // aligned
                (void)r.U32();
                (void)r.Str();
                if (a_version >= 6) {
                    (void)r.U32();
                    (void)r.Str();
                    (void)r.U32();
                }
                if (!r.ok) {
                    return false;
                }
            }
            // else: drop this entry only - the outer stream stays aligned
            // because innerLen already told us how far to skip.
        }
        if (r.pos != a_bytes.size()) {
            return false;  // trailing garbage
        }

        a_out = std::move(tmp);
        return true;
    }
}  // namespace OS
