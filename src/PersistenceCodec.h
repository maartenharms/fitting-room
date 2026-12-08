#pragma once

#include "Outfit.h"
#include "SkinPlan.h"  // 'SKIN': the rows below are its ActorSkin per actor

#include <array>
#include <cstddef>
#include <cstring>
#include <span>
#include <vector>

namespace OS {
    inline constexpr std::uint32_t kCodecVersion = 25;

    // How many dyed shapes one head-part slot may carry on the wire
    inline constexpr std::uint32_t kMaxDyedShapesPerHeadSlot = 32;

    // Guard against absurd allocations from corrupt data.
    inline constexpr std::uint32_t kMaxStringLen = 512;
    inline constexpr std::uint32_t kMaxOutfitCount = static_cast<std::uint32_t>(kMaxOutfits);

    namespace detail {
        inline void PutU32(std::vector<std::byte>& a_out, std::uint32_t a_v) {
            for (int i = 0; i < 4; ++i) {
                a_out.push_back(static_cast<std::byte>((a_v >> (i * 8)) & 0xFF));
            }
        }
        inline void PutU8(std::vector<std::byte>& a_out, std::uint8_t a_v) {
            a_out.push_back(static_cast<std::byte>(a_v));
        }
        inline void PutStr(std::vector<std::byte>& a_out, const std::string& a_s) {
            const std::size_t len =
                a_s.size() > kMaxStringLen ? std::size_t{ kMaxStringLen } : a_s.size();
            PutU32(a_out, static_cast<std::uint32_t>(len));
            for (std::size_t i = 0; i < len; ++i) {
                a_out.push_back(static_cast<std::byte>(a_s[i]));
            }
        }

        inline void PutBlob(std::vector<std::byte>& a_out, const std::string& a_s) {
            PutU32(a_out, static_cast<std::uint32_t>(a_s.size()));
            for (char c : a_s) {
                a_out.push_back(static_cast<std::byte>(c));
            }
        }

        // ---- one channel on the wire, in one place ----
        inline void PutChannel(std::vector<std::byte>& a_out, const DyeChannel& a_ch);

        struct Reader {
            std::span<const std::byte> data;
            std::size_t                pos{ 0 };
            bool                       ok{ true };

            bool Need(std::size_t n) {
                if (!ok || pos + n > data.size()) {
                    ok = false;
                    return false;
                }
                return true;
            }
            std::uint32_t U32() {
                if (!Need(4)) {
                    return 0;
                }
                std::uint32_t v = 0;
                for (int i = 0; i < 4; ++i) {
                    v |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[pos + i])) << (i * 8);
                }
                pos += 4;
                return v;
            }
            std::uint8_t U8() {
                if (!Need(1)) {
                    return 0;
                }
                return std::to_integer<std::uint8_t>(data[pos++]);
            }
            std::string Str() {
                const auto len = U32();
                if (!ok || len > kMaxStringLen || !Need(len)) {
                    ok = false;
                    return {};
                }
                std::string s(reinterpret_cast<const char*>(data.data() + pos), len);
                pos += len;
                return s;
            }
            std::string Blob(std::size_t a_maxLen) {
                const auto len = U32();
                if (!ok || len > a_maxLen || !Need(len)) {
                    ok = false;
                    return {};
                }
                std::string s(reinterpret_cast<const char*>(data.data() + pos), len);
                pos += len;
                return s;
            }
        };

        inline void PutChannel(std::vector<std::byte>& a_out, const DyeChannel& a_ch) {
            PutU8(a_out, a_ch.set ? 1u : 0u);
            PutU8(a_out, a_ch.r);
            PutU8(a_out, a_ch.g);
            PutU8(a_out, a_ch.b);
            PutU8(a_out, a_ch.strength);
            PutU8(a_out, a_ch.mode);
            PutU8(a_out, a_ch.secondSet ? 1u : 0u);
            PutU8(a_out, a_ch.r2);
            PutU8(a_out, a_ch.g2);
            PutU8(a_out, a_ch.b2);
            // v15: flake, then the two finish blocks, palette before player
            PutU8(a_out, a_ch.flake);
            PutU8(a_out, a_ch.palette.sheenSet ? 1u : 0u);
            PutU8(a_out, a_ch.palette.sheenR);
            PutU8(a_out, a_ch.palette.sheenG);
            PutU8(a_out, a_ch.palette.sheenB);
            PutU8(a_out, a_ch.palette.glossSet ? 1u : 0u);
            PutU8(a_out, a_ch.palette.gloss);
            PutU8(a_out, a_ch.player.sheenSet ? 1u : 0u);
            PutU8(a_out, a_ch.player.sheenR);
            PutU8(a_out, a_ch.player.sheenG);
            PutU8(a_out, a_ch.player.sheenB);
            PutU8(a_out, a_ch.player.glossSet ? 1u : 0u);
            PutU8(a_out, a_ch.player.gloss);
            // v19: the blend, behind both finish blocks rather than beside the flake it belongs with in the struct
            PutU8(a_out, a_ch.blend);
            PutU8(a_out, a_ch.cut);
        }

        // Returns false only when the stream ran out.
        [[nodiscard]] inline bool GetChannel(Reader& a_r, std::uint32_t a_version,
                                             DyeChannel& a_out) {
            const auto s = a_r.U8();
            const auto r = a_r.U8();
            const auto g = a_r.U8();
            const auto b = a_r.U8();
            if (!a_r.ok) {
                return false;
            }
            a_out = DyeChannel{ s != 0, r, g, b };
            if (a_version >= 13) {
                a_out.strength = a_r.U8();
                if (!a_r.ok) {
                    return false;
                }
            }
            // v14 and later only, and the struct defaults are what make an older record correct rather than merely
            // readable
            if (a_version >= 14) {
                a_out.mode      = a_r.U8();
                a_out.secondSet = a_r.U8() != 0;
                a_out.r2        = a_r.U8();
                a_out.g2        = a_r.U8();
                a_out.b2        = a_r.U8();
                if (!a_r.ok) {
                    return false;
                }
            }
            // v15 and later only
            if (a_version >= 15) {
                a_out.flake            = a_r.U8();
                a_out.palette.sheenSet = a_r.U8() != 0;
                a_out.palette.sheenR   = a_r.U8();
                a_out.palette.sheenG   = a_r.U8();
                a_out.palette.sheenB   = a_r.U8();
                a_out.palette.glossSet = a_r.U8() != 0;
                a_out.palette.gloss    = a_r.U8();
                a_out.player.sheenSet  = a_r.U8() != 0;
                a_out.player.sheenR    = a_r.U8();
                a_out.player.sheenG    = a_r.U8();
                a_out.player.sheenB    = a_r.U8();
                a_out.player.glossSet  = a_r.U8() != 0;
                a_out.player.gloss     = a_r.U8();
                if (!a_r.ok) {
                    return false;
                }
            }
            if (a_version >= 19) {
                a_out.blend = a_r.U8();
                if (!a_r.ok) {
                    return false;
                }
            }
            // v25 and later only
            if (a_version >= 25) {
                a_out.cut = a_r.U8();
                if (!a_r.ok) {
                    return false;
                }
            }
            return true;
        }
    }  // namespace detail

    inline std::vector<std::byte> Encode(const OutfitLibrary& a_lib) {
        using namespace detail;
        std::vector<std::byte> out;
        PutU32(out, static_cast<std::uint32_t>(a_lib.Count()));
        PutU32(out, static_cast<std::uint32_t>(a_lib.ActiveIndex() + 1));  // 0 == none

        for (const auto& o : a_lib.All()) {
            PutStr(out, o.name);
            PutU8(out, o.favorite ? 1 : 0);

            // Only non-passthrough slots are written.
            std::uint32_t count = 0;
            for (std::uint32_t b = 0; b < kBitCount; ++b) {
                if (o.EntryFor(b).kind != SlotEntry::Kind::kPassthrough) {
                    ++count;
                }
            }
            PutU32(out, count);
            for (std::uint32_t b = 0; b < kBitCount; ++b) {
                const auto& e = o.EntryFor(b);
                if (e.kind == SlotEntry::Kind::kPassthrough) {
                    continue;
                }
                PutU32(out, b);
                PutU8(out, static_cast<std::uint8_t>(e.kind));
                PutStr(out, e.style.modName);
                PutU32(out, e.style.localFormID);
            }

            std::uint32_t weaponCount = 0;
            for (std::size_t c = 0; c < kWeaponClassCount; ++c) {
                if (o.WeaponEntryFor(static_cast<WeaponClass>(c)).kind != SlotEntry::Kind::kPassthrough) {
                    ++weaponCount;
                }
            }
            PutU32(out, weaponCount);
            for (std::size_t c = 0; c < kWeaponClassCount; ++c) {
                const auto  wc = static_cast<WeaponClass>(c);
                const auto& e  = o.WeaponEntryFor(wc);
                if (e.kind == SlotEntry::Kind::kPassthrough) {
                    continue;
                }
                PutU8(out, static_cast<std::uint8_t>(c));
                PutU8(out, static_cast<std::uint8_t>(e.kind));
                PutStr(out, e.style.modName);
                PutU32(out, e.style.localFormID);
            }

            // Body dimension (v3): OBody preset name + ORefit mode
            PutStr(out, o.obodyPreset);
            PutU8(out, static_cast<std::uint8_t>(o.orefit));

            // Per-hand weapon overrides (v4)
            std::uint32_t handCount = 0;
            for (std::size_t c = 0; c < kWeaponClassCount; ++c) {
                const auto wc = static_cast<WeaponClass>(c);
                for (const auto hand : { WeaponHand::Right, WeaponHand::Left }) {
                    if (o.WeaponOverrideFor(wc, hand)) {
                        ++handCount;
                    }
                }
            }
            PutU32(out, handCount);
            for (std::size_t c = 0; c < kWeaponClassCount; ++c) {
                const auto wc = static_cast<WeaponClass>(c);
                for (const auto hand : { WeaponHand::Right, WeaponHand::Left }) {
                    const auto& over = o.WeaponOverrideFor(wc, hand);
                    if (!over) {
                        continue;
                    }
                    PutU8(out, static_cast<std::uint8_t>(c));
                    PutU8(out, static_cast<std::uint8_t>(hand));
                    PutU8(out, static_cast<std::uint8_t>(over->kind));
                    PutStr(out, over->style.modName);
                    PutU32(out, over->style.localFormID);
                }
            }

            PutU8(out, static_cast<std::uint8_t>(o.hair));

            PutU8(out, o.hairTint.set ? 1u : 0u);
            PutU8(out, o.hairTint.r);
            PutU8(out, o.hairTint.g);
            PutU8(out, o.hairTint.b);

            PutStr(out, o.hairStyle.modName);
            PutU32(out, o.hairStyle.localFormID);

            // Dye (v8, widened in v9)
            std::uint32_t dyeCount = 0;
            o.ForEachArmourDye(
                [&](std::uint32_t, const StyleRefKey&, const SlotDye&) { ++dyeCount; });
            PutU32(out, dyeCount);
            o.ForEachArmourDye([&](std::uint32_t a_bit, const StyleRefKey& a_garment,
                                   const SlotDye& a_dye) {
                PutU32(out, a_bit);
                PutStr(out, a_garment.modName);
                PutU32(out, a_garment.localFormID);
                PutU32(out, static_cast<std::uint32_t>(kDyeChannelCount));
                for (const auto& ch : a_dye.channels) {
                    PutChannel(out, ch);
                }
            });

            std::uint32_t weaponDyeCount = 0;
            o.ForEachWeaponDye(
                [&](WeaponClass, WeaponHand, const SlotDye&) { ++weaponDyeCount; });
            PutU32(out, weaponDyeCount);
            o.ForEachWeaponDye([&](WeaponClass c, WeaponHand h, const SlotDye& d) {
                PutU8(out, static_cast<std::uint8_t>(c));
                PutU8(out, static_cast<std::uint8_t>(h));
                PutU32(out, static_cast<std::uint32_t>(kDyeChannelCount));
                for (const auto& ch : d.channels) {
                    PutChannel(out, ch);
                }
            });

            // Custom body reference (v11)
            PutStr(out, o.customBodyPresetId);

            // Eye and brow type (v12)
            PutStr(out, o.eyes.modName);
            PutU32(out, o.eyes.localFormID);
            PutStr(out, o.brows.modName);
            PutU32(out, o.brows.localFormID);

            PutStr(out, o.facialHair.modName);
            PutU32(out, o.facialHair.localFormID);

            // Eye tint (v17), four bytes on exactly the terms hairTint sits on at v6: a presence bit and an RGB,
            // written unconditionally, whose cleared value is the leave-her-own-eyes-alone answer
            PutU8(out, o.eyeTint.set ? 1u : 0u);
            PutU8(out, o.eyeTint.r);
            PutU8(out, o.eyeTint.g);
            PutU8(out, o.eyeTint.b);

            // Sclera colour (v18), four bytes behind the eye colour it
            // partners, same terms: cleared means leave the white alone.
            PutU8(out, o.scleraTint.set ? 1u : 0u);
            PutU8(out, o.scleraTint.r);
            PutU8(out, o.scleraTint.g);
            PutU8(out, o.scleraTint.b);

            // Eye blend (v19), one byte behind the pair it governs
            PutU8(out, o.eyeBlend);

            // The second eye colour (v20), four bytes on the eye tint's own terms
            PutU8(out, o.eyeTint2.set ? 1u : 0u);
            PutU8(out, o.eyeTint2.r);
            PutU8(out, o.eyeTint2.g);
            PutU8(out, o.eyeTint2.b);

            // Head-part slots this load order invented (v21): horns, cat ears and anything else authored at a head-part
            // type the engine never named
            PutU32(out, static_cast<std::uint32_t>(o.customHeadParts.size()));
            for (const auto& part : o.customHeadParts) {
                PutU32(out, part.slot);
                PutStr(out, part.key.modName);
                PutU32(out, part.key.localFormID);
            }

            // Head-part dye (v22): a colour on a horn, an ear or one of the shapes a modded hair carries that is not a
            // strand
            std::uint32_t headDyeCount = 0;
            o.ForEachHeadPartDye(
                [&](std::uint32_t, const StyleRefKey&, const SlotDye&) { ++headDyeCount; });
            PutU32(out, headDyeCount);
            o.ForEachHeadPartDye([&](std::uint32_t a_slot, const StyleRefKey& a_part,
                                     const SlotDye& a_dye) {
                PutU32(out, a_slot);
                PutStr(out, a_part.modName);
                PutU32(out, a_part.localFormID);
                PutU32(out, static_cast<std::uint32_t>(kDyeChannelCount));
                for (const auto& ch : a_dye.channels) {
                    PutChannel(out, ch);
                }
            });

            // Push-up (v23): how much lift this outfit asks the body for
            PutU8(out, static_cast<std::uint8_t>(o.pushUp));
        }
        return out;
    }

    // Returns false on a version mismatch or malformed data; a_lib is only
    // mutated on success.
    inline bool Decode(std::span<const std::byte> a_bytes, std::uint32_t a_version,
                       OutfitLibrary& a_lib) {
        using namespace detail;
        if (a_version != 1 && a_version != 2 && a_version != 3 && a_version != 4 &&
            a_version != 5 && a_version != 6 && a_version != 7 && a_version != 8 &&
            a_version != 9 && a_version != 10 && a_version != 11 &&
            a_version != 12 && a_version != 13 && a_version != 14 &&
            a_version != 15 && a_version != 16 && a_version != 17 &&
            a_version != 18 && a_version != 19 && a_version != 20 &&
            a_version != 21 &&
            a_version != 22 &&
            a_version != 23 &&
            // 24: what 1.1.8 writes, live on Nexus, so every player's save
            // carries it and refusing it would empty every library out there.
            a_version != 24 &&
            a_version != kCodecVersion) {
            return false;
        }
        Reader r{ a_bytes };

        const auto count  = r.U32();
        const auto active = r.U32();
        if (!r.ok || count > kMaxOutfitCount || active > count) {
            return false;
        }

        OutfitLibrary tmp;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto name = r.Str();
            const auto fav  = r.U8();
            if (!r.ok) {
                return false;
            }
            const int idx = tmp.Create(name);
            if (idx < 0) {
                return false;
            }
            auto* o    = tmp.At(static_cast<std::size_t>(idx));
            o->favorite = fav != 0;

            const auto slots = r.U32();
            if (!r.ok || slots > kBitCount) {
                return false;
            }
            for (std::uint32_t s = 0; s < slots; ++s) {
                const auto bit  = r.U32();
                const auto kind = r.U8();
                const auto mod  = r.Str();
                const auto fid  = r.U32();
                if (!r.ok || bit >= kBitCount || kind > static_cast<std::uint8_t>(SlotEntry::Kind::kHide)) {
                    return false;
                }
                if (kind == static_cast<std::uint8_t>(SlotEntry::Kind::kStyle)) {
                    o->SetStyle(bit, StyleRefKey{ mod, fid });
                } else if (kind == static_cast<std::uint8_t>(SlotEntry::Kind::kHide)) {
                    o->SetHiddenWithRestore(bit, StyleRefKey{ mod, fid });
                }
            }

            if (a_version == 1) {
                continue;  // v1 bytes stop here - no weapon block; leave it all-passthrough
            }

            const auto weaponCount = r.U32();
            if (!r.ok || weaponCount > 256) {
                return false;
            }
            for (std::uint32_t w = 0; w < weaponCount; ++w) {
                const auto classIdx = r.U8();
                const auto kind     = r.U8();
                const auto mod      = r.Str();
                const auto fid      = r.U32();
                if (!r.ok) {
                    return false;
                }
                if (classIdx >= kWeaponClassCount ||
                    kind > static_cast<std::uint8_t>(SlotEntry::Kind::kHide)) {
                    continue;  // forward-tolerant: unknown class/kind, consumed and skipped
                }
                const auto wc = static_cast<WeaponClass>(classIdx);
                if (kind == static_cast<std::uint8_t>(SlotEntry::Kind::kStyle)) {
                    o->SetWeaponStyle(wc, StyleRefKey{ mod, fid });
                } else if (kind == static_cast<std::uint8_t>(SlotEntry::Kind::kHide)) {
                    o->SetWeaponHide(wc);
                }
            }

            if (a_version == 2) {
                continue;  // v2 bytes stop here - no body block; leave it at "no change"
            }

            const auto preset = r.Str();
            const auto mode   = r.U8();
            if (!r.ok) {
                return false;
            }
            o->obodyPreset = preset;
            o->orefit      = (mode <= static_cast<std::uint8_t>(ORefitMode::kFollowOBody))
                                 ? static_cast<ORefitMode>(mode)
                                 : ORefitMode::kDefault;

            if (a_version == 3) {
                continue;
            }

            const auto handCount = r.U32();
            if (!r.ok || handCount > 256) {
                return false;
            }
            for (std::uint32_t h = 0; h < handCount; ++h) {
                const auto classIdx = r.U8();
                const auto handByte = r.U8();
                const auto kind     = r.U8();
                const auto mod      = r.Str();
                const auto fid      = r.U32();
                if (!r.ok) {
                    return false;
                }
                if (classIdx >= kWeaponClassCount ||
                    (handByte != static_cast<std::uint8_t>(WeaponHand::Right) &&
                     handByte != static_cast<std::uint8_t>(WeaponHand::Left)) ||
                    kind > static_cast<std::uint8_t>(SlotEntry::Kind::kHide)) {
                    continue;
                }
                const auto wc   = static_cast<WeaponClass>(classIdx);
                const auto hand = static_cast<WeaponHand>(handByte);
                if (!SupportsHandOverrides(wc)) {
                    continue;
                }
                if (kind == static_cast<std::uint8_t>(SlotEntry::Kind::kStyle)) {
                    o->SetWeaponStyle(wc, StyleRefKey{ mod, fid }, hand);
                } else if (kind == static_cast<std::uint8_t>(SlotEntry::Kind::kHide)) {
                    o->SetWeaponHide(wc, hand);
                } else {
                    o->SetWeaponPassthrough(wc, hand);
                }
            }

            if (a_version == 4) {
                continue;  // v4 bytes stop here; leave hair at kAuto
            }

            const auto hairByte = r.U8();
            if (!r.ok) {
                return false;
            }
            o->hair = (hairByte <= static_cast<std::uint8_t>(HairMode::kHide))
                          ? static_cast<HairMode>(hairByte)
                          : HairMode::kAuto;

            if (a_version == 5) {
                continue;  // v5 bytes stop here; leave hairTint disabled
            }

            const auto tintSet = r.U8();
            const auto tintR   = r.U8();
            const auto tintG   = r.U8();
            const auto tintB   = r.U8();
            if (!r.ok) {
                return false;
            }
            o->hairTint = HairTint{ tintSet != 0, tintR, tintG, tintB };

            if (a_version == 6) {
                continue;  // v6 bytes stop here; leave hairStyle empty
            }

            auto styleMod = r.Str();
            auto styleID  = r.U32();
            if (!r.ok) {
                return false;
            }
            o->hairStyle = StyleRefKey{ std::move(styleMod), styleID };

            if (a_version == 7) {
                continue;  // v7 bytes stop here; leave every dye channel off
            }

            const auto dyeCount = r.U32();
            if (!r.ok) {
                return false;
            }
            if (dyeCount > (a_version >= 24 ? kMaxArmourDyes : kBitCount)) {
                return false;
            }
            for (std::uint32_t d = 0; d < dyeCount; ++d) {
                const auto bit = r.U32();
                if (!r.ok) {
                    return false;
                }
                // v24's garment half of the key. Read before the channel count
                // so the record reads in the order it was written.
                StyleRefKey garment;
                if (a_version >= 24) {
                    auto mod = r.Str();
                    auto id  = r.U32();
                    if (!r.ok) {
                        return false;
                    }
                    garment = StyleRefKey{ std::move(mod), id };
                }
                std::size_t wireChannels = 3;
                if (a_version >= 9) {
                    const auto n = r.U32();
                    if (!r.ok) {
                        return false;
                    }
                    // A same-version writer never emits more than it has channels for, and an absurd count here would
                    // otherwise spin this loop over the rest of the buffer
                    if (n > kBitCount) {
                        return false;
                    }
                    wireChannels = n;
                }
                SlotDye staged{};
                for (std::size_t c = 0; c < wireChannels; ++c) {
                    DyeChannel ch;
                    if (!GetChannel(r, a_version, ch)) {
                        return false;
                    }
                    if (c < kDyeChannelCount) {
                        staged.channels[c] = ch;
                    }
                }
                // The two versions take different doors, and it is the whole migration. v24 carries its own key, so it
                // is written straight through
                if (a_version >= 24) {
                    o->SetArmourDye(bit, garment, staged);
                } else {
                    for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                        if (staged.channels[c].set) {
                            o->SetDye(bit, static_cast<DyeChannelId>(c),
                                      staged.channels[c]);
                        }
                    }
                }
            }

            if (a_version < 10) {
                continue;  // v9 bytes stop here: no weapon dye at all
            }

            const auto weaponDyeCount = r.U32();
            if (!r.ok) {
                return false;
            }
            if (weaponDyeCount > kWeaponClassCount * kWeaponHandCount) {
                return false;
            }
            for (std::uint32_t d = 0; d < weaponDyeCount; ++d) {
                const auto clsByte  = r.U8();
                const auto handByte = r.U8();
                const auto n        = r.U32();
                if (!r.ok) {
                    return false;
                }
                // An absurd count here would otherwise spin this loop over the
                // rest of the buffer. Same ceiling as the armour block.
                if (n > kBitCount) {
                    return false;
                }
                const bool known = clsByte < kWeaponClassCount &&
                                   handByte < kWeaponHandCount;
                const auto cls  = static_cast<WeaponClass>(clsByte);
                const auto hand = static_cast<WeaponHand>(handByte);
                // Materialise the override before reading its channels
                if (known && hand != WeaponHand::Both) {
                    o->ClearWeaponDye(cls, hand);
                }
                for (std::uint32_t c = 0; c < n; ++c) {
                    DyeChannel ch;
                    if (!GetChannel(r, a_version, ch)) {
                        return false;
                    }
                    if (known && c < kDyeChannelCount) {
                        o->SetWeaponDye(cls, static_cast<DyeChannelId>(c), ch, hand);
                    }
                }
            }

            if (a_version >= 11) {
                o->customBodyPresetId = r.Str();
                if (!r.ok) {
                    return false;
                }
                if (!o->customBodyPresetId.empty()) {
                    o->obodyPreset.clear();
                }
            }

            if (a_version < 12) {
                continue;  // v11 bytes stop here; no eyes, no brows
            }

            auto eyesMod   = r.Str();
            auto eyesID    = r.U32();
            auto browsMod  = r.Str();
            auto browsID   = r.U32();
            if (!r.ok) {
                return false;
            }
            o->eyes  = StyleRefKey{ std::move(eyesMod), eyesID };
            o->brows = StyleRefKey{ std::move(browsMod), browsID };

            if (a_version < 16) {
                continue;  // v15 bytes stop here; no facial hair
            }

            auto facialMod = r.Str();
            auto facialID  = r.U32();
            if (!r.ok) {
                return false;
            }
            o->facialHair = StyleRefKey{ std::move(facialMod), facialID };

            if (a_version < 17) {
                continue;  // v16 bytes stop here; leave eyeTint disabled
            }

            const auto eyeSet = r.U8();
            const auto eyeR   = r.U8();
            const auto eyeG   = r.U8();
            const auto eyeB   = r.U8();
            if (!r.ok) {
                return false;
            }
            o->eyeTint = HairTint{ eyeSet != 0, eyeR, eyeG, eyeB };

            if (a_version < 18) {
                continue;  // v17 bytes stop here; leave the sclera alone
            }

            const auto sclSet = r.U8();
            const auto sclR   = r.U8();
            const auto sclG   = r.U8();
            const auto sclB   = r.U8();
            if (!r.ok) {
                return false;
            }
            o->scleraTint = HairTint{ sclSet != 0, sclR, sclG, sclB };

            if (a_version < 19) {
                continue;  // v18 bytes stop here; the eye keeps its own default
            }

            const auto eyeBlend = r.U8();
            if (!r.ok) {
                return false;
            }
            o->eyeBlend = eyeBlend;

            if (a_version < 20) {
                continue;  // v19 bytes stop here; the eye takes one colour
            }

            const auto e2Set = r.U8();
            const auto e2R   = r.U8();
            const auto e2G   = r.U8();
            const auto e2B   = r.U8();
            if (!r.ok) {
                return false;
            }
            o->eyeTint2 = HairTint{ e2Set != 0, e2R, e2G, e2B };

            if (a_version < 21) {
                continue;  // v20 bytes stop here; no invented head-part slots
            }

            const auto slotCount = r.U32();
            if (!r.ok) {
                return false;
            }
            // Bounded before it is trusted, the way kMaxNpcAssignments bounds its own count
            if (slotCount > kMaxCustomHeadParts) {
                return false;
            }
            o->customHeadParts.clear();
            o->customHeadParts.reserve(slotCount);
            for (std::uint32_t s = 0; s < slotCount; ++s) {
                const auto slot = r.U32();
                auto       mod  = r.Str();
                const auto id   = r.U32();
                if (!r.ok) {
                    return false;
                }
                o->customHeadParts.push_back(
                    CustomHeadPartRef{ slot, StyleRefKey{ std::move(mod), id } });
            }

            if (a_version < 22) {
                continue;  // v21 bytes stop here; no head part carries a colour
            }

            const auto headDyeCount = r.U32();
            if (!r.ok) {
                return false;
            }
            if (headDyeCount > kMaxCustomHeadParts * kMaxDyedShapesPerHeadSlot) {
                return false;
            }
            for (std::uint32_t d = 0; d < headDyeCount; ++d) {
                const auto slotNum = r.U32();
                auto       partMod = r.Str();
                const auto partId  = r.U32();
                const auto n       = r.U32();
                if (!r.ok) {
                    return false;
                }
                // An absurd channel count would spin this loop over the rest of
                // the buffer. Same ceiling as the armour and weapon blocks.
                if (n > kBitCount) {
                    return false;
                }
                const StyleRefKey part{ std::move(partMod), partId };
                for (std::uint32_t c = 0; c < n; ++c) {
                    DyeChannel ch;
                    if (!GetChannel(r, a_version, ch)) {
                        return false;
                    }
                    if (c < kDyeChannelCount) {
                        o->SetHeadPartDye(slotNum, part, static_cast<DyeChannelId>(c),
                                          ch);
                    }
                }
            }

            if (a_version < 23) {
                continue;  // v22 bytes stop here; no outfit asks for lift
            }

            const auto push = r.U8();
            if (!r.ok) {
                return false;
            }
            // Range checked exactly as orefit's mode is: a byte from a future writer with more levels falls back to
            // kNone rather than becoming a mode PushUpStrength has no arm for
            o->pushUp = (push <= static_cast<std::uint8_t>(PushUpMode::kFull))
                            ? static_cast<PushUpMode>(push)
                            : PushUpMode::kNone;
        }
        if (r.pos != a_bytes.size()) {
            return false;  // trailing garbage
        }

        a_lib = std::move(tmp);
        if (active > 0) {
            a_lib.Activate(active - 1);
        } else {
            a_lib.Deactivate();
        }
        return true;
    }

    // -----------------------------------------------------------------------
    [[nodiscard]] inline std::vector<std::byte> EncodeHairBaseline(
        const std::string& a_modName, std::uint32_t a_localFormID) {
        using namespace detail;
        std::vector<std::byte> out;
        PutStr(out, a_modName);
        PutU32(out, a_localFormID);
        return out;
    }

    // Returns false on truncated bytes, trailing garbage, or an empty mod name; a_modName/a_localFormID must not be
    // trusted when it does
    [[nodiscard]] inline bool DecodeHairBaseline(std::span<const std::byte> a_bytes,
                                                 std::string&               a_modName,
                                                 std::uint32_t&             a_localFormID) {
        using namespace detail;
        Reader r{ a_bytes };
        a_modName     = r.Str();
        a_localFormID = r.U32();
        return r.ok && r.pos == a_bytes.size() && !a_modName.empty();
    }

    // -----------------------------------------------------------------------
    struct HeadPartBaselineRow {
        std::uint32_t slot{ 0 };
        std::string   modName;
        std::uint32_t localFormID{ 0 };

        friend bool operator==(const HeadPartBaselineRow&,
                               const HeadPartBaselineRow&) = default;
    };

    // A corrupt record can claim any count, so the decoder bounds it before trusting it
    inline constexpr std::uint32_t kMaxHeadPartBaselineRows = 128;

    [[nodiscard]] inline std::vector<std::byte> EncodeHeadPartBaseline(
        const std::vector<HeadPartBaselineRow>& a_rows) {
        using namespace detail;
        std::vector<std::byte> out;
        PutU32(out, static_cast<std::uint32_t>(a_rows.size()));
        for (const auto& row : a_rows) {
            PutU32(out, row.slot);
            PutStr(out, row.modName);
            PutU32(out, row.localFormID);
        }
        return out;
    }

    // Returns false on a truncated record, trailing garbage, or a count past the cap, and a_out must not be trusted
    // when it does
    [[nodiscard]] inline bool DecodeHeadPartBaseline(std::span<const std::byte>        a_bytes,
                                                     std::vector<HeadPartBaselineRow>& a_out) {
        using namespace detail;
        Reader r{ a_bytes };
        const auto count = r.U32();
        if (!r.ok || count > kMaxHeadPartBaselineRows) {
            return false;
        }
        std::vector<HeadPartBaselineRow> tmp;
        tmp.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            HeadPartBaselineRow row;
            row.slot        = r.U32();
            row.modName     = r.Str();
            row.localFormID = r.U32();
            if (!r.ok || (row.modName.empty() && row.localFormID != 0)) {
                return false;
            }
            tmp.push_back(std::move(row));
        }
        if (!r.ok || r.pos != a_bytes.size()) {
            return false;
        }
        a_out = std::move(tmp);
        return true;
    }

    // -----------------------------------------------------------------------
    struct SkinRow {
        std::string          npcMod;
        std::uint32_t        npcLocal{ 0 };
        SkinPlan::ActorSkin  skin;

        friend bool operator==(const SkinRow&, const SkinRow&) = default;
    };

    // Ceilings a corrupt record cannot talk its way past
    inline constexpr std::uint32_t kMaxSkinRows           = 256;
    inline constexpr std::uint32_t kMaxSkinWrittenPerActor = 1024;
    // Head rows per actor: a face, a mouth and a handful of overlay clones,
    // a few slots each. A hundred is already generous.
    inline constexpr std::uint32_t kMaxSkinHeadPerActor = 256;
    inline constexpr std::uint32_t kMaxSkinBarePerActor = 256;

    inline constexpr std::uint32_t kSkinLayoutV1 = 1;
    inline constexpr std::uint32_t kSkinLayoutV2 = 2;
    inline constexpr std::uint32_t kSkinLayoutV3 = 3;
    inline constexpr std::uint32_t kSkinLayout   = kSkinLayoutV3;

    [[nodiscard]] inline std::vector<std::byte> EncodeSkinRows(const std::vector<SkinRow>& a_rows) {
        using namespace detail;
        std::vector<std::byte> out;
        PutU32(out, static_cast<std::uint32_t>(a_rows.size()));
        for (const auto& row : a_rows) {
            PutStr(out, row.npcMod);
            PutU32(out, row.npcLocal);
            PutStr(out, row.skin.pack);
            PutU32(out, static_cast<std::uint32_t>(row.skin.written.size()));
            for (const auto& w : row.skin.written) {
                PutStr(out, w.armorMod);
                PutU32(out, w.armorLocal);
                PutStr(out, w.addonMod);
                PutU32(out, w.addonLocal);
                PutStr(out, w.node);
                PutU8(out, w.slot);
                PutStr(out, w.original);
            }
            // v2: the head rows.
            PutU32(out, static_cast<std::uint32_t>(row.skin.head.size()));
            for (const auto& h : row.skin.head) {
                PutStr(out, h.node);
                PutU8(out, h.slot);
                PutStr(out, h.original);
            }
            PutU32(out, static_cast<std::uint32_t>(row.skin.bare.size()));
            for (const auto& b : row.skin.bare) {
                PutStr(out, b.node);
                PutU8(out, b.slot);
                PutStr(out, b.original);
            }
        }
        return out;
    }

    // Returns false on a truncated record, trailing garbage, a count past a cap, or a row with an empty plugin name;
    // a_out is only mutated on success
    [[nodiscard]] inline bool DecodeSkinRows(std::span<const std::byte> a_bytes,
                                             std::vector<SkinRow>&      a_out,
                                             std::uint32_t              a_layout = kSkinLayout) {
        using namespace detail;
        if (a_layout < kSkinLayoutV1 || a_layout > kSkinLayout) {
            return false;
        }
        Reader     r{ a_bytes };
        const auto count = r.U32();
        if (!r.ok || count > kMaxSkinRows) {
            return false;
        }
        std::vector<SkinRow> tmp;
        tmp.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            SkinRow row;
            row.npcMod    = r.Str();
            row.npcLocal  = r.U32();
            row.skin.pack = r.Str();
            const auto written = r.U32();
            if (!r.ok || row.npcMod.empty() || written > kMaxSkinWrittenPerActor) {
                return false;
            }
            row.skin.written.reserve(written);
            for (std::uint32_t j = 0; j < written; ++j) {
                SkinPlan::Written w;
                w.armorMod   = r.Str();
                w.armorLocal = r.U32();
                w.addonMod   = r.Str();
                w.addonLocal = r.U32();
                w.node       = r.Str();
                w.slot       = r.U8();
                w.original   = r.Str();
                // An empty original is a row, not a fault: a slot that showed no path at all before it was written is a
                // real thing to put back
                if (!r.ok || w.armorMod.empty() || w.addonMod.empty() || w.slot >= 8) {
                    return false;
                }
                row.skin.written.push_back(std::move(w));
            }
            if (a_layout >= kSkinLayoutV2) {
                const auto heads = r.U32();
                if (!r.ok || heads > kMaxSkinHeadPerActor) {
                    return false;
                }
                row.skin.head.reserve(heads);
                for (std::uint32_t j = 0; j < heads; ++j) {
                    SkinPlan::HeadWritten h;
                    h.node     = r.Str();
                    h.slot     = r.U8();
                    h.original = r.Str();
                    if (!r.ok || h.node.empty() || h.slot >= 8) {
                        return false;
                    }
                    row.skin.head.push_back(std::move(h));
                }
            }
            if (a_layout >= kSkinLayoutV3) {
                const auto bares = r.U32();
                if (!r.ok || bares > kMaxSkinBarePerActor) {
                    return false;
                }
                row.skin.bare.reserve(bares);
                for (std::uint32_t j = 0; j < bares; ++j) {
                    SkinPlan::HeadWritten b;
                    b.node     = r.Str();
                    b.slot     = r.U8();
                    b.original = r.Str();
                    if (!r.ok || b.node.empty() || b.slot >= 8) {
                        return false;
                    }
                    row.skin.bare.push_back(std::move(b));
                }
            }
            tmp.push_back(std::move(row));
        }
        if (!r.ok || r.pos != a_bytes.size()) {
            return false;
        }
        a_out = std::move(tmp);
        return true;
    }

    // -----------------------------------------------------------------------
    [[nodiscard]] inline std::vector<std::byte> EncodeCharacterSex(bool a_female) {
        using namespace detail;
        std::vector<std::byte> out;
        PutU8(out, a_female ? 1u : 0u);
        return out;
    }

    // Returns false on truncated bytes or trailing garbage; a_female is only
    // written on success.
    [[nodiscard]] inline bool DecodeCharacterSex(std::span<const std::byte> a_bytes,
                                                 bool&                      a_female) {
        using namespace detail;
        Reader     r{ a_bytes };
        const auto v = r.U8();
        if (!r.ok || r.pos != a_bytes.size()) {
            return false;
        }
        a_female = v != 0;
        return true;
    }

    // -----------------------------------------------------------------------
    inline constexpr std::size_t kFaceSliderCount = 19;
    inline constexpr std::size_t kFacePresetCount = 4;
    inline constexpr float kFaceSliderUnset = 3.402823466e+38f;  // FLT_MAX

    struct FaceSliders {
        std::array<float, kFaceSliderCount>        morphs{};
        std::array<std::int32_t, kFacePresetCount> parts{};
    };

    // Anything the engine would not have written by itself
    [[nodiscard]] inline bool FaceSlidersAnySet(const FaceSliders& a_in) {
        for (const float m : a_in.morphs) {
            if (m < 1.0e30f) return true;
        }
        for (const std::int32_t p : a_in.parts) {
            if (p != -1) return true;
        }
        return false;
    }

    [[nodiscard]] inline std::vector<std::byte> EncodeFaceSliders(const FaceSliders& a_in) {
        using namespace detail;
        std::vector<std::byte> out;
        PutU32(out, static_cast<std::uint32_t>(kFaceSliderCount));
        for (const float m : a_in.morphs) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &m, sizeof(bits));
            PutU32(out, bits);
        }
        PutU32(out, static_cast<std::uint32_t>(kFacePresetCount));
        for (const std::int32_t p : a_in.parts) {
            PutU32(out, static_cast<std::uint32_t>(p));
        }
        return out;
    }

    // Returns false on a wrong count, truncated bytes or trailing garbage;
    // a_out is only written on success.
    [[nodiscard]] inline bool DecodeFaceSliders(std::span<const std::byte> a_bytes,
                                                FaceSliders&               a_out) {
        using namespace detail;
        Reader      r{ a_bytes };
        FaceSliders tmp{};
        if (r.U32() != kFaceSliderCount) return false;
        for (float& m : tmp.morphs) {
            const std::uint32_t bits = r.U32();
            std::memcpy(&m, &bits, sizeof(m));
        }
        if (r.U32() != kFacePresetCount) return false;
        for (std::int32_t& p : tmp.parts) {
            p = static_cast<std::int32_t>(r.U32());
        }
        if (!r.ok || r.pos != a_bytes.size()) {
            return false;
        }
        a_out = tmp;
        return true;
    }

    // -----------------------------------------------------------------------
    [[nodiscard]] inline std::vector<std::byte> EncodeLookFaceTint(const std::string& a_jslot) {
        using namespace detail;
        std::vector<std::byte> out;
        PutStr(out, a_jslot);
        return out;
    }

    // Returns false on truncated bytes, trailing garbage, or an empty name; a_jslot must not be trusted when it does
    [[nodiscard]] inline bool DecodeLookFaceTint(std::span<const std::byte> a_bytes,
                                                 std::string&               a_jslot) {
        using namespace detail;
        Reader r{ a_bytes };
        a_jslot = r.Str();
        return r.ok && r.pos == a_bytes.size() && !a_jslot.empty();
    }

    [[nodiscard]] inline std::vector<std::byte> EncodeSkinToneHold(
        std::uint8_t a_r, std::uint8_t a_g, std::uint8_t a_b, float a_strength) {
        using namespace detail;
        const float clamped = a_strength < 0.0f   ? 0.0f
                              : a_strength > 1.0f ? 1.0f
                                                  : a_strength;
        std::vector<std::byte> out;
        PutU8(out, a_r);
        PutU8(out, a_g);
        PutU8(out, a_b);
        PutU8(out, static_cast<std::uint8_t>(clamped * 255.0f + 0.5f));
        return out;
    }

    [[nodiscard]] inline bool DecodeSkinToneHold(std::span<const std::byte> a_bytes,
                                                 std::uint8_t& a_r, std::uint8_t& a_g,
                                                 std::uint8_t& a_b, float& a_strength) {
        using namespace detail;
        Reader     r{ a_bytes };
        const auto rr = r.U8();
        const auto gg = r.U8();
        const auto bb = r.U8();
        const auto ss = r.U8();
        if (!r.ok || r.pos != a_bytes.size()) {
            return false;
        }
        a_r        = static_cast<std::uint8_t>(rr);
        a_g        = static_cast<std::uint8_t>(gg);
        a_b        = static_cast<std::uint8_t>(bb);
        a_strength = static_cast<float>(ss) / 255.0f;
        return true;
    }

    [[nodiscard]] inline std::vector<std::byte> EncodeOverlayBaseline(
        const std::string& a_overlaysJson) {
        using namespace detail;
        std::vector<std::byte> out;
        PutBlob(out, a_overlaysJson);
        return out;
    }

    [[nodiscard]] inline bool DecodeOverlayBaseline(std::span<const std::byte> a_bytes,
                                                    std::string&               a_out) {
        using namespace detail;
        Reader      r{ a_bytes };
        std::string tmp = r.Blob(a_bytes.size());
        if (!r.ok || r.pos != a_bytes.size()) {
            return false;
        }
        a_out = std::move(tmp);
        return true;
    }

    // -----------------------------------------------------------------------
    struct RuleRecordFields {
        std::string rulesJson;  // RuleCodec::RulesToJson(...), Json::writeString'd
        bool        engineEnabled{ true };
        bool        pinned{ false };
        std::string pinnedName;
        std::string lastAppliedRuleId;
        std::vector<std::string> disabledPackIds;

        friend bool operator==(const RuleRecordFields&, const RuleRecordFields&) = default;
    };

    [[nodiscard]] inline std::vector<std::byte> EncodeRuleState(const RuleRecordFields& a_f) {
        using namespace detail;
        std::vector<std::byte> out;
        PutBlob(out, a_f.rulesJson);
        PutU8(out, a_f.engineEnabled ? 1u : 0u);
        PutU8(out, a_f.pinned ? 1u : 0u);
        PutStr(out, a_f.pinnedName);
        PutStr(out, a_f.lastAppliedRuleId);
        PutU32(out, static_cast<std::uint32_t>(a_f.disabledPackIds.size()));
        for (const auto& id : a_f.disabledPackIds) {
            PutStr(out, id);
        }
        return out;
    }

    [[nodiscard]] inline bool DecodeRuleState(std::span<const std::byte> a_bytes,
                                              RuleRecordFields&           a_out) {
        using namespace detail;
        Reader           r{ a_bytes };
        RuleRecordFields tmp;

        tmp.rulesJson = r.Blob(a_bytes.size());
        if (!r.ok) {
            return false;
        }

        const auto engineByte     = r.U8();
        const auto pinnedByte     = r.U8();
        tmp.pinnedName            = r.Str();
        tmp.lastAppliedRuleId     = r.Str();
        const auto idCount        = r.U32();
        if (!r.ok || idCount > 4096) {
            return false;
        }
        tmp.disabledPackIds.reserve(idCount);
        for (std::uint32_t i = 0; i < idCount; ++i) {
            tmp.disabledPackIds.push_back(r.Str());
        }
        if (!r.ok || r.pos != a_bytes.size()) {
            return false;  // truncated or trailing garbage
        }
        tmp.engineEnabled = engineByte != 0;
        tmp.pinned        = pinnedByte != 0;
        a_out             = std::move(tmp);
        return true;
    }

    // -----------------------------------------------------------------------
    inline constexpr std::uint32_t kDefaultLookVersion = 4;

    // One pinned slot on the wire
    struct DefaultLookSlotRecord {
        std::uint32_t slot{ 0 };
        std::string   mod;
        std::uint32_t id{ 0 };

        friend bool operator==(const DefaultLookSlotRecord&,
                               const DefaultLookSlotRecord&) = default;
    };

    struct DefaultLookRecord {
        std::string modAndId;  // "Plugin.esp|0008F0"
        std::string hairMod;
        std::uint32_t hairId{ 0 };
        std::string eyesMod;
        std::uint32_t eyesId{ 0 };
        std::string browsMod;
        std::uint32_t browsId{ 0 };
        std::string facialMod;    // v2
        std::uint32_t facialId{ 0 };  // v2
        // v3, and a separate flag rather than a sentinel colour
        bool          hairTintSet{ false };
        std::uint8_t  hairTintR{ 0 };
        std::uint8_t  hairTintG{ 0 };
        std::uint8_t  hairTintB{ 0 };
        std::vector<DefaultLookSlotRecord> customHeadParts;  // v4

        friend bool operator==(const DefaultLookRecord&, const DefaultLookRecord&) = default;
    };

    struct DefaultBodyRecord {
        std::string modAndId;
        std::string installed;
        std::string customId;

        friend bool operator==(const DefaultBodyRecord&, const DefaultBodyRecord&) = default;
    };

    // A corrupt count must not make us allocate without bound
    inline constexpr std::uint32_t kMaxDefaultEntries = 4096;

    [[nodiscard]] inline std::vector<std::byte> EncodeDefaultLooks(
        const std::vector<DefaultLookRecord>& a_rows) {
        using namespace detail;
        std::vector<std::byte> out;
        PutU32(out, static_cast<std::uint32_t>(a_rows.size()));
        for (const auto& r : a_rows) {
            PutStr(out, r.modAndId);
            PutStr(out, r.hairMod);
            PutU32(out, r.hairId);
            PutStr(out, r.eyesMod);
            PutU32(out, r.eyesId);
            PutStr(out, r.browsMod);
            PutU32(out, r.browsId);
            PutStr(out, r.facialMod);
            PutU32(out, r.facialId);
            PutU8(out, r.hairTintSet ? 1u : 0u);
            PutU8(out, r.hairTintR);
            PutU8(out, r.hairTintG);
            PutU8(out, r.hairTintB);
            PutU32(out, static_cast<std::uint32_t>(r.customHeadParts.size()));
            for (const auto& part : r.customHeadParts) {
                PutU32(out, part.slot);
                PutStr(out, part.mod);
                PutU32(out, part.id);
            }
        }
        return out;
    }

    // False on a truncated record, trailing garbage or an absurd count, and a_out must not be trusted when it does
    [[nodiscard]] inline bool DecodeDefaultLooks(std::span<const std::byte> a_bytes,
                                                 std::uint32_t a_version,
                                                 std::vector<DefaultLookRecord>& a_out) {
        using namespace detail;
        if (a_version != 1 && a_version != 2 && a_version != 3 && a_version != 4) {
            return false;
        }
        Reader r{ a_bytes };
        const auto count = r.U32();
        if (!r.ok || count > kMaxDefaultEntries) {
            return false;
        }
        std::vector<DefaultLookRecord> tmp;
        tmp.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            DefaultLookRecord row;
            row.modAndId = r.Str();
            row.hairMod  = r.Str();
            row.hairId   = r.U32();
            row.eyesMod  = r.Str();
            row.eyesId   = r.U32();
            row.browsMod = r.Str();
            row.browsId  = r.U32();
            if (a_version >= 2) {
                row.facialMod = r.Str();
                row.facialId  = r.U32();
            }
            if (a_version >= 3) {
                row.hairTintSet = r.U8() != 0;
                row.hairTintR   = r.U8();
                row.hairTintG   = r.U8();
                row.hairTintB   = r.U8();
            }
            if (a_version >= 4) {
                const auto slots = r.U32();
                if (!r.ok || slots > kMaxCustomHeadParts) {
                    return false;
                }
                row.customHeadParts.reserve(slots);
                for (std::uint32_t j = 0; j < slots; ++j) {
                    DefaultLookSlotRecord part;
                    part.slot = r.U32();
                    part.mod  = r.Str();
                    part.id   = r.U32();
                    row.customHeadParts.push_back(std::move(part));
                }
            }
            tmp.push_back(std::move(row));
        }
        if (!r.ok || r.pos != a_bytes.size()) {
            return false;
        }
        a_out = std::move(tmp);
        return true;
    }

    [[nodiscard]] inline std::vector<std::byte> EncodeDefaultBodies(
        const std::vector<DefaultBodyRecord>& a_rows) {
        using namespace detail;
        std::vector<std::byte> out;
        PutU32(out, static_cast<std::uint32_t>(a_rows.size()));
        for (const auto& r : a_rows) {
            PutStr(out, r.modAndId);
            PutStr(out, r.installed);
            PutStr(out, r.customId);
        }
        return out;
    }

    [[nodiscard]] inline bool DecodeDefaultBodies(std::span<const std::byte> a_bytes,
                                                  std::vector<DefaultBodyRecord>& a_out) {
        using namespace detail;
        Reader r{ a_bytes };
        const auto count = r.U32();
        if (!r.ok || count > kMaxDefaultEntries) {
            return false;
        }
        std::vector<DefaultBodyRecord> tmp;
        tmp.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            DefaultBodyRecord row;
            row.modAndId  = r.Str();
            row.installed = r.Str();
            row.customId  = r.Str();
            tmp.push_back(std::move(row));
        }
        if (!r.ok || r.pos != a_bytes.size()) {
            return false;
        }
        a_out = std::move(tmp);
        return true;
    }
}  // namespace OS
