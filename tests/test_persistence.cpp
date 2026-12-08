// Codec tests. No SKSE, no engine: Encode/Decode operate on plain bytes.
#include "DyeBlend.h"
#include "NpcAssignments.h"
#include "Outfit.h"
#include "PersistenceCodec.h"

#include <cstdio>
#include <unordered_map>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

// Little-endian u32, matching the codec's on-disk layout. Lets a test
// hand-build a corrupt buffer that Encode() would never emit.
static void PutLE32(std::vector<std::byte>& a_out, std::uint32_t a_v) {
    for (int i = 0; i < 4; ++i) {
        a_out.push_back(static_cast<std::byte>((a_v >> (i * 8)) & 0xFF));
    }
}

static void PutStrV1(std::vector<std::byte>& a_out, const std::string& a_s) {
    PutLE32(a_out, static_cast<std::uint32_t>(a_s.size()));
    for (char c : a_s) {
        a_out.push_back(static_cast<std::byte>(c));
    }
}

static std::vector<std::byte> EncodeV1(const OS::OutfitLibrary& a_lib) {
    using namespace OS;
    std::vector<std::byte> out;
    PutLE32(out, static_cast<std::uint32_t>(a_lib.Count()));
    PutLE32(out, static_cast<std::uint32_t>(a_lib.ActiveIndex() + 1));  // 0 == none

    for (const auto& o : a_lib.All()) {
        PutStrV1(out, o.name);
        out.push_back(static_cast<std::byte>(o.favorite ? 1 : 0));

        std::uint32_t count = 0;
        for (std::uint32_t b = 0; b < kBitCount; ++b) {
            if (o.EntryFor(b).kind != SlotEntry::Kind::kPassthrough) {
                ++count;
            }
        }
        PutLE32(out, count);
        for (std::uint32_t b = 0; b < kBitCount; ++b) {
            const auto& e = o.EntryFor(b);
            if (e.kind == SlotEntry::Kind::kPassthrough) {
                continue;
            }
            PutLE32(out, b);
            out.push_back(static_cast<std::byte>(e.kind));
            PutStrV1(out, e.style.modName);
            PutLE32(out, e.style.localFormID);
        }
    }
    return out;
}

static void PutV9DyeEntry(
    std::vector<std::byte>& a_out, std::uint32_t a_bit,
    std::initializer_list<std::pair<std::size_t, std::array<std::uint8_t, 3>>> a_set) {
    PutLE32(a_out, a_bit);
    PutLE32(a_out, static_cast<std::uint32_t>(OS::kDyeChannelCount));
    for (std::size_t c = 0; c < OS::kDyeChannelCount; ++c) {
        const std::pair<std::size_t, std::array<std::uint8_t, 3>>* found = nullptr;
        for (const auto& s : a_set) {
            if (s.first == c) {
                found = &s;
            }
        }
        a_out.push_back(std::byte{ found ? std::uint8_t{ 1 } : std::uint8_t{ 0 } });
        for (std::size_t i = 0; i < 3; ++i) {
            a_out.push_back(std::byte{ found ? found->second[i] : std::uint8_t{ 0 } });
        }
    }
}

static std::vector<std::byte> EncodeV9OneOutfit(const std::string& a_name,
                                                OS::HairMode           a_hair,
                                                std::uint32_t          a_dyeEntryCount,
                                                const std::vector<std::byte>& a_dyeEntries) {
    std::vector<std::byte> out;
    PutLE32(out, 1);  // outfit count
    PutLE32(out, 1);  // active = outfit 0
    PutStrV1(out, a_name);
    out.push_back(std::byte{ 0 });                          // favorite
    PutLE32(out, 0);                                        // armour slot entries
    PutLE32(out, 0);                                        // weapon entries (v2)
    PutLE32(out, 0);                                        // OBody preset name (v3)
    out.push_back(std::byte{ 0 });                          // ORefitMode::kDefault (v3)
    PutLE32(out, 0);                                        // per-hand overrides (v4)
    out.push_back(static_cast<std::byte>(a_hair));          // HairMode (v5)
    out.push_back(std::byte{ 0 });                          // hairTint disabled (v6)
    out.push_back(std::byte{ 0 });                          // hairTint.r (v6)
    out.push_back(std::byte{ 0 });                          // hairTint.g (v6)
    out.push_back(std::byte{ 0 });                          // hairTint.b (v6)
    PutLE32(out, 0);                                        // hairStyle modName (v7)
    PutLE32(out, 0);                                        // hairStyle localFormID (v7)
    PutLE32(out, a_dyeEntryCount);                          // dye entries (v8, v9)
    out.insert(out.end(), a_dyeEntries.begin(), a_dyeEntries.end());
    return out;  // and stops: no weapon dye (v10), no custom body (v11), no
                 // eyes or brows (v12), no strength (v13)
}

int main() {
    using namespace OS;

    {  // round-trip: names, favorite flag, active index, styles and hides
        OutfitLibrary lib;
        const int a = lib.Create("Court Dress");
        const int b = lib.Create("Dungeon");
        lib.At(a)->favorite = true;
        lib.At(a)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        lib.At(a)->SetHide(kBitHair);
        lib.At(b)->SetStyle(kBitFeet, StyleRefKey{ "Skyrim.esm", 0x1B3A3 });
        lib.Activate(static_cast<std::size_t>(b));

        const auto bytes = Encode(lib);
        CHECK(!bytes.empty());

        OutfitLibrary out;
        CHECK(Decode(bytes, kCodecVersion, out));
        CHECK(out.Count() == 2);
        CHECK(out.ActiveIndex() == b);
        // Dereferencing At(i) after a failed Decode would crash the harness;
        // fail loudly with a line number instead.
        auto* o0 = out.At(0);
        auto* o1 = out.At(1);
        CHECK(o0 != nullptr);
        CHECK(o1 != nullptr);
        if (o0 && o1) {
            CHECK(o0->name == "Court Dress");
            CHECK(o0->favorite == true);
            CHECK(o0->EntryFor(kBitBody).kind == SlotEntry::Kind::kStyle);
            CHECK(o0->EntryFor(kBitBody).style.modName == "Armors.esp");
            CHECK(o0->EntryFor(kBitBody).style.localFormID == 0x801);
            CHECK(o0->EntryFor(kBitHair).kind == SlotEntry::Kind::kHide);
            CHECK(o1->EntryFor(kBitFeet).style.localFormID == 0x1B3A3);
            CHECK(o1->EntryFor(kBitBody).kind == SlotEntry::Kind::kPassthrough);
        }
    }

    {  // empty library round-trips
        OutfitLibrary lib;
        OutfitLibrary out;
        out.Create("stale");           // must be cleared by Decode
        CHECK(Decode(Encode(lib), kCodecVersion, out));
        CHECK(out.Count() == 0);
        CHECK(out.ActiveIndex() == -1);
    }

    {  // the full ten-slot player library survives a co-save round-trip,
       // including its highest valid active index
        OutfitLibrary lib;
        for (std::size_t i = 0; i < kMaxOutfits; ++i) {
            CHECK(lib.Create("Saved outfit") == static_cast<int>(i));
        }
        CHECK(lib.Count() == kMaxOutfits);
        lib.Activate(kMaxOutfits - 1);
        CHECK(lib.ActiveIndex() == static_cast<int>(kMaxOutfits) - 1);

        OutfitLibrary out;
        CHECK(Decode(Encode(lib), kCodecVersion, out));
        CHECK(out.Count() == kMaxOutfits);
        CHECK(out.ActiveIndex() == static_cast<int>(kMaxOutfits) - 1);
        CHECK(out.Create("overflow") == -1);
    }

    {  // a future version is refused, and the target is left untouched
        OutfitLibrary lib;
        lib.Create("keep me");
        auto bytes = Encode(lib);

        OutfitLibrary out;
        out.Create("existing");
        CHECK(!Decode(bytes, kCodecVersion + 1, out));
        CHECK(out.Count() == 1);
        auto* o0 = out.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->name == "existing");
        }
    }

    {  // truncated data is rejected, not read out of bounds
        OutfitLibrary lib;
        lib.Create("Court Dress");
        lib.At(0)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() / 2);

        OutfitLibrary out;
        CHECK(!Decode(bytes, kCodecVersion, out));
    }

    {  // a wildly long string length must not allocate or overrun
        std::vector<std::byte> evil(16, std::byte{ 0xFF });
        OutfitLibrary out;
        CHECK(!Decode(evil, kCodecVersion, out));
    }

    {  // an over-long name whose bytes are all present: only the kMaxStringLen
        std::vector<std::byte> buf;
        PutLE32(buf, 1);                       // count = 1
        PutLE32(buf, 0);                       // active = 0 (none)
        PutLE32(buf, 600);                     // name length = 600 (> kMaxStringLen)
        for (int i = 0; i < 600; ++i) {
            buf.push_back(static_cast<std::byte>('A'));  // 600 real bytes present
        }
        buf.push_back(std::byte{ 0 });         // favorite = 0
        PutLE32(buf, 0);                       // slot count = 0 (buffer exactly consumed)

        OutfitLibrary out;
        CHECK(!Decode(buf, kCodecVersion, out));
    }

    {  // a valid payload with one extra trailing byte is rejected as garbage,
       // not silently accepted (truncation is caught elsewhere, by !r.ok).
        OutfitLibrary lib;
        lib.Create("Court Dress");
        lib.At(0)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        auto bytes = Encode(lib);
        bytes.push_back(std::byte{ 0 });       // trailing garbage

        OutfitLibrary out;
        CHECK(!Decode(bytes, kCodecVersion, out));
    }

    {  // a non-empty library with no active outfit round-trips: exercises the
       // active==0 -> Deactivate() branch with count>0, and clears any stale
       // active index already sitting in the target.
        OutfitLibrary lib;
        lib.Create("Alpha");
        lib.Create("Beta");
        lib.Deactivate();

        OutfitLibrary out;
        out.Create("stale");
        out.Activate(0);                       // target has an active outfit
        CHECK(out.ActiveIndex() == 0);
        CHECK(Decode(Encode(lib), kCodecVersion, out));
        CHECK(out.Count() == 2);
        CHECK(out.ActiveIndex() == -1);
    }

    {  // a style with an empty modName survives the round-trip: the len==0
       // path in PutStr/Reader::Str (zero-length string, no bytes written/read).
        OutfitLibrary lib;
        lib.Create("Naked Body");
        lib.At(0)->SetStyle(kBitBody, StyleRefKey{ "", 0x123 });

        OutfitLibrary out;
        CHECK(Decode(Encode(lib), kCodecVersion, out));
        CHECK(out.Count() == 1);
        auto* o0 = out.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->EntryFor(kBitBody).kind == SlotEntry::Kind::kStyle);
            CHECK(o0->EntryFor(kBitBody).style.modName == "");
            CHECK(o0->EntryFor(kBitBody).style.localFormID == 0x123);
        }
    }

    {  // v2 round-trip: weapon entries (style + hide + passthrough, mixed
       // across several classes) survive Encode -> Decode exactly, alongside
       // the existing armor slot dimension.
        OutfitLibrary lib;
        const int a = lib.Create("Duelist");
        lib.At(a)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        lib.At(a)->SetWeaponStyle(WeaponClass::Sword, StyleRefKey{ "Weapons.esp", 0x10A });
        lib.At(a)->SetWeaponStyle(WeaponClass::Bolts, StyleRefKey{ "Ammo.esp", 0x55 });
        lib.At(a)->SetWeaponHide(WeaponClass::Bow);
        lib.At(a)->SetWeaponHide(WeaponClass::Crossbow);
        // Dagger, WarAxe, Mace, Greatsword, BattleaxeWarhammer, Staff, Arrows
        // are left at passthrough (default) - the mix this test is for.
        lib.Activate(static_cast<std::size_t>(a));

        const auto bytes = Encode(lib);
        OutfitLibrary out;
        CHECK(Decode(bytes, kCodecVersion, out));
        CHECK(out.Count() == 1);
        auto* o0 = out.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->EntryFor(kBitBody).style.modName == "Armors.esp");
            CHECK(o0->WeaponEntryFor(WeaponClass::Sword).kind == SlotEntry::Kind::kStyle);
            CHECK(o0->WeaponEntryFor(WeaponClass::Sword).style.modName == "Weapons.esp");
            CHECK(o0->WeaponEntryFor(WeaponClass::Sword).style.localFormID == 0x10A);
            CHECK(o0->WeaponEntryFor(WeaponClass::Bolts).kind == SlotEntry::Kind::kStyle);
            CHECK(o0->WeaponEntryFor(WeaponClass::Bolts).style.modName == "Ammo.esp");
            CHECK(o0->WeaponEntryFor(WeaponClass::Bolts).style.localFormID == 0x55);
            CHECK(o0->WeaponEntryFor(WeaponClass::Bow).kind == SlotEntry::Kind::kHide);
            CHECK(o0->WeaponEntryFor(WeaponClass::Crossbow).kind == SlotEntry::Kind::kHide);
            CHECK(o0->WeaponEntryFor(WeaponClass::Dagger).kind == SlotEntry::Kind::kPassthrough);
            CHECK(o0->WeaponEntryFor(WeaponClass::Arrows).kind == SlotEntry::Kind::kPassthrough);
        }
    }

    {  // v1 bytes decode cleanly under the current (v2) codec: a save
        OutfitLibrary lib;
        const int a = lib.Create("Court Dress");
        lib.At(a)->favorite = true;
        lib.At(a)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        lib.At(a)->SetHide(kBitHair);
        lib.Activate(static_cast<std::size_t>(a));

        const auto v1Bytes = EncodeV1(lib);

        OutfitLibrary out;
        CHECK(Decode(v1Bytes, 1, out));
        CHECK(out.Count() == 1);
        CHECK(out.ActiveIndex() == a);
        auto* o0 = out.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->name == "Court Dress");
            CHECK(o0->favorite == true);
            CHECK(o0->EntryFor(kBitBody).kind == SlotEntry::Kind::kStyle);
            CHECK(o0->EntryFor(kBitBody).style.modName == "Armors.esp");
            CHECK(o0->EntryFor(kBitHair).kind == SlotEntry::Kind::kHide);
            for (std::size_t c = 0; c < kWeaponClassCount; ++c) {
                CHECK(o0->WeaponEntryFor(static_cast<WeaponClass>(c)).kind ==
                      SlotEntry::Kind::kPassthrough);
            }
            // v1 never had a body block either - it must read back as the
            // "changes nothing" default, not as garbage.
            CHECK(o0->obodyPreset.empty());
            CHECK(o0->orefit == ORefitMode::kDefault);
        }
    }

    {  // v4 round-trip: same-class hand overrides preserve style, explicit
       // real-weapon passthrough, and absent/inherit as distinct states.
        OutfitLibrary lib;
        lib.Create("Twin Blades");
        auto* o = lib.At(0);
        o->SetWeaponStyle(WeaponClass::Sword, { "Both.esp", 1 });
        o->SetWeaponStyle(WeaponClass::Sword, { "Right.esp", 2 },
                          WeaponHand::Right);
        o->SetWeaponPassthrough(WeaponClass::Sword, WeaponHand::Left);

        OutfitLibrary out;
        CHECK(Decode(Encode(lib), kCodecVersion, out));
        const auto* restored = out.At(0);
        CHECK(restored != nullptr);
        if (restored) {
            CHECK(restored->ResolvedWeaponEntryFor(
                      WeaponClass::Sword, WeaponHand::Right).style.modName ==
                  "Right.esp");
            CHECK(restored->WeaponOverrideFor(
                      WeaponClass::Sword, WeaponHand::Left).has_value());
            CHECK(restored->ResolvedWeaponEntryFor(
                      WeaponClass::Sword, WeaponHand::Left).kind ==
                  SlotEntry::Kind::kPassthrough);
            CHECK(!restored->WeaponOverrideFor(
                WeaponClass::Dagger, WeaponHand::Right));
        }
    }

    {  // v12: eyes and brows round-trip, independently of each other and of the
        OutfitLibrary lib;
        const int     idx = lib.Create("Face");
        lib.At(idx)->hairStyle = StyleRefKey{ "Hair.esp", 0x111 };
        lib.At(idx)->eyes      = StyleRefKey{ "Eyes.esp", 0x222 };
        lib.At(idx)->brows     = StyleRefKey{ "Brows.esp", 0x333 };

        OutfitLibrary out;
        CHECK(Decode(Encode(lib), kCodecVersion, out));
        const auto* restored = out.At(0);
        CHECK(restored != nullptr);
        if (restored) {
            CHECK(restored->hairStyle == (StyleRefKey{ "Hair.esp", 0x111 }));
            CHECK(restored->eyes == (StyleRefKey{ "Eyes.esp", 0x222 }));
            CHECK(restored->brows == (StyleRefKey{ "Brows.esp", 0x333 }));
        }
    }

    {  // v12: an outfit may name eyes and not brows. Empty is the
       // leave-their-own-alone value, so it has to survive as empty rather than
       // being filled in from its neighbour.
        OutfitLibrary lib;
        const int     idx = lib.Create("EyesOnly");
        lib.At(idx)->eyes = StyleRefKey{ "Eyes.esp", 0x444 };

        OutfitLibrary out;
        CHECK(Decode(Encode(lib), kCodecVersion, out));
        const auto* restored = out.At(0);
        CHECK(restored != nullptr);
        if (restored) {
            CHECK(restored->eyes == (StyleRefKey{ "Eyes.esp", 0x444 }));
            CHECK(restored->brows.Empty());
        }
    }

    {  // The one that protects existing saves. A v11 record has no eye or brow
        OutfitLibrary lib;
        const int     idx = lib.Create("Old");
        lib.At(idx)->hairStyle = StyleRefKey{ "Hair.esp", 0x555 };
        lib.Activate(idx);
        auto v11 = Encode(lib);
        CHECK(v11.size() > 24);
        v11.resize(v11.size() - 1);   // drop the v23 push-up byte
        v11.resize(v11.size() - 4);   // drop the v22 head-part dye count (zero)
        v11.resize(v11.size() - 4);   // drop the v21 invented-slot count (zero)
        v11.resize(v11.size() - 5);   // drop v20 second eye + v19 eye blend
        v11.resize(v11.size() - 8);   // drop v16 facial hair
        v11.resize(v11.size() - 8);   // drop v18 sclera + v17 eye tint
        v11.resize(v11.size() - 16);  // drop v12 eyes + brows

        OutfitLibrary out;
        CHECK(Decode(v11, 11, out));
        CHECK(out.Count() == 1);
        const auto* restored = out.At(0);
        CHECK(restored != nullptr);
        if (restored) {
            CHECK(restored->name == "Old");
            CHECK(restored->hairStyle == (StyleRefKey{ "Hair.esp", 0x555 }));
            CHECK(restored->eyes.Empty());
            CHECK(restored->brows.Empty());
        }
    }

    {
        OutfitLibrary lib;
        const int idx = lib.Create("Covered");
        lib.At(idx)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        ToggleHideSlot(*lib.At(idx), kBitBody);

        OutfitLibrary out;
        CHECK(Decode(Encode(lib), kCodecVersion, out));
        auto* restored = out.At(0);
        CHECK(restored != nullptr);
        if (restored) {
            CHECK(restored->EntryFor(kBitBody).kind == SlotEntry::Kind::kHide);
            ToggleHideSlot(*restored, kBitBody);
            CHECK(restored->EntryFor(kBitBody).kind == SlotEntry::Kind::kStyle);
            CHECK(restored->EntryFor(kBitBody).style ==
                  (StyleRefKey{ "Armors.esp", 0x801 }));
        }
    }

    {  // corrupt weapon block: truncating mid-weapon-entry is rejected, and
        OutfitLibrary lib;
        lib.Create("Duelist");
        lib.At(0)->SetWeaponStyle(WeaponClass::Sword, StyleRefKey{ "Weapons.esp", 0x10A });
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 3);

        OutfitLibrary out;
        out.Create("stale");
        CHECK(!Decode(bytes, kCodecVersion, out));
        CHECK(out.Count() == 1);
        auto* o0 = out.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->name == "stale");
        }
    }

    {  // forward tolerance: a weapon entry whose class byte is unknown to
        std::vector<std::byte> buf;
        PutLE32(buf, 1);                     // outfit count = 1
        PutLE32(buf, 1);                     // active = outfit 0
        PutLE32(buf, 4);                     // name length = 4
        buf.push_back(std::byte{ 'T' });
        buf.push_back(std::byte{ 'e' });
        buf.push_back(std::byte{ 's' });
        buf.push_back(std::byte{ 't' });
        buf.push_back(std::byte{ 0 });       // favorite = false
        PutLE32(buf, 0);                     // armor slot count = 0

        PutLE32(buf, 2);                     // weapon entry count = 2
        // entry 0: class byte == kWeaponClassCount, out of range, unknown
        buf.push_back(static_cast<std::byte>(kWeaponClassCount));
        buf.push_back(static_cast<std::byte>(SlotEntry::Kind::kStyle));
        PutLE32(buf, 1);                     // mod name length = 1
        buf.push_back(std::byte{ 'X' });
        PutLE32(buf, 5);                     // formID
        // entry 1: a valid Sword style entry
        buf.push_back(static_cast<std::byte>(WeaponClass::Sword));
        buf.push_back(static_cast<std::byte>(SlotEntry::Kind::kStyle));
        PutLE32(buf, 1);                     // mod name length = 1
        buf.push_back(std::byte{ 'Y' });
        PutLE32(buf, 7);                     // formID

        PutLE32(buf, 0);                     // empty preset name
        buf.push_back(std::byte{ 0 });       // ORefitMode::kDefault
        PutLE32(buf, 0);                     // no per-hand overrides (v4)
        buf.push_back(std::byte{ 0 });       // HairMode::kAuto (v5)
        buf.push_back(std::byte{ 0 });       // hairTint disabled (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.r (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.g (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.b (v6)
        PutLE32(buf, 0);            // hairStyle: empty modName (v7)
        PutLE32(buf, 0);            // hairStyle: localFormID (v7)
        PutLE32(buf, 0);            // dye: no dyed slots (v8)
        PutLE32(buf, 0);            // weapon dye: none (v10)
        PutLE32(buf, 0);            // custom body ID: empty (v11)
        PutLE32(buf, 0);            // eyes: empty modName (v12)
        PutLE32(buf, 0);            // eyes: localFormID (v12)
        PutLE32(buf, 0);            // brows: empty modName (v12)
        PutLE32(buf, 0);            // brows: localFormID (v12)
        PutLE32(buf, 0);            // facial hair: empty modName (v16)
        PutLE32(buf, 0);            // facial hair: localFormID (v16)
        buf.push_back(std::byte{ 0 });  // eyeTint disabled (v17)
        buf.push_back(std::byte{ 0 });  // eyeTint.r (v17)
        buf.push_back(std::byte{ 0 });  // eyeTint.g (v17)
        buf.push_back(std::byte{ 0 });  // eyeTint.b (v17)
        buf.push_back(std::byte{ 0 });  // scleraTint disabled (v18)
        buf.push_back(std::byte{ 0 });  // scleraTint.r (v18)
        buf.push_back(std::byte{ 0 });  // scleraTint.g (v18)
        buf.push_back(std::byte{ 0 });  // scleraTint.b (v18)
        buf.push_back(std::byte{ 0 });  // eyeBlend: defer (v19)
        buf.push_back(std::byte{ 0 });  // eyeTint2 disabled (v20)
        buf.push_back(std::byte{ 0 });  // eyeTint2.r (v20)
        buf.push_back(std::byte{ 0 });  // eyeTint2.g (v20)
        buf.push_back(std::byte{ 0 });  // eyeTint2.b (v20)
        buf.push_back(std::byte{ 0 });  // invented head-part slots: none (v21)
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });  // head-part dyes: none (v22)
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });  // push-up: none (v23)

        OutfitLibrary out;
        CHECK(Decode(buf, kCodecVersion, out));
        CHECK(out.Count() == 1);
        auto* o0 = out.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->name == "Test");
            CHECK(o0->WeaponEntryFor(WeaponClass::Sword).kind == SlotEntry::Kind::kStyle);
            CHECK(o0->WeaponEntryFor(WeaponClass::Sword).style.modName == "Y");
            CHECK(o0->WeaponEntryFor(WeaponClass::Sword).style.localFormID == 7);
            CHECK(o0->WeaponEntryFor(WeaponClass::Bow).kind == SlotEntry::Kind::kPassthrough);
        }
    }

    {  // forward tolerance: a weapon entry with a valid class but an unknown
       // Kind byte (> kHide) is consumed and skipped too: kinds may grow
       // meanings in a future build just like classes may be appended.
        std::vector<std::byte> buf;
        PutLE32(buf, 1);                     // outfit count = 1
        PutLE32(buf, 0);                     // active = 0 (none)
        PutStrV1(buf, "Test");
        buf.push_back(std::byte{ 0 });       // favorite = 0
        PutLE32(buf, 0);                     // armor slot count = 0

        PutLE32(buf, 2);                     // weapon entry count = 2
        // entry 0: valid Sword class, unknown kind byte 3 (> kHide)
        buf.push_back(static_cast<std::byte>(WeaponClass::Sword));
        buf.push_back(std::byte{ 3 });
        PutStrV1(buf, "X");
        PutLE32(buf, 5);                     // formID
        buf.push_back(static_cast<std::byte>(WeaponClass::Bow));
        buf.push_back(static_cast<std::byte>(SlotEntry::Kind::kHide));
        PutStrV1(buf, "");
        PutLE32(buf, 0);

        PutLE32(buf, 0);                     // empty preset name
        buf.push_back(std::byte{ 0 });       // ORefitMode::kDefault
        PutLE32(buf, 0);                     // no per-hand overrides (v4)
        buf.push_back(std::byte{ 0 });       // HairMode::kAuto (v5)
        buf.push_back(std::byte{ 0 });       // hairTint disabled (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.r (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.g (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.b (v6)
        PutLE32(buf, 0);            // hairStyle: empty modName (v7)
        PutLE32(buf, 0);            // hairStyle: localFormID (v7)
        PutLE32(buf, 0);            // dye: no dyed slots (v8)
        PutLE32(buf, 0);            // weapon dye: none (v10)
        PutLE32(buf, 0);            // custom body ID: empty (v11)
        PutLE32(buf, 0);            // eyes: empty modName (v12)
        PutLE32(buf, 0);            // eyes: localFormID (v12)
        PutLE32(buf, 0);            // brows: empty modName (v12)
        PutLE32(buf, 0);            // brows: localFormID (v12)
        PutLE32(buf, 0);            // facial hair: empty modName (v16)
        PutLE32(buf, 0);            // facial hair: localFormID (v16)
        buf.push_back(std::byte{ 0 });  // eyeTint disabled (v17)
        buf.push_back(std::byte{ 0 });  // eyeTint.r (v17)
        buf.push_back(std::byte{ 0 });  // eyeTint.g (v17)
        buf.push_back(std::byte{ 0 });  // eyeTint.b (v17)
        buf.push_back(std::byte{ 0 });  // scleraTint disabled (v18)
        buf.push_back(std::byte{ 0 });  // scleraTint.r (v18)
        buf.push_back(std::byte{ 0 });  // scleraTint.g (v18)
        buf.push_back(std::byte{ 0 });  // scleraTint.b (v18)
        buf.push_back(std::byte{ 0 });  // eyeBlend: defer (v19)
        buf.push_back(std::byte{ 0 });  // eyeTint2 disabled (v20)
        buf.push_back(std::byte{ 0 });  // eyeTint2.r (v20)
        buf.push_back(std::byte{ 0 });  // eyeTint2.g (v20)
        buf.push_back(std::byte{ 0 });  // eyeTint2.b (v20)
        buf.push_back(std::byte{ 0 });  // invented head-part slots: none (v21)
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });  // head-part dyes: none (v22)
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });  // push-up: none (v23)

        OutfitLibrary out;
        CHECK(Decode(buf, kCodecVersion, out));
        CHECK(out.Count() == 1);
        auto* o0 = out.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->WeaponEntryFor(WeaponClass::Sword).kind == SlotEntry::Kind::kPassthrough);
            CHECK(o0->WeaponEntryFor(WeaponClass::Bow).kind == SlotEntry::Kind::kHide);
        }
    }

    {  // v6 is a pure suffix extension of v1: for an armor-only library with
        OutfitLibrary lib;
        lib.Create("Alpha");
        lib.At(0)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        lib.Create("Beta");
        lib.At(1)->SetHide(kBitHair);
        lib.Activate(1);

        const auto v1 = EncodeV1(lib);

        // Alpha's body length, derived from a single-outfit library's v1
        // bytes (its 8-byte count/active header subtracted).
        OutfitLibrary onlyAlpha;
        onlyAlpha.Create("Alpha");
        onlyAlpha.At(0)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        const auto alphaEnd =
            static_cast<std::ptrdiff_t>(8 + (EncodeV1(onlyAlpha).size() - 8));

        const auto appendEmptyTail = [](std::vector<std::byte>& a_out) {
            PutLE32(a_out, 0);  // empty weapon block (v2)
            PutLE32(a_out, 0);  // empty preset string, length 0 (v3)
            a_out.push_back(std::byte{ 0 });  // ORefitMode::kDefault (v3)
            PutLE32(a_out, 0);  // no per-hand overrides (v4)
            a_out.push_back(std::byte{ 0 });  // HairMode::kAuto (v5)
            a_out.push_back(std::byte{ 0 });  // hairTint disabled (v6)
            a_out.push_back(std::byte{ 0 });  // hairTint.r (v6)
            a_out.push_back(std::byte{ 0 });  // hairTint.g (v6)
            a_out.push_back(std::byte{ 0 });  // hairTint.b (v6)
            PutLE32(a_out, 0);  // hairStyle: empty modName (v7)
            PutLE32(a_out, 0);  // hairStyle: localFormID (v7)
            PutLE32(a_out, 0);  // dye: no dyed slots (v8)
            PutLE32(a_out, 0);  // weapon dye: none (v10)
            PutLE32(a_out, 0);  // custom body ID: empty (v11)
            PutLE32(a_out, 0);  // eyes: empty modName (v12)
            PutLE32(a_out, 0);  // eyes: localFormID (v12)
            PutLE32(a_out, 0);  // brows: empty modName (v12)
            PutLE32(a_out, 0);  // brows: localFormID (v12)
            PutLE32(a_out, 0);  // facial hair: empty modName (v16)
            PutLE32(a_out, 0);  // facial hair: localFormID (v16)
            a_out.push_back(std::byte{ 0 });  // eyeTint disabled (v17)
            a_out.push_back(std::byte{ 0 });  // eyeTint.r (v17)
            a_out.push_back(std::byte{ 0 });  // eyeTint.g (v17)
            a_out.push_back(std::byte{ 0 });  // eyeTint.b (v17)
            a_out.push_back(std::byte{ 0 });  // scleraTint disabled (v18)
            a_out.push_back(std::byte{ 0 });  // scleraTint.r (v18)
            a_out.push_back(std::byte{ 0 });  // scleraTint.g (v18)
            a_out.push_back(std::byte{ 0 });  // scleraTint.b (v18)
            a_out.push_back(std::byte{ 0 });  // eyeBlend: defer (v19)
            a_out.push_back(std::byte{ 0 });  // eyeTint2 disabled (v20)
            a_out.push_back(std::byte{ 0 });  // eyeTint2.r (v20)
            a_out.push_back(std::byte{ 0 });  // eyeTint2.g (v20)
            a_out.push_back(std::byte{ 0 });  // eyeTint2.b (v20)
            a_out.push_back(std::byte{ 0 });  // invented head-part slots: none (v21)
            a_out.push_back(std::byte{ 0 });
            a_out.push_back(std::byte{ 0 });
            a_out.push_back(std::byte{ 0 });
            a_out.push_back(std::byte{ 0 });  // head-part dyes: none (v22)
            a_out.push_back(std::byte{ 0 });
            a_out.push_back(std::byte{ 0 });
            a_out.push_back(std::byte{ 0 });
            a_out.push_back(std::byte{ 0 });  // push-up: none (v23)
        };

        std::vector<std::byte> expected(v1.begin(), v1.begin() + alphaEnd);
        appendEmptyTail(expected);  // Alpha
        expected.insert(expected.end(), v1.begin() + alphaEnd, v1.end());
        appendEmptyTail(expected);  // Beta

        CHECK(Encode(lib) == expected);
    }

    {  // v3 round-trip: body settings survive Encode/Decode, and a v2-shaped
        OutfitLibrary lib;
        const int a = lib.Create("Gown");
        lib.At(a)->customBodyPresetId = "0123456789abcdef";
        lib.At(a)->orefit      = ORefitMode::kForceOff;
        lib.Activate(static_cast<std::size_t>(a));

        OutfitLibrary out;
        CHECK(Decode(Encode(lib), kCodecVersion, out));
        CHECK(out.At(0) != nullptr);
        if (out.At(0)) {
            CHECK(out.At(0)->obodyPreset.empty());
            CHECK(out.At(0)->customBodyPresetId == "0123456789abcdef");
            CHECK(out.At(0)->orefit == ORefitMode::kForceOff);
        }

        OutfitLibrary plain;
        plain.Create("Gown");
        plain.Activate(0);
        auto v2 = Encode(plain);
        CHECK(v2.size() > 10);
        v2.resize(v2.size() - 1);   // drop the v23 push-up byte
        v2.resize(v2.size() - 4);   // drop the v22 head-part dye count (zero)
        v2.resize(v2.size() - 4);   // drop the v21 invented-slot count (zero)
        v2.resize(v2.size() - 5);   // drop v20 second eye + v19 eye blend
        v2.resize(v2.size() - 8);   // drop v16 facial hair
        v2.resize(v2.size() - 8);   // drop v18 sclera + v17 eye tint
        v2.resize(v2.size() - 16);  // drop v12 eyes + brows (two refs)
        v2.resize(v2.size() - 4);  // drop v11 custom body ID (empty string)
        v2.resize(v2.size() - 4);  // drop v10 weapon dye block (empty: a zero count)
        v2.resize(v2.size() - 4);  // drop v8 dye block (empty: a zero count)
        v2.resize(v2.size() - 8);  // drop v7 hair-style block
        v2.resize(v2.size() - 4);  // drop v6 hair-tint block
        v2.resize(v2.size() - 1);  // drop v5 hair byte
        v2.resize(v2.size() - 4);  // drop v4 hand-override count
        v2.resize(v2.size() - 5);  // drop v3 body block

        OutfitLibrary fromV2;
        CHECK(Decode(v2, 2, fromV2));
        CHECK(fromV2.Count() == 1);
        CHECK(fromV2.At(0) != nullptr);
        if (fromV2.At(0)) {
            CHECK(fromV2.At(0)->name == "Gown");
            CHECK(fromV2.At(0)->obodyPreset.empty());
            CHECK(fromV2.At(0)->orefit == ORefitMode::kDefault);
        }
    }

    {  // v5 round trip carries the hair mode.
        OutfitLibrary lib;
        const int idx = lib.Create("Hooded");
        lib.At(idx)->hair = HairMode::kHide;

        const auto bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        CHECK(back.Count() == 1);
        // Guarded like every other At(0) use in this file: a null deref here
        // would crash the whole suite instead of printing one fail line.
        auto* o0 = back.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->hair == HairMode::kHide);
        }
    }

    {  // A v4 record still decodes, and yields kAuto rather than garbage.
        OutfitLibrary lib;
        const int idx = lib.Create("Legacy");
        lib.At(idx)->hair = HairMode::kShow;  // deliberately set; v4 bytes cannot carry it

        auto bytes = Encode(lib);
        OutfitLibrary back;
        bytes.resize(bytes.size() - 71);
        CHECK(Decode(bytes, 4, back));
        CHECK(back.Count() == 1);
        auto* o0 = back.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->hair == HairMode::kAuto);
        }
    }

    {  // An out-of-range mode byte falls back to kAuto instead of being cast
       // into a value the render switch does not handle.
        OutfitLibrary lib;
        lib.Create("Corrupt");
        lib.At(0)->hair = HairMode::kShow;
        auto bytes = Encode(lib);
        bytes[bytes.size() - 71] = std::byte{ 0x7F };
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        auto* o0 = back.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(o0->hair == HairMode::kAuto);
        }
    }

    {  // v6 round trip: the hair tint survives encode/decode intact.
        OutfitLibrary lib;
        const int     idx = lib.Create("Tinted");
        CHECK(idx >= 0);
        lib.At(static_cast<std::size_t>(idx))->hairTint = HairTint{ true, 200, 40, 90 };

        const auto    bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->hairTint.set);
            CHECK(o->hairTint.r == 200);
            CHECK(o->hairTint.g == 40);
            CHECK(o->hairTint.b == 90);
        }
    }

    {  // A disabled tint round trips as disabled.
        OutfitLibrary lib;
        const int     idx = lib.Create("Plain");
        CHECK(idx >= 0);
        const auto    bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        auto* o0 = back.At(0);
        CHECK(o0 != nullptr);
        if (o0) {
            CHECK(!o0->hairTint.set);
        }
    }

    {  // v20 round trip: the eye's second colour survives, and the v19
        OutfitLibrary lib;
        const int     idx = lib.Create("TwoTone");
        CHECK(idx >= 0);
        lib.At(static_cast<std::size_t>(idx))->eyeTint  = HairTint{ true, 0, 176, 0 };
        lib.At(static_cast<std::size_t>(idx))->eyeTint2 = HairTint{ true, 200, 40, 90 };

        auto          bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->eyeTint2.set);
            CHECK(o->eyeTint2.r == 200 && o->eyeTint2.g == 40 && o->eyeTint2.b == 90);
        }

        bytes.resize(bytes.size() - 13);
        OutfitLibrary v19;
        CHECK(Decode(bytes, 19u, v19));
        const auto* p = v19.At(0);
        CHECK(p != nullptr);
        if (p) {
            CHECK(p->eyeTint.set);
            CHECK(p->eyeTint.g == 176);
            CHECK(!p->eyeTint2.set);
            CHECK(p->eyeTint2.r == 0 && p->eyeTint2.g == 0 && p->eyeTint2.b == 0);
        }
    }

    {  // The second colour is part of the EYE's own diff term rather than a
        Outfit a;
        Outfit b   = a;
        b.eyeTint  = HairTint{ true, 10, 20, 30 };
        Outfit c   = b;
        c.eyeTint2 = HairTint{ true, 200, 40, 90 };
        CHECK(EyeTintDiffers(b, c));
        CHECK(!EyeTintDiffers(c, c));
        CHECK(ChangedSlotCount(b, c) == 0);
    }

    {  // v19 round trip: the eye blend survives, and the v18 boundary holds.
        OutfitLibrary lib;
        const int     idx = lib.Create("EyeBlend");
        CHECK(idx >= 0);
        lib.At(static_cast<std::size_t>(idx))->eyeTint  = HairTint{ true, 12, 200, 90 };
        lib.At(static_cast<std::size_t>(idx))->eyeBlend =
            static_cast<std::uint8_t>(OS::DyeBlend::Choice::kScreen);

        auto          bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(OS::DyeBlend::ChoiceFromByte(o->eyeBlend) == OS::DyeBlend::Choice::kScreen);
        }

        bytes.resize(bytes.size() - 14);
        OutfitLibrary v18;
        CHECK(Decode(bytes, 18u, v18));
        const auto* p = v18.At(0);
        CHECK(p != nullptr);
        if (p) {
            CHECK(p->eyeTint.set);
            CHECK(p->eyeTint.g == 200);
            CHECK(OS::DyeBlend::ChoiceFromByte(p->eyeBlend) == OS::DyeBlend::Choice::kDefault);
        }
    }

    {  // v19 round trip, the channel half: a per-dye blend survives, and the
        DyeChannel wide{ true, 10, 20, 30 };
        wide.blend = static_cast<std::uint8_t>(OS::DyeBlend::Choice::kMultiply);

        std::vector<std::byte> buf;
        detail::PutChannel(buf, wide);

        detail::Reader r19{ buf };
        DyeChannel     got19;
        CHECK(detail::GetChannel(r19, kCodecVersion, got19));
        CHECK(OS::DyeBlend::ChoiceFromByte(got19.blend) == OS::DyeBlend::Choice::kMultiply);

        buf.resize(buf.size() - 1);
        detail::Reader r18{ buf };
        DyeChannel     got18;
        CHECK(detail::GetChannel(r18, 18u, got18));
        CHECK(got18.r == 10);
        CHECK(OS::DyeBlend::ChoiceFromByte(got18.blend) == OS::DyeBlend::Choice::kDefault);
    }

    {  // v25 round trip, the channel half: the per-piece "Metal starts" cut
        DyeChannel tuned{ true, 10, 20, 30 };
        tuned.mode = 5;
        tuned.cut  = 51;

        std::vector<std::byte> buf;
        detail::PutChannel(buf, tuned);

        detail::Reader r25{ buf };
        DyeChannel     got25;
        CHECK(detail::GetChannel(r25, kCodecVersion, got25));
        CHECK(got25.cut == 51);
        CHECK(got25 == tuned);

        buf.resize(buf.size() - 1);
        detail::Reader r24{ buf };
        DyeChannel     got24;
        CHECK(detail::GetChannel(r24, 24u, got24));
        CHECK(got24.r == 10 && got24.mode == 5);
        CHECK(got24.cut == 128);
    }

    {  // v18 round trip: both eye colours survive encode/decode, and the v17
       // boundary holds: a v17 payload is the current encode minus its last
       // five bytes, and it decodes with the sclera left alone.
        OutfitLibrary lib;
        const int     idx = lib.Create("EyePair");
        CHECK(idx >= 0);
        lib.At(static_cast<std::size_t>(idx))->eyeTint    = HairTint{ true, 0, 176, 0 };
        lib.At(static_cast<std::size_t>(idx))->scleraTint = HairTint{ true, 200, 40, 90 };

        auto          bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->eyeTint.set);
            CHECK(o->eyeTint.g == 176);
            CHECK(o->scleraTint.set);
            CHECK(o->scleraTint.r == 200);
            CHECK(o->scleraTint.b == 90);
        }

        bytes.resize(bytes.size() - 18);
        OutfitLibrary v17;
        CHECK(Decode(bytes, 17u, v17));
        const auto* p = v17.At(0);
        CHECK(p != nullptr);
        if (p) {
            CHECK(p->eyeTint.set);
            CHECK(!p->scleraTint.set);
        }
    }

    {  // The load-bearing test. v5 bytes must still decode under v6 and land
       // on a disabled tint. If this ever fails, every save written by 0.4.0
       // loses its outfit library.
        OutfitLibrary lib;
        const int     idx = lib.Create("FromV5");
        CHECK(idx >= 0);
        lib.At(static_cast<std::size_t>(idx))->hair = HairMode::kHide;

        // Chop the trailing weapon dye(4) + dye(4) + style(8) + tint(4) to
        // forge a v5 payload.
        auto bytes = Encode(lib);
        CHECK(bytes.size() > 20);
        bytes.resize(bytes.size() - 70);  // +8: v17 eye tint, v18 sclera; +1: v19 eye blend; +4: v22 head dye

        OutfitLibrary back;
        CHECK(Decode(bytes, 5, back));
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->hair == HairMode::kHide);
            CHECK(!o->hairTint.set);
        }
    }

    {  // NpcKey equality + NpcKeyHash usable in an unordered_map: same
        NpcKey a{ "Skyrim.esm", 0x1A2B3 };
        NpcKey b{ "Skyrim.esm", 0x1A2B3 };
        NpcKey c{ "Skyrim.esm", 0x1A2B4 };
        NpcKey d{ "Dawnguard.esm", 0x1A2B3 };
        CHECK(a == b);
        CHECK(!(a == c));
        CHECK(!(a == d));

        std::unordered_map<NpcKey, int, NpcKeyHash> m;
        m[a] = 1;
        m[c] = 2;
        m[d] = 3;
        CHECK(m.size() == 3);
        CHECK(m.at(b) == 1);  // b == a: same key, not a fourth entry
        CHECK(m.at(c) == 2);
        CHECK(m.at(d) == 3);
    }

    {  // round-trip: NpcAssignments codec restores per-NPC inline libraries
       // exactly, keyed by {modName, localFormID}. Two NPCs, each with a
       // small library carrying a couple of slot entries.
        NpcAssignmentMap map;

        OutfitLibrary guardLib;
        const int gi = guardLib.Create("Guard Kit");
        guardLib.At(gi)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        guardLib.At(gi)->SetHide(kBitHair);
        guardLib.Activate(static_cast<std::size_t>(gi));
        map[NpcKey{ "Skyrim.esm", 0x13472 }] = NpcRecord{ std::move(guardLib) };
        map[NpcKey{ "Skyrim.esm", 0x13472 }].obodyBaseline = "CBBE Athletic";
        map[NpcKey{ "Skyrim.esm", 0x13472 }].obodyBaselineCaptured = true;

        OutfitLibrary lydiaLib;
        const int l1 = lydiaLib.Create("Travel Gear");
        lydiaLib.At(l1)->SetStyle(kBitFeet, StyleRefKey{ "Skyrim.esm", 0x1B3A3 });
        const int l2 = lydiaLib.Create("Formal");
        lydiaLib.At(l2)->SetHide(kBitBody);
        map[NpcKey{ "Skyrim.esm", 0xA2C94 }] = NpcRecord{ std::move(lydiaLib) };

        const auto bytes = EncodeNpcAssignments(map);
        CHECK(!bytes.empty());

        NpcAssignmentMap out;
        CHECK(DecodeNpcAssignments(bytes, kNpcRecordVersion, out));
        CHECK(out.size() == 2);

        const auto itGuard = out.find(NpcKey{ "Skyrim.esm", 0x13472 });
        CHECK(itGuard != out.end());
        if (itGuard != out.end()) {
            const auto& lib = itGuard->second.library;
            CHECK(lib.Count() == 1);
            CHECK(lib.ActiveIndex() == 0);
            CHECK(itGuard->second.obodyBaseline == "CBBE Athletic");
            CHECK(itGuard->second.obodyBaselineCaptured);
            auto* o0 = lib.At(0);
            CHECK(o0 != nullptr);
            if (o0) {
                CHECK(o0->name == "Guard Kit");
                CHECK(o0->EntryFor(kBitBody).kind == SlotEntry::Kind::kStyle);
                CHECK(o0->EntryFor(kBitBody).style.modName == "Armors.esp");
                CHECK(o0->EntryFor(kBitBody).style.localFormID == 0x801);
                CHECK(o0->EntryFor(kBitHair).kind == SlotEntry::Kind::kHide);
            }
        }

        const auto itLydia = out.find(NpcKey{ "Skyrim.esm", 0xA2C94 });
        CHECK(itLydia != out.end());
        if (itLydia != out.end()) {
            const auto& lib = itLydia->second.library;
            CHECK(lib.Count() == 2);
            auto* o0 = lib.At(0);
            auto* o1 = lib.At(1);
            CHECK(o0 != nullptr);
            CHECK(o1 != nullptr);
            if (o0 && o1) {
                CHECK(o0->name == "Travel Gear");
                CHECK(o0->EntryFor(kBitFeet).style.localFormID == 0x1B3A3);
                CHECK(o1->name == "Formal");
                CHECK(o1->EntryFor(kBitBody).kind == SlotEntry::Kind::kHide);
            }
        }
    }

    {  // v1 NPC records remain readable; they predate follower OBody baselines.
        OutfitLibrary lib;
        lib.Create("Legacy");
        auto innerV2 = Encode(lib);
        // remove v10 weapon dye + v8 dye + v7 style + v6 tint + v5 hair
        // + v4 hands + v3 body
        innerV2.resize(innerV2.size() - 80);  // +8: v17 eye tint, v18 sclera; +1: v19 eye blend; +4: v22 head dye

        std::vector<std::byte> bytes;
        PutLE32(bytes, 1);
        PutStrV1(bytes, "Skyrim.esm");
        PutLE32(bytes, 0xA2C94);
        PutLE32(bytes, static_cast<std::uint32_t>(innerV2.size()));
        bytes.insert(bytes.end(), innerV2.begin(), innerV2.end());

        NpcAssignmentMap out;
        CHECK(DecodeNpcAssignments(bytes, 1, out));
        const auto it = out.find(NpcKey{ "Skyrim.esm", 0xA2C94 });
        CHECK(it != out.end());
        if (it != out.end()) {
            CHECK(!it->second.obodyBaselineCaptured);
            CHECK(it->second.obodyBaseline.empty());
        }
    }

    {  // v2 NPC records map to the v3 inner library and keep their appended
       // follower OBody baseline while v4 hand fields remain absent.
        OutfitLibrary lib;
        lib.Create("Legacy Body");
        lib.At(0)->obodyPreset = "Preset A";
        auto innerV3 = Encode(lib);
        // remove v10 weapon dye + v8 dye + v7 style + v6 tint + v5 hair
        // + v4 hand count
        innerV3.resize(innerV3.size() - 75);  // +8: v17 eye tint, v18 sclera; +1: v19 eye blend; +4: v22 head dye

        std::vector<std::byte> bytes;
        PutLE32(bytes, 1);
        PutStrV1(bytes, "Skyrim.esm");
        PutLE32(bytes, 0xA2C94);
        PutLE32(bytes, static_cast<std::uint32_t>(innerV3.size()));
        bytes.insert(bytes.end(), innerV3.begin(), innerV3.end());
        PutLE32(bytes, 1);  // baseline captured
        PutStrV1(bytes, "Baseline");

        NpcAssignmentMap out;
        CHECK(DecodeNpcAssignments(bytes, 2, out));
        const auto it = out.find(NpcKey{ "Skyrim.esm", 0xA2C94 });
        CHECK(it != out.end());
        if (it != out.end()) {
            CHECK(it->second.library.At(0)->obodyPreset == "Preset A");
            CHECK(it->second.obodyBaselineCaptured);
            CHECK(it->second.obodyBaseline == "Baseline");
            CHECK(!it->second.library.At(0)->WeaponOverrideFor(
                WeaponClass::Sword, WeaponHand::Right));
        }
    }

    {  // a follower may persist with zero saved outfits: Equipped gear is the
       // immutable baseline, and the empty inline library survives the co-save
       // round-trip without silently recreating "Outfit 1".
        NpcAssignmentMap map;
        map[NpcKey{ "Skyrim.esm", 0xA2C94 }] = NpcRecord{};

        NpcAssignmentMap out;
        CHECK(DecodeNpcAssignments(EncodeNpcAssignments(map),
                                   kNpcRecordVersion, out));
        const auto it = out.find(NpcKey{ "Skyrim.esm", 0xA2C94 });
        CHECK(it != out.end());
        if (it != out.end()) {
            CHECK(it->second.library.Count() == 0);
            CHECK(it->second.library.ActiveIndex() == -1);
        }
    }

    {  // follower libraries use the same ten-slot cap and keep outfit ten
       // active across the outer NPC-assignment codec
        OutfitLibrary lib;
        for (std::size_t i = 0; i < kMaxOutfits; ++i) {
            CHECK(lib.Create("Follower outfit") == static_cast<int>(i));
        }
        lib.Activate(kMaxOutfits - 1);
        CHECK(lib.ActiveIndex() == static_cast<int>(kMaxOutfits) - 1);

        NpcAssignmentMap map;
        map[NpcKey{ "Skyrim.esm", 0xA2C94 }] =
            NpcRecord{ std::move(lib) };

        NpcAssignmentMap out;
        CHECK(DecodeNpcAssignments(EncodeNpcAssignments(map),
                                   kNpcRecordVersion, out));
        const auto it = out.find(NpcKey{ "Skyrim.esm", 0xA2C94 });
        CHECK(it != out.end());
        if (it != out.end()) {
            CHECK(it->second.library.Count() == kMaxOutfits);
            CHECK(it->second.library.ActiveIndex() ==
                  static_cast<int>(kMaxOutfits) - 1);
            CHECK(it->second.library.Create("overflow") == -1);
        }
    }

    {  // truncated outer entry: cutting bytes mid-entry is rejected, and the
       // out-map is left completely unmutated (same discipline the
       // whole-library codec's truncation test exercises).
        NpcAssignmentMap map;
        OutfitLibrary lib;
        lib.Create("Guard Kit");
        map[NpcKey{ "Skyrim.esm", 0x13472 }] = NpcRecord{ std::move(lib) };

        auto bytes = EncodeNpcAssignments(map);
        bytes.resize(bytes.size() - 2);  // cut into the entry's trailing bytes

        NpcAssignmentMap out;
        out[NpcKey{ "stale.esp", 1 }] = NpcRecord{};
        CHECK(!DecodeNpcAssignments(bytes, kNpcRecordVersion, out));
        CHECK(out.size() == 1);
        CHECK(out.find(NpcKey{ "stale.esp", 1 }) != out.end());
    }

    {  // per-entry tolerance: a 3-entry outer stream where the middle entry's
        OutfitLibrary goodA;
        goodA.Create("Alpha");
        goodA.At(0)->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
        const auto innerA = Encode(goodA);

        OutfitLibrary goodC;
        goodC.Create("Charlie");
        goodC.At(0)->SetHide(kBitFeet);
        const auto innerC = Encode(goodC);

        std::vector<std::byte> corruptInner;
        PutLE32(corruptInner, static_cast<std::uint32_t>(kMaxOutfits) + 1);  // count > kMaxOutfits
        PutLE32(corruptInner, 0);                                           // active

        const auto appendEntryTail = [](std::vector<std::byte>& a_out) {
            PutLE32(a_out, 0);   // v2 obodyBaselineCaptured = false
            PutStrV1(a_out, "");  // v2 obodyBaseline
            PutLE32(a_out, 0);   // v6 hairBaselineCaptured = false
            PutStrV1(a_out, "");  // v6 hairBaselineMod
            PutLE32(a_out, 0);   // v6 hairBaselineLocalID
        };

        std::vector<std::byte> buf;
        PutLE32(buf, 3);  // outer entry count

        PutStrV1(buf, "Skyrim.esm");
        PutLE32(buf, 0x111);
        PutLE32(buf, static_cast<std::uint32_t>(innerA.size()));
        buf.insert(buf.end(), innerA.begin(), innerA.end());
        appendEntryTail(buf);

        PutStrV1(buf, "Broken.esp");
        PutLE32(buf, 0x222);
        PutLE32(buf, static_cast<std::uint32_t>(corruptInner.size()));
        buf.insert(buf.end(), corruptInner.begin(), corruptInner.end());
        appendEntryTail(buf);

        PutStrV1(buf, "Skyrim.esm");
        PutLE32(buf, 0x333);
        PutLE32(buf, static_cast<std::uint32_t>(innerC.size()));
        buf.insert(buf.end(), innerC.begin(), innerC.end());
        appendEntryTail(buf);

        NpcAssignmentMap out;
        CHECK(DecodeNpcAssignments(buf, kNpcRecordVersion, out));
        CHECK(out.size() == 2);
        CHECK(out.find(NpcKey{ "Broken.esp", 0x222 }) == out.end());

        const auto itA = out.find(NpcKey{ "Skyrim.esm", 0x111 });
        CHECK(itA != out.end());
        if (itA != out.end()) {
            CHECK(itA->second.library.Count() == 1);
            auto* o = itA->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->name == "Alpha");
            }
        }
        const auto itC = out.find(NpcKey{ "Skyrim.esm", 0x333 });
        CHECK(itC != out.end());
        if (itC != out.end()) {
            CHECK(itC->second.library.Count() == 1);
            auto* o = itC->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->name == "Charlie");
            }
        }
    }

    {  // verbatim-keep: an arbitrary/made-up modName round-trips unresolved -
       // resolving it to a real plugin in the current load order is not
       // decode's job, it's a later (engine-facing) stage's problem.
        NpcAssignmentMap map;
        OutfitLibrary lib;
        lib.Create("Whatever");
        map[NpcKey{ "NoSuchMod.esp", 0xDEAD }] = NpcRecord{ std::move(lib) };

        const auto bytes = EncodeNpcAssignments(map);
        NpcAssignmentMap out;
        CHECK(DecodeNpcAssignments(bytes, kNpcRecordVersion, out));
        CHECK(out.size() == 1);
        const auto it = out.find(NpcKey{ "NoSuchMod.esp", 0xDEAD });
        CHECK(it != out.end());
        if (it != out.end()) {
            CHECK(it->first.modName == "NoSuchMod.esp");
            CHECK(it->second.library.Count() == 1);
        }
    }

    {  // NPCO v4 round trip preserves a follower's hair mode.
        NpcAssignmentMap map;
        NpcRecord        rec;
        CHECK(rec.library.Create("Follower look") == 0);
        if (auto* o = rec.library.At(0)) {
            o->hair = HairMode::kShow;
        }
        map[NpcKey{ "Follower.esp", 0x800 }] = rec;

        const auto       bytes = EncodeNpcAssignments(map);
        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(bytes, kNpcRecordVersion, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Follower.esp", 0x800 });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(it->second.library.Count() == 1);
            const auto* got = it->second.library.At(0);
            CHECK(got != nullptr);
            if (got) {
                CHECK(got->hair == HairMode::kShow);
            }
        }
    }

    {  // NPCO v6 round trip: a follower's captured pre-Fitting-Room hair colour
        NpcAssignmentMap map;
        NpcRecord        rec;
        CHECK(rec.library.Create("Follower look") == 0);
        rec.obodyBaseline         = "CBBE Athletic";
        rec.obodyBaselineCaptured = true;
        rec.hairBaselineMod       = "Skyrim.esm";
        rec.hairBaselineLocalID   = 0x0EB60Fu;
        rec.hairBaselineCaptured  = true;
        map[NpcKey{ "Follower.esp", 0x800 }] = rec;

        const auto       bytes = EncodeNpcAssignments(map);
        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(bytes, kNpcRecordVersion, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Follower.esp", 0x800 });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(it->second.hairBaselineCaptured);
            CHECK(it->second.hairBaselineMod == "Skyrim.esm");
            CHECK(it->second.hairBaselineLocalID == 0x0EB60Fu);
            // The neighbouring pair must not have been consumed as ours.
            CHECK(it->second.obodyBaselineCaptured);
            CHECK(it->second.obodyBaseline == "CBBE Athletic");
        }
    }

    {  // An UNcaptured hair baseline round trips as uncaptured. The flag is the
        NpcAssignmentMap map;
        NpcRecord        rec;
        CHECK(rec.library.Create("Untouched") == 0);
        map[NpcKey{ "Follower.esp", 0x801 }] = rec;

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(EncodeNpcAssignments(map), kNpcRecordVersion, back));
        const auto it = back.find(NpcKey{ "Follower.esp", 0x801 });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(!it->second.hairBaselineCaptured);
            CHECK(it->second.hairBaselineMod.empty());
            CHECK(it->second.hairBaselineLocalID == 0u);
        }
    }

    {  // Every historical innerVersion branch must be a frozen literal,
        NpcAssignmentMap map;
        NpcRecord        rec;
        CHECK(rec.library.Create("Saved under v3") == 0);
        map[NpcKey{ "Old.esp", 0x123 }] = rec;

        auto inner = Encode(rec.library);
        inner.resize(inner.size() - 71);  // +8: v17 eye tint, v18 sclera; +1: v19 eye blend; +4: v22 head dye

        std::vector<std::byte> v3;
        detail::PutU32(v3, 1u);
        detail::PutStr(v3, "Old.esp");
        detail::PutU32(v3, 0x123u);
        detail::PutU32(v3, static_cast<std::uint32_t>(inner.size()));
        v3.insert(v3.end(), inner.begin(), inner.end());
        detail::PutU32(v3, 0u);   // obodyBaselineCaptured
        detail::PutStr(v3, "");   // obodyBaseline

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(v3, 3, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Old.esp", 0x123 });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(it->second.library.Count() == 1);
        }
    }

    {  // The 1e49d57 regression test, extended to the LIBR v6 bump. An NPCO
        CHECK(NpcoInnerLibrVersion(1) == 2u);
        CHECK(NpcoInnerLibrVersion(2) == 3u);
        CHECK(NpcoInnerLibrVersion(3) == 4u);
        CHECK(NpcoInnerLibrVersion(4) == 5u);
        CHECK(NpcoInnerLibrVersion(5) == 6u);
        CHECK(NpcoInnerLibrVersion(6) == 6u);
        CHECK(NpcoInnerLibrVersion(7) == 7u);
        CHECK(NpcoInnerLibrVersion(8) == 8u);
        CHECK(NpcoInnerLibrVersion(9) == 9u);
        CHECK(NpcoInnerLibrVersion(10) == 10u);
        CHECK(NpcoInnerLibrVersion(11) == 11u);
        CHECK(NpcoInnerLibrVersion(12) == 12u);
        CHECK(NpcoInnerLibrVersion(13) == 13u);
        CHECK(NpcoInnerLibrVersion(14) == 14u);
        CHECK(NpcoInnerLibrVersion(15) == 15u);
        CHECK(NpcoInnerLibrVersion(16) == 17u);
        CHECK(NpcoInnerLibrVersion(18) == 18u);
        CHECK(NpcoInnerLibrVersion(19) == 19u);
        CHECK(NpcoInnerLibrVersion(20) == 20u);
        CHECK(NpcoInnerLibrVersion(21) == 21u);
        CHECK(NpcoInnerLibrVersion(22) == 22u);
        CHECK(NpcoInnerLibrVersion(23) == 23u);
        CHECK(NpcoInnerLibrVersion(24) == 24u);
        CHECK(NpcoInnerLibrVersion(kNpcRecordVersion) == kCodecVersion);

        CHECK(kNpcRecordVersion == 25u);
        CHECK(kCodecVersion == 25u);
    }

    {  // The outgoing NPCO v22, end to end, step 3 of the four the bump note
       // lists. A v22 outer embeds LIBR v22 bytes, so the forge is the current
       // encode with only the v23 push-up byte dropped.
        OutfitLibrary lib;
        CHECK(lib.Create("StillReadableAtNpco22") >= 0);
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 1);  // drop the v23 push-up byte: LIBR v22

        OutfitLibrary back;
        CHECK(Decode(bytes, 22u, back));  // LIBR v22, the outgoing inner version
        CHECK(back.Count() == 1);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(bytes.size()));
        outer.insert(outer.end(), bytes.begin(), bytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 22u, map));  // NPCO v22, outgoing outer
        CHECK(map.size() == 1);
    }

    {  // The outgoing NPCO v23, end to end, step 3 of the four the bump note
        OutfitLibrary lib;
        CHECK(lib.Create("StillReadableAtNpco23") >= 0);
        auto bytes = Encode(lib);
        CHECK(!lib.At(0)->AnyDye());  // the premise the byte identity rests on

        OutfitLibrary back;
        CHECK(Decode(bytes, 23u, back));  // LIBR v23, the outgoing inner version
        CHECK(back.Count() == 1);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(bytes.size()));
        outer.insert(outer.end(), bytes.begin(), bytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 23u, map));  // NPCO v23, outgoing outer
        CHECK(map.size() == 1);
    }

    {  // The outgoing NPCO v24, end to end, step 3 of the four the bump note
        const auto putChannel24 = [](std::vector<std::byte>& a_out, bool a_set,
                                     std::uint8_t a_r, std::uint8_t a_g,
                                     std::uint8_t a_b, std::uint8_t a_mode) {
            a_out.push_back(std::byte{ a_set ? std::uint8_t{ 1 } : std::uint8_t{ 0 } });
            a_out.push_back(static_cast<std::byte>(a_r));
            a_out.push_back(static_cast<std::byte>(a_g));
            a_out.push_back(static_cast<std::byte>(a_b));
            a_out.push_back(std::byte{ 255 });                // strength (v13)
            a_out.push_back(static_cast<std::byte>(a_mode));  // mode (v14)
            for (int i = 0; i < 5; ++i) {
                a_out.push_back(std::byte{ 0 });  // second*, flake (v14/v15)
            }
            for (int fb = 0; fb < 2; ++fb) {      // palette then player (v15)
                for (int i = 0; i < 5; ++i) {
                    a_out.push_back(std::byte{ 0 });
                }
                a_out.push_back(std::byte{ 128 });  // gloss
            }
            a_out.push_back(std::byte{ 0 });      // blend: defer (v19)
            // and stops: no cut (v25)
        };

        std::vector<std::byte> buf;
        PutLE32(buf, 1);                     // outfit count
        PutLE32(buf, 1);                     // active
        PutStrV1(buf, "Worn24");
        buf.push_back(std::byte{ 0 });       // favorite
        PutLE32(buf, 1);                     // armor slot count = 1
        PutLE32(buf, 2);                     // bit 2
        buf.push_back(static_cast<std::byte>(SlotEntry::Kind::kStyle));
        PutStrV1(buf, "Armors.esp");
        PutLE32(buf, 0x800);
        PutLE32(buf, 0);                     // weapon entry count
        PutLE32(buf, 0);                     // empty preset name (v3)
        buf.push_back(std::byte{ 0 });       // ORefitMode::kDefault (v3)
        PutLE32(buf, 0);                     // no per-hand overrides (v4)
        buf.push_back(std::byte{ 0 });       // HairMode::kAuto (v5)
        for (int i = 0; i < 4; ++i) {
            buf.push_back(std::byte{ 0 });   // hairTint (v6)
        }
        PutLE32(buf, 0);                     // hairStyle modName (v7)
        PutLE32(buf, 0);                     // hairStyle localFormID (v7)

        PutLE32(buf, 1);                     // One dye entry
        PutLE32(buf, 2);                     // on bit 2
        PutStrV1(buf, "Armors.esp");         // and its garment: this is v24
        PutLE32(buf, 0x800);
        PutLE32(buf, static_cast<std::uint32_t>(kDyeChannelCount));
        putChannel24(buf, true, 10, 20, 30, 5);  // a twotone dye, no cut byte
        for (std::size_t c = 1; c < kDyeChannelCount; ++c) {
            putChannel24(buf, false, 0, 0, 0, 0);
        }

        PutLE32(buf, 0);                     // weapon dyes (v10)
        PutStrV1(buf, "");                   // body preset id (v11)
        PutStrV1(buf, "");                   // eyes: modName (v12)
        PutLE32(buf, 0);                     // eyes: localFormID (v12)
        PutStrV1(buf, "");                   // brows: modName (v16)
        PutLE32(buf, 0);                     // brows: localFormID (v16)
        PutStrV1(buf, "");                   // facial hair: modName (v16)
        PutLE32(buf, 0);                     // facial hair: localFormID (v16)
        for (int i = 0; i < 4; ++i) {
            buf.push_back(std::byte{ 0 });   // eye tint (v17)
        }
        for (int i = 0; i < 4; ++i) {
            buf.push_back(std::byte{ 0 });   // sclera tint (v18)
        }
        buf.push_back(std::byte{ 0 });       // eye blend (v19)
        for (int i = 0; i < 4; ++i) {
            buf.push_back(std::byte{ 0 });   // eye tint 2 (v20)
        }
        PutLE32(buf, 0);                     // invented head-part slots (v21)
        PutLE32(buf, 0);                     // head-part dyes (v22)
        buf.push_back(std::byte{ 0 });       // push-up (v23)

        OutfitLibrary back;
        CHECK(Decode(buf, 24u, back));       // LIBR v24, the outgoing inner version
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->DyeFor(2).channels[0].set);
            CHECK(o->DyeFor(2).channels[0].r == 10);
            CHECK(o->DyeFor(2).channels[0].mode == 5);
            CHECK(o->DyeFor(2).channels[0].cut == 128);
        }

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(buf.size()));
        outer.insert(outer.end(), buf.begin(), buf.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 24u, map));  // NPCO v24, outgoing outer
        CHECK(map.size() == 1);
        if (map.size() == 1) {
            const auto* f = map.begin()->second.library.At(0);
            CHECK(f != nullptr);
            if (f) {
                CHECK(f->DyeFor(2).channels[0].r == 10);
                CHECK(f->DyeFor(2).channels[0].cut == 128);
            }
        }
    }

    {  // The v23 migration: a slot colour becomes that piece's colour.
        const auto putChannel = [](std::vector<std::byte>& a_out, bool a_set,
                                   std::uint8_t a_r, std::uint8_t a_g,
                                   std::uint8_t a_b) {
            a_out.push_back(std::byte{ a_set ? std::uint8_t{ 1 } : std::uint8_t{ 0 } });
            a_out.push_back(static_cast<std::byte>(a_r));
            a_out.push_back(static_cast<std::byte>(a_g));
            a_out.push_back(static_cast<std::byte>(a_b));
            a_out.push_back(std::byte{ 255 });  // strength (v13)
            for (int i = 0; i < 6; ++i) {
                a_out.push_back(std::byte{ 0 });  // mode, second*, flake (v14/v15)
            }
            for (int fb = 0; fb < 2; ++fb) {      // palette then player (v15)
                for (int i = 0; i < 5; ++i) {
                    a_out.push_back(std::byte{ 0 });
                }
                a_out.push_back(std::byte{ 128 });  // gloss
            }
            a_out.push_back(std::byte{ 0 });      // blend: defer (v19)
        };

        std::vector<std::byte> buf;
        PutLE32(buf, 1);                     // outfit count
        PutLE32(buf, 1);                     // active
        PutStrV1(buf, "Worn");
        buf.push_back(std::byte{ 0 });       // favorite
        PutLE32(buf, 1);                     // armor slot count = 1
        PutLE32(buf, 2);                     // bit 2
        buf.push_back(static_cast<std::byte>(SlotEntry::Kind::kStyle));
        PutStrV1(buf, "Armors.esp");
        PutLE32(buf, 0x800);
        PutLE32(buf, 0);                     // weapon entry count
        PutLE32(buf, 0);                     // empty preset name (v3)
        buf.push_back(std::byte{ 0 });       // ORefitMode::kDefault (v3)
        PutLE32(buf, 0);                     // no per-hand overrides (v4)
        buf.push_back(std::byte{ 0 });       // HairMode::kAuto (v5)
        for (int i = 0; i < 4; ++i) {
            buf.push_back(std::byte{ 0 });   // hairTint (v6)
        }
        PutLE32(buf, 0);                     // hairStyle modName (v7)
        PutLE32(buf, 0);                     // hairStyle localFormID (v7)

        PutLE32(buf, 1);                     // one dye entry
        PutLE32(buf, 2);                     // on bit 2, no garment: v23
        PutLE32(buf, static_cast<std::uint32_t>(kDyeChannelCount));
        putChannel(buf, true, 10, 20, 30);
        for (std::size_t c = 1; c < kDyeChannelCount; ++c) {
            putChannel(buf, false, 0, 0, 0);
        }

        PutLE32(buf, 0);                     // weapon dyes (v10)
        PutStrV1(buf, "");                   // body preset id (v11)
        PutStrV1(buf, "");                   // eyes: modName (v12)
        PutLE32(buf, 0);                     // eyes: localFormID (v12)
        PutStrV1(buf, "");                   // brows: modName (v16)
        PutLE32(buf, 0);                     // brows: localFormID (v16)
        PutStrV1(buf, "");                   // facial hair: modName (v16)
        PutLE32(buf, 0);                     // facial hair: localFormID (v16)
        for (int i = 0; i < 4; ++i) {
            buf.push_back(std::byte{ 0 });   // eye tint (v17)
        }
        for (int i = 0; i < 4; ++i) {
            buf.push_back(std::byte{ 0 });   // sclera tint (v18)
        }
        buf.push_back(std::byte{ 0 });       // eye blend (v19)
        for (int i = 0; i < 4; ++i) {
            buf.push_back(std::byte{ 0 });   // eye tint 2 (v20)
        }
        PutLE32(buf, 0);                     // invented head-part slots (v21)
        PutLE32(buf, 0);                     // head-part dyes (v22)
        buf.push_back(std::byte{ 0 });       // push-up (v23)

        OutfitLibrary back;
        CHECK(Decode(buf, 23u, back));
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->DyeFor(2).channels[0].set);
            CHECK(o->DyeFor(2).channels[0].r == 10);

            Outfit swapped = *o;
            swapped.SetStyle(2, StyleRefKey{ "Armors.esp", 0x801 });
            CHECK(!swapped.DyeFor(2).Any());
            swapped.SetStyle(2, StyleRefKey{ "Armors.esp", 0x800 });
            CHECK(swapped.DyeFor(2).channels[0].r == 10);
        }
    }

    {  // The outgoing NPCO v19, end to end, step 3 of the four the bump note
       // lists. A v19 outer embeds LIBR v19 bytes, so the forge is the current
       // encode with only the v20 second eye colour dropped.
        OutfitLibrary lib;
        CHECK(lib.Create("StillReadableAtNpco19") >= 0);
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 13);  // drop v22 head dye + v21 slot count + v20 second eye: LIBR v19 bytes

        OutfitLibrary back;
        CHECK(Decode(bytes, 19u, back));  // LIBR v19, the outgoing inner version
        CHECK(back.Count() == 1);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(bytes.size()));
        outer.insert(outer.end(), bytes.begin(), bytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 19u, map));  // NPCO v19, outgoing outer
        CHECK(map.size() == 1);
    }

    {  // The outgoing NPCO v18, end to end, which is step 3 of the four the
        OutfitLibrary lib;
        CHECK(lib.Create("StillReadableAtNpco18") >= 0);
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 14);

        OutfitLibrary back;
        CHECK(Decode(bytes, 18u, back));  // LIBR v18, the outgoing inner version
        CHECK(back.Count() == 1);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(bytes.size()));
        outer.insert(outer.end(), bytes.begin(), bytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 18u, map));  // NPCO v18, outgoing outer
        CHECK(map.size() == 1);
    }

    {  // The outgoing NPCO v16, end to end. A v16 outer embeds LIBR v17
        OutfitLibrary lib;
        CHECK(lib.Create("StillReadableAtNpco16") >= 0);
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 18);  // drop v22 head dye + v21 count + v20 + v19 + v18 sclera: LIBR v17 bytes

        OutfitLibrary back;
        CHECK(Decode(bytes, 17u, back));  // LIBR v17, the outgoing inner version
        CHECK(back.Count() == 1);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(bytes.size()));
        outer.insert(outer.end(), bytes.begin(), bytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 16u, map));  // NPCO v16, outgoing outer
        CHECK(map.size() == 1);
    }

    {  // The outgoing version must still be accepted, and this is a second
        OutfitLibrary lib;
        CHECK(lib.Create("StillReadable") >= 0);
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 22);
        bytes.resize(bytes.size() - 8);  // v16 appends facial hair; this predates it

        OutfitLibrary back;
        CHECK(Decode(bytes, 12u, back));  // LIBR v12, the outgoing inner version

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(bytes.size()));
        outer.insert(outer.end(), bytes.begin(), bytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 12u, map));  // NPCO v12, outgoing outer
    }

    {  // And the same thing for the v14 bump, which is the one that would
        OutfitLibrary lib;
        CHECK(lib.Create("StillReadableAtV13") >= 0);
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 22);
        bytes.resize(bytes.size() - 8);  // v16 appends facial hair; this predates it

        OutfitLibrary back;
        CHECK(Decode(bytes, 13u, back));  // LIBR v13, the outgoing inner version
        CHECK(back.Count() == 1);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(bytes.size()));
        outer.insert(outer.end(), bytes.begin(), bytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 13u, map));  // NPCO v13, outgoing outer
        CHECK(map.size() == 1);
    }

    {
        OutfitLibrary lib;
        CHECK(lib.Create("StillReadableAtV14") >= 0);
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 22);
        bytes.resize(bytes.size() - 8);  // v16 appends facial hair; this predates it

        OutfitLibrary back;
        CHECK(Decode(bytes, 14u, back));  // LIBR v14, the outgoing inner version
        CHECK(back.Count() == 1);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(bytes.size()));
        outer.insert(outer.end(), bytes.begin(), bytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 14u, map));  // NPCO v14, outgoing outer
        CHECK(map.size() == 1);
    }

    {  // Facial hair survives a round trip at v16, beside the eye and brow
        OutfitLibrary lib;
        const int     idx = lib.Create("Bearded");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o      = lib.At(static_cast<std::size_t>(idx));
            o->eyes       = StyleRefKey{ "Eyes.esp", 0x111u };
            o->brows      = StyleRefKey{ "Brows.esp", 0x222u };
            o->facialHair = StyleRefKey{ "Beards.esp", 0x333u };
        }
        const int bare = lib.Create("CleanShaven");
        CHECK(bare >= 0);

        OutfitLibrary back;
        CHECK(Decode(Encode(lib), kCodecVersion, back));
        CHECK(back.Count() == 2);
        if (const auto* o = back.At(0)) {
            CHECK(o->eyes == (StyleRefKey{ "Eyes.esp", 0x111u }));
            CHECK(o->brows == (StyleRefKey{ "Brows.esp", 0x222u }));
            CHECK(o->facialHair == (StyleRefKey{ "Beards.esp", 0x333u }));
        }
        if (const auto* o = back.At(1)) {
            CHECK(o->facialHair.Empty());
        }
    }

    {  // And v15, the version this bump makes outgoing (facial hair).
        OutfitLibrary lib;
        CHECK(lib.Create("StillReadableAtV15") >= 0);
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 22);
        bytes.resize(bytes.size() - 8);  // v16 appends facial hair; v15 stops before it

        OutfitLibrary back;
        CHECK(Decode(bytes, 15u, back));  // LIBR v15, the outgoing inner version
        CHECK(back.Count() == 1);
        if (const auto* o = back.At(0)) {
            CHECK(o->name == "StillReadableAtV15");
            CHECK(o->facialHair.Empty());  // a v15 outfit names none, and that is right
        }

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(bytes.size()));
        outer.insert(outer.end(), bytes.begin(), bytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap map;
        CHECK(DecodeNpcAssignments(outer, 15u, map));  // NPCO v15, outgoing outer
        CHECK(map.size() == 1);
        const auto it = map.find(NpcKey{ "Skyrim.esm", 0x1A6C3u });
        CHECK(it != map.end());
        if (it != map.end()) {
            const auto* o = it->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->name == "StillReadableAtV15");
            }
        }
    }

    {  // End to end, the v11 boundary. NPCO v10 embeds LIBR v10 and must
       // remain readable after LIBR v11 appends the stable custom-body ID.
        OutfitLibrary inner;
        const int idx = inner.Create("FromNpcoV10");
        CHECK(idx >= 0);
        if (idx >= 0) {
            inner.At(static_cast<std::size_t>(idx))->obodyPreset = "Installed V10 Body";
        }
        auto innerBytes = Encode(inner);
        CHECK(innerBytes.size() > 20);
        // Encode writes the current version, so getting back to v10 bytes means
        // stripping every suffix appended since, newest first.
        innerBytes.resize(innerBytes.size() - 8);   // strip v16 facial hair
        innerBytes.resize(innerBytes.size() - 22);
        innerBytes.resize(innerBytes.size() - 16);  // strip v12 eyes + brows
        innerBytes.resize(innerBytes.size() - 4);   // strip v11 empty custom ID

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 1);
        PutStrV1(outer, "Baseline V10");
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0xD66u);

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 10, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C3u });
        CHECK(it != back.end());
        if (it != back.end()) {
            const auto* outfit = it->second.library.At(0);
            CHECK(outfit != nullptr);
            if (outfit) {
                CHECK(outfit->obodyPreset == "Installed V10 Body");
                CHECK(outfit->customBodyPresetId.empty());
            }
            CHECK(it->second.obodyBaseline == "Baseline V10");
            CHECK(it->second.hairBaselineLocalID == 0xD66u);
        }
    }

    {  // End to end, the v12 boundary. NPCO v11 embeds LIBR v11 and must stay
        OutfitLibrary inner;
        const int     idx = inner.Create("FromNpcoV11");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o               = inner.At(static_cast<std::size_t>(idx));
            o->customBodyPresetId = "custom-v11";
            o->hairStyle          = StyleRefKey{ "Hair.esp", 0x99u };
        }
        auto innerBytes = Encode(inner);
        CHECK(innerBytes.size() > 16);
        innerBytes.resize(innerBytes.size() - 8);   // strip v16 facial hair
        innerBytes.resize(innerBytes.size() - 22);
        innerBytes.resize(innerBytes.size() - 16);  // back to exactly v11 bytes

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 1);
        PutStrV1(outer, "Baseline V11");
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0xD66u);

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 11, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C3u });
        CHECK(it != back.end());
        if (it != back.end()) {
            const auto* outfit = it->second.library.At(0);
            CHECK(outfit != nullptr);
            if (outfit) {
                // Everything v11 carried survives...
                CHECK(outfit->name == "FromNpcoV11");
                CHECK(outfit->customBodyPresetId == "custom-v11");
                CHECK(outfit->hairStyle == (StyleRefKey{ "Hair.esp", 0x99u }));
                // ...and the fields it never had decode to leave-them-alone.
                CHECK(outfit->eyes.Empty());
                CHECK(outfit->brows.Empty());
            }
            CHECK(it->second.obodyBaseline == "Baseline V11");
        }
    }

    {  // End to end, the v13 boundary. NPCO v12 embeds LIBR v12 and must stay
        OutfitLibrary inner;
        const int     idx = inner.Create("FromNpcoV12");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o               = inner.At(static_cast<std::size_t>(idx));
            o->customBodyPresetId = "custom-v12";
            o->hairStyle          = StyleRefKey{ "Hair.esp", 0x99u };
        }
        auto innerBytes = Encode(inner);
        innerBytes.resize(innerBytes.size() - 22);
        innerBytes.resize(innerBytes.size() - 8);  // v16 appends facial hair; this inner predates it
        CHECK(innerBytes.size() > 16);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 1);
        PutStrV1(outer, "Baseline V12");
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0xD66u);

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 12, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C3u });
        CHECK(it != back.end());
        if (it != back.end()) {
            const auto* outfit = it->second.library.At(0);
            CHECK(outfit != nullptr);
            if (outfit) {
                CHECK(outfit->name == "FromNpcoV12");
                CHECK(outfit->customBodyPresetId == "custom-v12");
                CHECK(outfit->hairStyle == (StyleRefKey{ "Hair.esp", 0x99u }));
            }
            CHECK(it->second.obodyBaseline == "Baseline V12");
        }
    }

    {  // End to end, the v14 boundary. NPCO v13 embeds LIBR v13 and must stay
        OutfitLibrary inner;
        const int     idx = inner.Create("FromNpcoV13");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o               = inner.At(static_cast<std::size_t>(idx));
            o->customBodyPresetId = "custom-v13";
            o->hairStyle          = StyleRefKey{ "Hair.esp", 0x99u };
            o->eyes               = StyleRefKey{ "Eyes.esp", 0x55u };
        }
        auto innerBytes = Encode(inner);
        innerBytes.resize(innerBytes.size() - 22);
        innerBytes.resize(innerBytes.size() - 8);  // v16 appends facial hair; this inner predates it
        CHECK(innerBytes.size() > 16);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 1);
        PutStrV1(outer, "Baseline V13");
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0xD66u);

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 13, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C3u });
        CHECK(it != back.end());
        if (it != back.end()) {
            const auto* outfit = it->second.library.At(0);
            CHECK(outfit != nullptr);
            if (outfit) {
                CHECK(outfit->name == "FromNpcoV13");
                CHECK(outfit->customBodyPresetId == "custom-v13");
                CHECK(outfit->hairStyle == (StyleRefKey{ "Hair.esp", 0x99u }));
                CHECK(outfit->eyes == (StyleRefKey{ "Eyes.esp", 0x55u }));
            }
            CHECK(it->second.obodyBaseline == "Baseline V13");
        }
    }

    {  // End to end, the v15 boundary. NPCO v14 embeds LIBR v14 and must stay
        OutfitLibrary inner;
        const int     idx = inner.Create("FromNpcoV14");
        CHECK(idx >= 0);
        if (idx >= 0) {
            inner.At(static_cast<std::size_t>(idx))->customBodyPresetId = "custom-v14";
        }
        auto innerBytes = Encode(inner);
        innerBytes.resize(innerBytes.size() - 22);
        innerBytes.resize(innerBytes.size() - 8);  // v16 appends facial hair; this inner predates it

        std::vector<std::byte> outer;
        PutLE32(outer, 1);
        PutStrV1(outer, "Skyrim.esm");
        PutLE32(outer, 0x1A6C3u);
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);
        PutStrV1(outer, "");
        PutLE32(outer, 0);

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 14, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C3u });
        CHECK(it != back.end());
        if (it != back.end()) {
            const auto* outfit = it->second.library.At(0);
            CHECK(outfit != nullptr);
            if (outfit) {
                CHECK(outfit->name == "FromNpcoV14");
                CHECK(outfit->customBodyPresetId == "custom-v14");
            }
        }
    }

    {  // A two-stop channel survives a full library round trip at v14, on
        OutfitLibrary lib;
        const int     idx = lib.Create("TwoStop");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto*      o = lib.At(static_cast<std::size_t>(idx));
            DyeChannel ch{};
            ch.set = true;
            ch.r = 0x8F; ch.g = 0xA7; ch.b = 0xC4;
            ch.strength  = 200;
            ch.mode      = 2;
            ch.secondSet = true;
            ch.r2 = 0xC9; ch.g2 = 0xA0; ch.b2 = 0xD8;
            o->SetDye(3u, DyeChannelId::kPrimary, ch);
            o->SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary, ch,
                            WeaponHand::Both);
        }
        OutfitLibrary back;
        CHECK(Decode(Encode(lib), kCodecVersion, back));
        CHECK(back.Count() == 1);
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            const auto& arm = o->DyeFor(3u).channels[0];
            CHECK(arm.mode == 2);
            CHECK(arm.secondSet);
            CHECK(arm.r2 == 0xC9 && arm.g2 == 0xA0 && arm.b2 == 0xD8);
            CHECK(arm.strength == 200);

            bool sawWeapon = false;
            o->ForEachWeaponDye([&](WeaponClass, WeaponHand, const SlotDye& d) {
                sawWeapon = true;
                CHECK(d.channels[0].mode == 2);
                CHECK(d.channels[0].secondSet);
                CHECK(d.channels[0].b2 == 0xD8);
            });
            CHECK(sawWeapon);
        }
    }

    {  // Strength survives a v13 round trip, on armour and on a weapon.
        OutfitLibrary lib;
        const int     idx = lib.Create("Strength");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto*      o = lib.At(static_cast<std::size_t>(idx));
            DyeChannel ch{};
            ch.set = true;
            ch.r = 200; ch.g = 40; ch.b = 40;
            ch.strength = 77;
            o->SetDye(3u, DyeChannelId::kPrimary, ch);
            o->SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary, ch,
                            WeaponHand::Both);
        }
        OutfitLibrary back;
        CHECK(Decode(Encode(lib), kCodecVersion, back));
        CHECK(back.Count() == 1);
        if (back.Count() == 1) {
            const auto* o = back.At(0);
            CHECK(o->DyeFor(3u).channels[0].strength == 77);
            bool sawWeapon = false;
            o->ForEachWeaponDye([&](WeaponClass, WeaponHand, const SlotDye& d) {
                sawWeapon = true;
                CHECK(d.channels[0].strength == 77);
            });
            CHECK(sawWeapon);
        }
    }

    {  // And a v12 channel comes back at full strength, which is the half of
        const std::byte v12[]{ std::byte{ 1 }, std::byte{ 200 }, std::byte{ 40 },
                               std::byte{ 40 } };
        detail::Reader r12{ std::span<const std::byte>{ v12 } };
        DyeChannel     out12{};
        CHECK(detail::GetChannel(r12, 12u, out12));
        CHECK(out12.set && out12.r == 200 && out12.g == 40 && out12.b == 40);
        CHECK(out12.strength == 255);  // full force, not grey
        CHECK(r12.pos == 4);           // and it read no byte that was never written

        const std::byte v13[]{ std::byte{ 1 }, std::byte{ 200 }, std::byte{ 40 },
                               std::byte{ 40 }, std::byte{ 77 } };
        detail::Reader r13{ std::span<const std::byte>{ v13 } };
        DyeChannel     out13{};
        CHECK(detail::GetChannel(r13, 13u, out13));
        CHECK(out13.strength == 77);
        CHECK(r13.pos == 5);

        // A v13 reader handed a truncated channel fails rather than inventing
        // a strength, so a corrupt record is refused instead of half-read.
        detail::Reader rShort{ std::span<const std::byte>{ v12 } };
        DyeChannel     outShort{};
        CHECK(!detail::GetChannel(rShort, 13u, outShort));
    }

    {  // v15 round trip: a channel carrying everything a channel can carry
        DyeChannel in{};
        in.set      = true;
        in.r        = 0x8F;
        in.g        = 0xA7;
        in.b        = 0xC4;
        in.strength = 200;
        in.mode     = 2;
        in.secondSet = true;
        in.r2       = 0xC9;
        in.g2       = 0xA0;
        in.b2       = 0xD8;
        in.flake    = 160;
        in.palette.sheenSet = true;
        in.palette.sheenR   = 0xFF;
        in.palette.sheenG   = 0xF4;
        in.palette.sheenB   = 0xD0;
        in.palette.glossSet = true;
        in.palette.gloss    = 210;
        in.player.glossSet  = true;
        in.player.gloss     = 90;
        in.cut              = 51;

        std::vector<std::byte> bytes;
        detail::PutChannel(bytes, in);
        // set..b2 (10) + flake (1) + palette block (6) + player block (6)
        // + the v19 blend (1) + the v25 cut (1)
        CHECK(bytes.size() == 25);

        detail::Reader rd{ std::span<const std::byte>{ bytes } };
        DyeChannel     out{};
        CHECK(detail::GetChannel(rd, kCodecVersion, out));
        CHECK(out == in);
        CHECK(rd.pos == bytes.size());
    }

    {  // The literal 14, never kCodecVersion - 1, same rule as the 13 below.
        const std::byte v14[]{ std::byte{ 1 },    std::byte{ 0x8F }, std::byte{ 0xA7 },
                               std::byte{ 0xC4 }, std::byte{ 200 },  std::byte{ 2 },
                               std::byte{ 1 },    std::byte{ 0xC9 }, std::byte{ 0xA0 },
                               std::byte{ 0xD8 } };
        detail::Reader r14{ std::span<const std::byte>{ v14 } };
        DyeChannel     out14{};
        CHECK(detail::GetChannel(r14, 14u, out14));
        CHECK(out14.set && out14.mode == 2 && out14.secondSet && out14.b2 == 0xD8);
        CHECK(out14.flake == 0);
        CHECK(!out14.palette.sheenSet && !out14.palette.glossSet);
        CHECK(out14.palette.gloss == kDyeNeutral);  // default, not zero
        CHECK(!out14.player.sheenSet && !out14.player.glossSet);
        CHECK(r14.pos == 10);

        // A v15 reader handed a v14 channel fails rather than inventing a
        // finish, so a truncated record is refused instead of half-read.
        detail::Reader rShort15{ std::span<const std::byte>{ v14 } };
        DyeChannel     outShort15{};
        CHECK(!detail::GetChannel(rShort15, 15u, outShort15));
    }

    {  // The literal 13, never kCodecVersion - 1. PersistenceCodec.h keeps
        const std::byte v13[]{ std::byte{ 1 },    std::byte{ 0x8F }, std::byte{ 0xA7 },
                               std::byte{ 0xC4 }, std::byte{ 200 } };
        detail::Reader r13{ std::span<const std::byte>{ v13 } };
        DyeChannel     out13{};
        CHECK(detail::GetChannel(r13, 13u, out13));
        CHECK(out13.set && out13.r == 0x8F && out13.g == 0xA7 && out13.b == 0xC4);
        CHECK(out13.strength == 200);
        CHECK(out13.mode == 0);
        CHECK(!out13.secondSet);
        CHECK(out13.r2 == 0 && out13.g2 == 0 && out13.b2 == 0);
        CHECK(r13.pos == 5);  // it consumed the v13 record and no more

        for (std::uint32_t v = 8; v <= 13; ++v) {
            detail::Reader rv{ std::span<const std::byte>{ v13 } };
            DyeChannel     outv{};
            CHECK(detail::GetChannel(rv, v, outv));
            CHECK(outv.mode == 0);
            CHECK(!outv.secondSet);
        }

        detail::Reader rShort14{ std::span<const std::byte>{ v13 } };
        DyeChannel     outShort14{};
        CHECK(!detail::GetChannel(rShort14, 14u, outShort14));
    }

    {  // End to end: a real 0.4.0 save. NPCO v4 outer wrapping a genuine LIBR
        OutfitLibrary inner;
        const int     idx = inner.Create("Follower Look");
        CHECK(idx >= 0);
        inner.At(static_cast<std::size_t>(idx))->hair = HairMode::kHide;

        auto innerBytes = Encode(inner);
        CHECK(innerBytes.size() > 20);
        innerBytes.resize(innerBytes.size() - 70);

        // Hand-build the NPCO v4 outer wire shape around it.
        std::vector<std::byte> outer;
        detail::PutU32(outer, 1u);                  // entry count
        detail::PutStr(outer, "Skyrim.esm");        // key: mod name
        detail::PutU32(outer, 0x1A6C0u);            // key: local form ID
        detail::PutU32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        detail::PutU32(outer, 1u);                  // v2+: obodyBaselineCaptured
        detail::PutStr(outer, "Preset A");          // v2+: obodyBaseline

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 4, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C0u });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(it->second.library.Count() == 1);
            CHECK(it->second.obodyBaselineCaptured);
            CHECK(it->second.obodyBaseline == "Preset A");
            // v4's outer shape has no hair triple either (v6 appended it), so
            // the follower reads back as never having had a colour captured.
            CHECK(!it->second.hairBaselineCaptured);
            CHECK(it->second.hairBaselineMod.empty());
            CHECK(it->second.hairBaselineLocalID == 0u);
            const auto* o = it->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->hair == HairMode::kHide);
                CHECK(!o->hairTint.set);  // v5 bytes carry no tint
            }
        }
    }

    {  // The v8 dye boundary. A LIBR v8 payload writes three channels per
        OutfitLibrary lib;
        const int     idx = lib.Create("V8Dye");
        CHECK(idx >= 0);

        auto bytes = Encode(lib);
        CHECK(bytes.size() > 8);
        bytes.resize(bytes.size() - 58);  // +8: v17 eye tint, v18 sclera; +1: v19 eye blend; +4: v22 head dye

        PutLE32(bytes, 1);   // one dyed slot
        PutLE32(bytes, 2);   // slot bit 2 (Body)
        // Exactly three channels, no count ahead of them: that is v8.
        const std::uint8_t v8[3][4] = {
            { 1, 10, 20, 30 }, { 1, 40, 50, 60 }, { 0, 0, 0, 0 }
        };
        for (const auto& ch : v8) {
            for (const auto b : ch) {
                bytes.push_back(static_cast<std::byte>(b));
            }
        }

        OutfitLibrary out;
        CHECK(Decode(bytes, 8, out));   // 8, not kCodecVersion - the whole point
        CHECK(out.Count() == 1);
        const auto* o = out.At(0);
        CHECK(o != nullptr);
        if (o) {
            const auto& dye = o->DyeFor(2);
            CHECK(dye.channels[0] == (DyeChannel{ true, 10, 20, 30 }));
            CHECK(dye.channels[1] == (DyeChannel{ true, 40, 50, 60 }));
            CHECK(!dye.channels[2].set);
            // The channels v8 never knew about stay off rather than picking up
            // whatever followed on the wire.
            CHECK(!dye.channels[3].set);
            CHECK(!dye.channels[kDyeChannelCount - 1].set);
        }

        OutfitLibrary wrong;
        CHECK(!Decode(bytes, kCodecVersion, wrong));
    }

    {  // End to end, the v8 boundary. NPCO v8 outer wrapping a genuine LIBR v8
        OutfitLibrary inner;
        const int     idx = inner.Create("FromNpcoV8");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o = inner.At(static_cast<std::size_t>(idx));
            CHECK(o != nullptr);
            if (o) {
                o->hair     = HairMode::kHide;
                o->hairTint = HairTint{ true, 12, 34, 56 };
            }
        }
        auto innerBytes = Encode(inner);
        CHECK(innerBytes.size() > 4);
        innerBytes.resize(innerBytes.size() - 54);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);                       // entry count
        PutStrV1(outer, "Skyrim.esm");           // key: mod name
        PutLE32(outer, 0x1A6C1u);                // key: local form ID
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 1);                       // v2+: obodyBaselineCaptured
        PutStrV1(outer, "Preset H");             // v2+: obodyBaseline
        PutLE32(outer, 1);                       // v6+: hairBaselineCaptured
        PutStrV1(outer, "Skyrim.esm");           // v6+: hairBaselineMod
        PutLE32(outer, 0xD64u);                  // v6+: hairBaselineLocalID

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 8, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C1u });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(it->second.library.Count() == 1);
            const auto* o = it->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->name == "FromNpcoV8");
                CHECK(o->hair == HairMode::kHide);
                CHECK(o->hairTint.set);
                CHECK(o->hairTint.r == 12);
            }
        }
    }

    {  // v10 weapon dye round trip. Three storages have to survive, and the
        OutfitLibrary lib;
        const int     idx = lib.Create("WeaponDye");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o = lib.At(static_cast<std::size_t>(idx));
            CHECK(o != nullptr);
            if (o) {
                o->SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary,
                                DyeChannel{ true, 10, 20, 30 });
                o->SetWeaponDye(WeaponClass::Sword, DyeChannelId::kSecondary,
                                DyeChannel{ true, 40, 50, 60 });
                o->SetWeaponDye(WeaponClass::Staff, DyeChannelId::kPrimary,
                                DyeChannel{ true, 70, 80, 90 }, WeaponHand::Right);
                // Explicitly emptied, not absent.
                o->ClearWeaponDye(WeaponClass::Sword, WeaponHand::Left);
                // And an armour dye alongside, so the two blocks are proven not
                // to read each other's bytes.
                o->SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 1, 2, 3 });
            }
        }

        OutfitLibrary back;
        CHECK(Decode(Encode(lib), kCodecVersion, back));
        CHECK(back.Count() == 1);
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->WeaponDyeFor(WeaponClass::Sword).channels[0] ==
                  (DyeChannel{ true, 10, 20, 30 }));
            CHECK(o->WeaponDyeFor(WeaponClass::Sword).channels[1] ==
                  (DyeChannel{ true, 40, 50, 60 }));
            CHECK(o->ResolvedWeaponDyeFor(WeaponClass::Staff, WeaponHand::Right)
                      .channels[0] == (DyeChannel{ true, 70, 80, 90 }));
            CHECK(o->WeaponDyeOverrideFor(WeaponClass::Sword, WeaponHand::Left) != nullptr);
            CHECK(!o->ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Left).Any());
            CHECK(o->WeaponDyeOverrideFor(WeaponClass::Sword, WeaponHand::Right) == nullptr);
            CHECK(o->ResolvedWeaponDyeFor(WeaponClass::Sword, WeaponHand::Right)
                      .channels[0] == (DyeChannel{ true, 10, 20, 30 }));
            CHECK(o->DyeFor(2).channels[0] == (DyeChannel{ true, 1, 2, 3 }));
        }
    }

    {  // The v10 golden tail. Pins the weapon dye block's byte layout, which
        OutfitLibrary lib;
        const int     idx = lib.Create("Golden");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o = lib.At(static_cast<std::size_t>(idx));
            CHECK(o != nullptr);
            if (o) {
                o->SetWeaponDye(WeaponClass::Dagger, DyeChannelId::kPrimary,
                                DyeChannel{ true, 9, 8, 7 }, WeaponHand::Right);
                o->SetWeaponDye(WeaponClass::Sword, DyeChannelId::kPrimary,
                                DyeChannel{ true, 1, 2, 3 });
            }
        }
        const auto bytes = Encode(lib);

        std::vector<std::byte> tail;
        PutLE32(tail, 2);  // two stored weapon dyes
        // Sword (0) / Both (0) first, because canonical order sorts by class.
        tail.push_back(static_cast<std::byte>(WeaponClass::Sword));
        tail.push_back(static_cast<std::byte>(WeaponHand::Both));
        PutLE32(tail, static_cast<std::uint32_t>(kDyeChannelCount));
        for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
            const std::uint8_t ch[25] = { c == 0 ? std::uint8_t{ 1 } : std::uint8_t{ 0 },
                                          c == 0 ? std::uint8_t{ 1 } : std::uint8_t{ 0 },
                                          c == 0 ? std::uint8_t{ 2 } : std::uint8_t{ 0 },
                                          c == 0 ? std::uint8_t{ 3 } : std::uint8_t{ 0 },
                                          std::uint8_t{ 255 },
                                          std::uint8_t{ 0 },    // v14 mode
                                          std::uint8_t{ 0 },    // v14 secondSet
                                          std::uint8_t{ 0 },    // v14 r2
                                          std::uint8_t{ 0 },    // v14 g2
                                          std::uint8_t{ 0 },    // v14 b2
                                          std::uint8_t{ 0 },    // v15 flake
                                          std::uint8_t{ 0 },    // v15 pal.sheenSet
                                          std::uint8_t{ 0 },    // v15 pal.sheenR
                                          std::uint8_t{ 0 },    // v15 pal.sheenG
                                          std::uint8_t{ 0 },    // v15 pal.sheenB
                                          std::uint8_t{ 0 },    // v15 pal.glossSet
                                          std::uint8_t{ 128 },  // v15 pal.gloss (kDyeNeutral)
                                          std::uint8_t{ 0 },    // v15 plr.sheenSet
                                          std::uint8_t{ 0 },    // v15 plr.sheenR
                                          std::uint8_t{ 0 },    // v15 plr.sheenG
                                          std::uint8_t{ 0 },    // v15 plr.sheenB
                                          std::uint8_t{ 0 },    // v15 plr.glossSet
                                          std::uint8_t{ 128 },  // v15 plr.gloss
                                          std::uint8_t{ 0 },    // v19 blend: defer
                                          std::uint8_t{ 128 } };  // v25 cut: halfway
            for (const auto b : ch) {
                tail.push_back(static_cast<std::byte>(b));
            }
        }
        // Dagger (1) / Right (1) second.
        tail.push_back(static_cast<std::byte>(WeaponClass::Dagger));
        tail.push_back(static_cast<std::byte>(WeaponHand::Right));
        PutLE32(tail, static_cast<std::uint32_t>(kDyeChannelCount));
        for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
            const std::uint8_t ch[25] = { c == 0 ? std::uint8_t{ 1 } : std::uint8_t{ 0 },
                                          c == 0 ? std::uint8_t{ 9 } : std::uint8_t{ 0 },
                                          c == 0 ? std::uint8_t{ 8 } : std::uint8_t{ 0 },
                                          c == 0 ? std::uint8_t{ 7 } : std::uint8_t{ 0 },
                                          std::uint8_t{ 255 },
                                          std::uint8_t{ 0 },    // v14 mode
                                          std::uint8_t{ 0 },    // v14 secondSet
                                          std::uint8_t{ 0 },    // v14 r2
                                          std::uint8_t{ 0 },    // v14 g2
                                          std::uint8_t{ 0 },    // v14 b2
                                          std::uint8_t{ 0 },    // v15 flake
                                          std::uint8_t{ 0 },    // v15 pal.sheenSet
                                          std::uint8_t{ 0 },    // v15 pal.sheenR
                                          std::uint8_t{ 0 },    // v15 pal.sheenG
                                          std::uint8_t{ 0 },    // v15 pal.sheenB
                                          std::uint8_t{ 0 },    // v15 pal.glossSet
                                          std::uint8_t{ 128 },  // v15 pal.gloss
                                          std::uint8_t{ 0 },    // v15 plr.sheenSet
                                          std::uint8_t{ 0 },    // v15 plr.sheenR
                                          std::uint8_t{ 0 },    // v15 plr.sheenG
                                          std::uint8_t{ 0 },    // v15 plr.sheenB
                                          std::uint8_t{ 0 },    // v15 plr.glossSet
                                          std::uint8_t{ 128 },  // v15 plr.gloss
                                          std::uint8_t{ 0 },    // v19 blend: defer
                                          std::uint8_t{ 128 } };  // v25 cut: halfway
            for (const auto b : ch) {
                tail.push_back(static_cast<std::byte>(b));
            }
        }
        PutLE32(tail, 0);  // v11 custom body ID is empty
        PutLE32(tail, 0);  // v12 eyes: empty modName
        PutLE32(tail, 0);  // v12 eyes: localFormID
        PutLE32(tail, 0);  // v12 brows: empty modName
        PutLE32(tail, 0);  // v12 brows: localFormID
        PutLE32(tail, 0);  // v16 facial hair: empty modName
        PutLE32(tail, 0);  // v16 facial hair: localFormID
        tail.push_back(std::byte{ 0 });  // v17 eyeTint disabled
        tail.push_back(std::byte{ 0 });  // v17 eyeTint.r
        tail.push_back(std::byte{ 0 });  // v17 eyeTint.g
        tail.push_back(std::byte{ 0 });  // v17 eyeTint.b
        tail.push_back(std::byte{ 0 });  // v18 scleraTint disabled
        tail.push_back(std::byte{ 0 });  // v18 scleraTint.r
        tail.push_back(std::byte{ 0 });  // v18 scleraTint.g
        tail.push_back(std::byte{ 0 });  // v18 scleraTint.b
        tail.push_back(std::byte{ 0 });  // v19 eyeBlend: defer
        tail.push_back(std::byte{ 0 });  // v20 eyeTint2 disabled
        tail.push_back(std::byte{ 0 });  // v20 eyeTint2.r
        tail.push_back(std::byte{ 0 });  // v20 eyeTint2.g
        tail.push_back(std::byte{ 0 });  // v20 eyeTint2.b
        PutLE32(tail, 0);  // v21 invented head-part slots: a count of none
        PutLE32(tail, 0);  // v22 head-part dyes: a count of none
        tail.push_back(std::byte{ 0 });  // v23 push-up: none

        CHECK(bytes.size() >= tail.size());
        if (bytes.size() >= tail.size()) {
            const auto off = bytes.size() - tail.size();
            bool       same = true;
            for (std::size_t i = 0; i < tail.size(); ++i) {
                if (bytes[off + i] != tail[i]) {
                    same = false;
                }
            }
            CHECK(same);
        }
    }

    {  // The v9 boundary, and the negative control for where the block went.
        std::vector<std::byte> dyes;
        PutV9DyeEntry(dyes, 2, { { 0, { 11, 22, 33 } }, { 1, { 44, 55, 66 } } });
        PutV9DyeEntry(dyes, 7, { { 0, { 77, 88, 99 } } });
        const auto bytes = EncodeV9OneOutfit("V9Boundary", HairMode::kAuto, 2, dyes);

        OutfitLibrary out;
        CHECK(Decode(bytes, 9, out));  // 9, not kCodecVersion - the whole point
        CHECK(out.Count() == 1);
        const auto* o = out.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->DyeFor(2).channels[0] == (DyeChannel{ true, 11, 22, 33 }));
            CHECK(o->DyeFor(2).channels[1] == (DyeChannel{ true, 44, 55, 66 }));
            CHECK(o->DyeFor(7).channels[0] == (DyeChannel{ true, 77, 88, 99 }));
            CHECK(!o->AnyWeaponDye());
            CHECK(o->WeaponDyeOverrideFor(WeaponClass::Sword, WeaponHand::Left) == nullptr);
        }

        OutfitLibrary wrong;
        bool          sameData = false;
        if (Decode(bytes, kCodecVersion, wrong) && wrong.At(0)) {
            sameData = wrong.At(0)->DyeFor(2).channels[0] ==
                       (DyeChannel{ true, 11, 22, 33 });
        }
        CHECK(!sameData);
    }

    {  // End to end, the v9 boundary. NPCO v9 outer wrapping a genuine LIBR v9
        std::vector<std::byte> dyes;
        PutV9DyeEntry(dyes, 2, { { 0, { 5, 6, 7 } } });
        const auto innerBytes =
            EncodeV9OneOutfit("FromNpcoV9", HairMode::kHide, 1, dyes);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);                       // entry count
        PutStrV1(outer, "Skyrim.esm");           // key: mod name
        PutLE32(outer, 0x1A6C2u);                // key: local form ID
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 1);                       // v2+: obodyBaselineCaptured
        PutStrV1(outer, "Preset K");             // v2+: obodyBaseline
        PutLE32(outer, 1);                       // v6+: hairBaselineCaptured
        PutStrV1(outer, "Skyrim.esm");           // v6+: hairBaselineMod
        PutLE32(outer, 0xD65u);                  // v6+: hairBaselineLocalID

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 9, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C2u });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(it->second.library.Count() == 1);
            const auto* o = it->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->name == "FromNpcoV9");
                CHECK(o->hair == HairMode::kHide);
                CHECK(o->DyeFor(2).channels[0] == (DyeChannel{ true, 5, 6, 7 }));
            }
        }
    }

    {  // End to end, the v6 boundary. NPCO v5 outer wrapping a genuine LIBR v6
        OutfitLibrary inner;
        const int     idx = inner.Create("FromNpcoV5");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o = inner.At(static_cast<std::size_t>(idx));
            CHECK(o != nullptr);
            if (o) {
                o->hair     = HairMode::kHide;
                o->hairTint = HairTint{ true, 200, 40, 90 };
            }
        }

        auto innerBytes = Encode(inner);
        CHECK(innerBytes.size() > 16);
        innerBytes.resize(innerBytes.size() - 66);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);                       // entry count
        PutStrV1(outer, "Skyrim.esm");           // key: mod name
        PutLE32(outer, 0x1A6C0u);                // key: local form ID
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 1);                       // v2+: obodyBaselineCaptured
        PutStrV1(outer, "Preset B");             // v2+: obodyBaseline

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 5, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C0u });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(it->second.library.Count() == 1);
            CHECK(it->second.obodyBaselineCaptured);
            CHECK(it->second.obodyBaseline == "Preset B");
            // v5 carries no hair triple, so the follower reads back uncaptured
            // rather than picking up whatever followed on the wire.
            CHECK(!it->second.hairBaselineCaptured);
            CHECK(it->second.hairBaselineMod.empty());
            CHECK(it->second.hairBaselineLocalID == 0u);
            const auto* o = it->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->name == "FromNpcoV5");
                CHECK(o->hair == HairMode::kHide);
                CHECK(o->hairTint.set);      // LIBR v6 inner: the tint is there
                CHECK(o->hairTint.r == 200);
                CHECK(o->hairTint.g == 40);
                CHECK(o->hairTint.b == 90);
            }
        }
    }

    {  // End to end, the v7 boundary. NPCO v6 outer wrapping a genuine LIBR v6
        OutfitLibrary inner;
        const int     idx = inner.Create("FromNpcoV6");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o = inner.At(static_cast<std::size_t>(idx));
            CHECK(o != nullptr);
            if (o) {
                o->hair     = HairMode::kShow;
                o->hairTint = HairTint{ true, 11, 22, 33 };
            }
        }

        auto innerBytes = Encode(inner);
        CHECK(innerBytes.size() > 16);
        innerBytes.resize(innerBytes.size() - 66);

        std::vector<std::byte> outer;
        PutLE32(outer, 1);                       // entry count
        PutStrV1(outer, "Skyrim.esm");           // key: mod name
        PutLE32(outer, 0x1A6C0u);                // key: local form ID
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 1);                       // v2+: obodyBaselineCaptured
        PutStrV1(outer, "Preset C");             // v2+: obodyBaseline
        PutLE32(outer, 1);                       // v6+: hairBaselineCaptured
        PutStrV1(outer, "Skyrim.esm");           // v6+: hairBaselineMod
        PutLE32(outer, 0x0A042Fu);               // v6+: hairBaselineLocalID

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 6, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C0u });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(it->second.library.Count() == 1);
            CHECK(it->second.obodyBaselineCaptured);
            CHECK(it->second.obodyBaseline == "Preset C");
            // v6's outer does carry the hair triple, unlike v5's.
            CHECK(it->second.hairBaselineCaptured);
            CHECK(it->second.hairBaselineMod == "Skyrim.esm");
            CHECK(it->second.hairBaselineLocalID == 0x0A042Fu);
            const auto* o = it->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->name == "FromNpcoV6");
                CHECK(o->hair == HairMode::kShow);
                CHECK(o->hairTint.set);
                CHECK(o->hairTint.r == 11);
                // A v6 inner carries no style, so it must read back empty
                // rather than picking up whatever followed on the wire.
                CHECK(o->hairStyle.Empty());
            }
        }
    }

    {  // End to end, the v8 boundary. NPCO v7 outer wrapping a genuine LIBR v7
        OutfitLibrary inner;
        const int     idx = inner.Create("FromNpcoV7");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o = inner.At(static_cast<std::size_t>(idx));
            CHECK(o != nullptr);
            if (o) {
                o->SetStyle(kBitBody, StyleRefKey{ "Armors.esp", 0x801 });
                o->hairStyle = StyleRefKey{ "ApachiiSkyHair.esm", 0x0012C4u };
            }
        }

        auto innerBytes = Encode(inner);
        CHECK(innerBytes.size() > 8);
        innerBytes.resize(innerBytes.size() - 58);  // +8: v17 eye tint, v18 sclera; +1: v19 eye blend; +4: v22 head dye

        std::vector<std::byte> outer;
        PutLE32(outer, 1);                       // entry count
        PutStrV1(outer, "Skyrim.esm");           // key: mod name
        PutLE32(outer, 0x1A6C0u);                // key: local form ID
        PutLE32(outer, static_cast<std::uint32_t>(innerBytes.size()));
        outer.insert(outer.end(), innerBytes.begin(), innerBytes.end());
        PutLE32(outer, 1);                       // v2+: obodyBaselineCaptured
        PutStrV1(outer, "Preset D");             // v2+: obodyBaseline
        PutLE32(outer, 1);                       // v6+: hairBaselineCaptured
        PutStrV1(outer, "Skyrim.esm");           // v6+: hairBaselineMod
        PutLE32(outer, 0x0A042Fu);               // v6+: hairBaselineLocalID

        NpcAssignmentMap back;
        CHECK(DecodeNpcAssignments(outer, 7, back));
        CHECK(back.size() == 1);
        const auto it = back.find(NpcKey{ "Skyrim.esm", 0x1A6C0u });
        CHECK(it != back.end());
        if (it != back.end()) {
            CHECK(it->second.library.Count() == 1);
            CHECK(it->second.obodyBaselineCaptured);
            CHECK(it->second.obodyBaseline == "Preset D");
            CHECK(it->second.hairBaselineCaptured);
            CHECK(it->second.hairBaselineMod == "Skyrim.esm");
            CHECK(it->second.hairBaselineLocalID == 0x0A042Fu);
            const auto* o = it->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->name == "FromNpcoV7");
                CHECK(o->EntryFor(kBitBody).kind == SlotEntry::Kind::kStyle);
                CHECK(o->EntryFor(kBitBody).style.modName == "Armors.esp");
                CHECK(o->hairStyle.modName == "ApachiiSkyHair.esm");
                // A v7 inner carries no dye, so every channel must read back
                // off rather than picking up whatever followed on the wire.
                CHECK(!o->AnyDye());
            }
        }
    }

    {  // Hair style round-trips at the current version.
        OutfitLibrary lib;
        const int     idx = lib.Create("Styled");
        CHECK(idx >= 0);
        if (idx >= 0) {
            auto* o = lib.At(static_cast<std::size_t>(idx));
            CHECK(o != nullptr);
            if (o) {
                o->hairStyle = StyleRefKey{ "ApachiiSkyHair.esm", 0x0012C4u };
            }
        }
        OutfitLibrary back;
        CHECK(Decode(Encode(lib), kCodecVersion, back));
        CHECK(back.Count() == 1);
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->hairStyle.modName == "ApachiiSkyHair.esm");
            CHECK(o->hairStyle.localFormID == 0x0012C4u);
        }
    }

    {  // v8 dye round trip
        OutfitLibrary lib;
        const int idx = lib.Create("Dyed");
        CHECK(idx == 0);
        auto* o = lib.At(0);
        o->SetStyle(2, StyleRefKey{ "Skyrim.esm", 0x12345 });
        o->SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 200, 100, 50 });
        o->SetDye(2, DyeChannelId::kAccent, DyeChannel{ true, 1, 2, 3 });
        o->SetDye(7, DyeChannelId::kSecondary, DyeChannel{ true, 9, 8, 7 });
        lib.Activate(0);

        const auto bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        CHECK(back.Count() == 1);
        const auto* r = back.At(0);
        CHECK(r != nullptr);
        if (r) {
            CHECK(r->DyeFor(2).channels[0] == (DyeChannel{ true, 200, 100, 50 }));
            CHECK(r->DyeFor(2).channels[1].set == false);
            CHECK(r->DyeFor(2).channels[2] == (DyeChannel{ true, 1, 2, 3 }));
            CHECK(r->DyeFor(7).channels[1] == (DyeChannel{ true, 9, 8, 7 }));
            CHECK(!r->DyeFor(3).Any());
        }
    }

    {  // v21: head-part slots the load order invented survive a round trip, and
        OutfitLibrary lib;
        lib.Create("Horned");
        lib.At(0)->SetCustomHeadPart(110, StyleRefKey{ "ChooeyDintEarsEdit.esp", 0x838 });
        lib.At(0)->SetCustomHeadPart(32, StyleRefKey{ "NK_HornSlider.esp", 0x811 });

        const auto bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        CHECK(back.Count() == 1);
        const auto* r = back.At(0);
        CHECK(r != nullptr);
        if (r) {
            CHECK(r->customHeadParts.size() == 2);
            CHECK(r->CustomHeadPart(110) ==
                  (StyleRefKey{ "ChooeyDintEarsEdit.esp", 0x838 }));
            CHECK(r->CustomHeadPart(32) == (StyleRefKey{ "NK_HornSlider.esp", 0x811 }));
            // A slot this outfit says nothing about reads as empty, which is
            // the leave-it-alone answer rather than a missing entry.
            CHECK(r->CustomHeadPart(106).Empty());
        }
    }

    {  // One entry per slot. Setting the same slot twice replaces rather than
       // appends, because two entries for one slot would make the winner depend
       // on write order instead of on anything the player did.
        OutfitLibrary lib;
        lib.Create("Rehorned");
        lib.At(0)->SetCustomHeadPart(32, StyleRefKey{ "NK_HornSlider.esp", 0x811 });
        lib.At(0)->SetCustomHeadPart(32, StyleRefKey{ "NK_HornSlider.esp", 0x999 });
        CHECK(lib.At(0)->customHeadParts.size() == 1);
        CHECK(lib.At(0)->CustomHeadPart(32) ==
              (StyleRefKey{ "NK_HornSlider.esp", 0x999 }));

        OutfitLibrary untouched;
        untouched.Create("Rehorned");
        lib.At(0)->SetCustomHeadPart(32, StyleRefKey{});
        CHECK(lib.At(0)->customHeadParts.empty());
        CHECK(Encode(lib) == Encode(untouched));
    }

    {
        OutfitLibrary lib;
        CHECK(lib.Create("PreSlots") >= 0);
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 9);  // exactly v20 bytes

        OutfitLibrary back;
        CHECK(Decode(bytes, 20u, back));
        CHECK(back.Count() == 1);
        const auto* r = back.At(0);
        CHECK(r != nullptr);
        if (r) {
            CHECK(r->customHeadParts.empty());
            CHECK(!r->AnyHeadPartDye());
        }
    }

    {  // v22: a head-part dye survives a round trip, keyed by slot and part.
        OutfitLibrary lib;
        lib.Create("Dyed horns");
        const StyleRefKey acc{ "Tullius Hair 3 SMP.esp", 0x801 };
        const StyleRefKey body{ "Tullius Hair 3 SMP.esp", 0x802 };
        const StyleRefKey horn{ "ED Horns RMIntegration.esp", 0x582D };
        lib.At(0)->SetHeadPartDye(3, acc, DyeChannelId::kPrimary,
                                 DyeChannel{ true, 210, 170, 60 });
        lib.At(0)->SetHeadPartDye(3, body, DyeChannelId::kSecondary,
                                 DyeChannel{ true, 20, 110, 130 });
        lib.At(0)->SetHeadPartDye(106, horn, DyeChannelId::kPrimary,
                                 DyeChannel{ true, 15, 76, 92 });

        const auto bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        CHECK(back.Count() == 1);
        const auto* r = back.At(0);
        CHECK(r != nullptr);
        if (r) {
            CHECK(r->HeadPartDyeCount() == 3);
            CHECK(r->HeadPartDyeFor(3, acc).channels[0] ==
                  (DyeChannel{ true, 210, 170, 60 }));
            CHECK(r->HeadPartDyeFor(3, body).channels[1] ==
                  (DyeChannel{ true, 20, 110, 130 }));
            CHECK(r->HeadPartDyeFor(106, horn).channels[0] ==
                  (DyeChannel{ true, 15, 76, 92 }));
            // A part this outfit says nothing about reads as no colour.
            CHECK(!r->HeadPartDyeFor(3, horn).Any());
            CHECK(!r->HeadPartDyeFor(32, horn).Any());
        }
    }

    {  // A v21 record stops before the head-part dyes and decodes to an outfit
        OutfitLibrary lib;
        CHECK(lib.Create("PreHeadDye") >= 0);
        lib.At(0)->SetCustomHeadPart(106, StyleRefKey{ "ED Horns RMIntegration.esp", 0x582D });
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 5);  // drop the v22 count: exactly v21 bytes

        OutfitLibrary back;
        CHECK(Decode(bytes, 21u, back));
        CHECK(back.Count() == 1);
        const auto* r = back.At(0);
        CHECK(r != nullptr);
        if (r) {
            CHECK(!r->AnyHeadPartDye());
            CHECK(r->CustomHeadPart(106) ==
                  (StyleRefKey{ "ED Horns RMIntegration.esp", 0x582D }));
        }
    }

    {  // Clearing a head-part dye erases its entry, so an outfit that never
        OutfitLibrary lib;
        lib.Create("Cleared");
        const StyleRefKey horn{ "NK_HornSlider.esp", 0x81F };
        lib.At(0)->SetHeadPartDye(32, horn, DyeChannelId::kPrimary,
                                 DyeChannel{ true, 1, 2, 3 });
        lib.At(0)->ClearHeadPartDye(32, horn);

        OutfitLibrary untouched;
        untouched.Create("Cleared");
        CHECK(Encode(lib) == Encode(untouched));
    }

    {  // Canonical order on the wire. Two outfits given the same colours in a
        const StyleRefKey acc{ "H.esp", 0x801 };
        const StyleRefKey body{ "H.esp", 0x802 };
        const StyleRefKey horn{ "ED.esp", 0x582D };

        OutfitLibrary one;
        one.Create("Order");
        one.At(0)->SetHeadPartDye(3, acc, DyeChannelId::kPrimary, DyeChannel{ true, 9, 9, 9 });
        one.At(0)->SetHeadPartDye(3, body, DyeChannelId::kPrimary, DyeChannel{ true, 8, 8, 8 });
        one.At(0)->SetHeadPartDye(106, horn, DyeChannelId::kPrimary,
                                 DyeChannel{ true, 7, 7, 7 });

        OutfitLibrary other;
        other.Create("Order");
        other.At(0)->SetHeadPartDye(106, horn, DyeChannelId::kPrimary,
                                   DyeChannel{ true, 7, 7, 7 });
        other.At(0)->SetHeadPartDye(3, body, DyeChannelId::kPrimary,
                                   DyeChannel{ true, 8, 8, 8 });
        other.At(0)->SetHeadPartDye(3, acc, DyeChannelId::kPrimary,
                                   DyeChannel{ true, 9, 9, 9 });

        CHECK(Encode(one) == Encode(other));
    }

    {  // A count beyond the bound is refused before anything is reserved.
        OutfitLibrary lib;
        CHECK(lib.Create("Corrupt") >= 0);
        auto bytes = Encode(lib);
        // Overwrite the trailing count with one no allocator should be asked for.
        const std::uint32_t tooMany = 0xFFFFFFF0u;
        bytes[bytes.size() - 4] = static_cast<std::byte>(tooMany & 0xFF);
        bytes[bytes.size() - 3] = static_cast<std::byte>((tooMany >> 8) & 0xFF);
        bytes[bytes.size() - 2] = static_cast<std::byte>((tooMany >> 16) & 0xFF);
        bytes[bytes.size() - 1] = static_cast<std::byte>((tooMany >> 24) & 0xFF);

        OutfitLibrary back;
        CHECK(!Decode(bytes, kCodecVersion, back));
    }

    {  // an outfit with no dye still round trips
        OutfitLibrary lib;
        lib.Create("Plain");
        lib.At(0)->SetStyle(1, StyleRefKey{ "A.esp", 0x800 });
        const auto bytes = Encode(lib);
        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        const auto* r = back.At(0);
        CHECK(r != nullptr);
        if (r) {
            CHECK(!r->AnyDye());
        }
    }

    {  // forward tolerance: a dye entry whose slot bit is out of range is
        std::vector<std::byte> buf;
        PutLE32(buf, 1);                     // outfit count = 1
        PutLE32(buf, 1);                     // active = outfit 0
        PutLE32(buf, 4);                     // name length = 4
        buf.push_back(std::byte{ 'D' });
        buf.push_back(std::byte{ 'y' });
        buf.push_back(std::byte{ 'e' });
        buf.push_back(std::byte{ 'd' });
        buf.push_back(std::byte{ 0 });       // favorite = false
        PutLE32(buf, 0);                     // armor slot count = 0
        PutLE32(buf, 0);                     // weapon entry count = 0
        PutLE32(buf, 0);                     // empty preset name (v3)
        buf.push_back(std::byte{ 0 });       // ORefitMode::kDefault (v3)
        PutLE32(buf, 0);                     // no per-hand overrides (v4)
        buf.push_back(std::byte{ 0 });       // HairMode::kAuto (v5)
        buf.push_back(std::byte{ 0 });       // hairTint disabled (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.r (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.g (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.b (v6)
        PutLE32(buf, 0);                     // hairStyle: empty modName (v7)
        PutLE32(buf, 0);                     // hairStyle: localFormID (v7)

        PutLE32(buf, 2);                     // dye entry count = 2 (v8, v9)
        PutLE32(buf, 0xFFFFFFFFu);
        PutLE32(buf, 0);                     // garment: empty modName (v24)
        PutLE32(buf, 0);                     // garment: localFormID (v24)
        PutLE32(buf, static_cast<std::uint32_t>(kDyeChannelCount));
        for (std::size_t c = 0; c < kDyeChannelCount; ++c) {   // all channels set
            buf.push_back(std::byte{ 1 });
            buf.push_back(std::byte{ 9 });
            buf.push_back(std::byte{ 9 });
            buf.push_back(std::byte{ 9 });
            buf.push_back(std::byte{ 255 });  // strength (v13)
            buf.push_back(std::byte{ 0 });    // mode (v14)
            buf.push_back(std::byte{ 0 });    // secondSet (v14)
            buf.push_back(std::byte{ 0 });    // r2 (v14)
            buf.push_back(std::byte{ 0 });    // g2 (v14)
            buf.push_back(std::byte{ 0 });    // b2 (v14)
            buf.push_back(std::byte{ 0 });    // flake (v15)
            for (int fb = 0; fb < 2; ++fb) {  // palette then player (v15)
                buf.push_back(std::byte{ 0 });    // sheenSet
                buf.push_back(std::byte{ 0 });    // sheenR
                buf.push_back(std::byte{ 0 });    // sheenG
                buf.push_back(std::byte{ 0 });    // sheenB
                buf.push_back(std::byte{ 0 });    // glossSet
                buf.push_back(std::byte{ 128 });  // gloss
            }
            buf.push_back(std::byte{ 0 });    // blend: defer (v19)
            buf.push_back(std::byte{ 128 });  // cut: halfway (v25)
        }
        PutLE32(buf, 2);
        PutLE32(buf, 0);                     // garment: empty modName (v24)
        PutLE32(buf, 0);                     // garment: localFormID (v24)
        PutLE32(buf, static_cast<std::uint32_t>(kDyeChannelCount));
        buf.push_back(std::byte{ 1 });       // primary set
        buf.push_back(std::byte{ 200 });
        buf.push_back(std::byte{ 100 });
        buf.push_back(std::byte{ 50 });
        buf.push_back(std::byte{ 255 });     // strength (v13)
        buf.push_back(std::byte{ 0 });       // mode (v14)
        buf.push_back(std::byte{ 0 });       // secondSet (v14)
        buf.push_back(std::byte{ 0 });       // r2 (v14)
        buf.push_back(std::byte{ 0 });       // g2 (v14)
        buf.push_back(std::byte{ 0 });       // b2 (v14)
        buf.push_back(std::byte{ 0 });       // flake (v15)
        for (int fb = 0; fb < 2; ++fb) {     // palette then player (v15)
            buf.push_back(std::byte{ 0 });
            buf.push_back(std::byte{ 0 });
            buf.push_back(std::byte{ 0 });
            buf.push_back(std::byte{ 0 });
            buf.push_back(std::byte{ 0 });
            buf.push_back(std::byte{ 128 });
        }
        buf.push_back(std::byte{ 0 });       // blend: defer (v19)
        buf.push_back(std::byte{ 128 });     // cut: halfway (v25)
        for (std::size_t c = 1; c < kDyeChannelCount; ++c) {   // the rest off
            buf.push_back(std::byte{ 0 });
            buf.push_back(std::byte{ 0 });
            buf.push_back(std::byte{ 0 });
            buf.push_back(std::byte{ 0 });
            buf.push_back(std::byte{ 255 });  // strength (v13)
            buf.push_back(std::byte{ 0 });    // mode (v14)
            buf.push_back(std::byte{ 0 });    // secondSet (v14)
            buf.push_back(std::byte{ 0 });    // r2 (v14)
            buf.push_back(std::byte{ 0 });    // g2 (v14)
            buf.push_back(std::byte{ 0 });    // b2 (v14)
            buf.push_back(std::byte{ 0 });    // flake (v15)
            for (int fb = 0; fb < 2; ++fb) {  // palette then player (v15)
                buf.push_back(std::byte{ 0 });
                buf.push_back(std::byte{ 0 });
                buf.push_back(std::byte{ 0 });
                buf.push_back(std::byte{ 0 });
                buf.push_back(std::byte{ 0 });
                buf.push_back(std::byte{ 128 });
            }
            buf.push_back(std::byte{ 0 });    // blend: defer (v19)
            buf.push_back(std::byte{ 128 });  // cut: halfway (v25)
        }
        PutLE32(buf, 0);                     // weapon dye: none (v10)
        PutLE32(buf, 0);                     // custom body ID: empty (v11)
        PutLE32(buf, 0);            // eyes: empty modName (v12)
        PutLE32(buf, 0);            // eyes: localFormID (v12)
        PutLE32(buf, 0);            // brows: empty modName (v12)
        PutLE32(buf, 0);            // brows: localFormID (v12)
        PutLE32(buf, 0);            // facial hair: empty modName (v16)
        PutLE32(buf, 0);            // facial hair: localFormID (v16)
        buf.push_back(std::byte{ 0 });  // eyeTint disabled (v17)
        buf.push_back(std::byte{ 0 });  // eyeTint.r (v17)
        buf.push_back(std::byte{ 0 });  // eyeTint.g (v17)
        buf.push_back(std::byte{ 0 });  // eyeTint.b (v17)
        buf.push_back(std::byte{ 0 });  // scleraTint disabled (v18)
        buf.push_back(std::byte{ 0 });  // scleraTint.r (v18)
        buf.push_back(std::byte{ 0 });  // scleraTint.g (v18)
        buf.push_back(std::byte{ 0 });  // scleraTint.b (v18)
        buf.push_back(std::byte{ 0 });  // eyeBlend: defer (v19)
        buf.push_back(std::byte{ 0 });  // eyeTint2 disabled (v20)
        buf.push_back(std::byte{ 0 });  // eyeTint2.r (v20)
        buf.push_back(std::byte{ 0 });  // eyeTint2.g (v20)
        buf.push_back(std::byte{ 0 });  // eyeTint2.b (v20)
        buf.push_back(std::byte{ 0 });  // invented head-part slots: none (v21)
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });  // head-part dyes: none (v22)
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });
        buf.push_back(std::byte{ 0 });  // push-up: none (v23)

        OutfitLibrary back;
        CHECK(Decode(buf, kCodecVersion, back));  // aligned: the trailing-garbage
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->DyeFor(2).channels[0] == (DyeChannel{ true, 200, 100, 50 }));
            CHECK(o->AnyDye());              // the valid entry landed
        }
    }

    {  // a dye count larger than the slot space is refused outright - a
       // same-version writer can never emit more than kBitCount entries, so
       // a bigger count is corruption, not data.
        std::vector<std::byte> buf;
        PutLE32(buf, 1);                     // outfit count = 1
        PutLE32(buf, 0);                     // no active outfit
        PutLE32(buf, 1);                     // name length = 1
        buf.push_back(std::byte{ 'X' });
        buf.push_back(std::byte{ 0 });       // favorite = false
        PutLE32(buf, 0);                     // armor slot count = 0
        PutLE32(buf, 0);                     // weapon entry count = 0
        PutLE32(buf, 0);                     // empty preset name (v3)
        buf.push_back(std::byte{ 0 });       // ORefitMode::kDefault (v3)
        PutLE32(buf, 0);                     // no per-hand overrides (v4)
        buf.push_back(std::byte{ 0 });       // HairMode::kAuto (v5)
        buf.push_back(std::byte{ 0 });       // hairTint disabled (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.r (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.g (v6)
        buf.push_back(std::byte{ 0 });       // hairTint.b (v6)
        PutLE32(buf, 0);                     // hairStyle: empty modName (v7)
        PutLE32(buf, 0);                     // hairStyle: localFormID (v7)
        PutLE32(buf, kBitCount + 1);         // dye count = 33: refuse

        OutfitLibrary back;
        CHECK(!Decode(buf, kCodecVersion, back));
    }

    {  // truncation inside a dye entry, mid-channel, fails cleanly. The
        OutfitLibrary lib;
        lib.Create("Dyed");
        auto* o = lib.At(0);
        CHECK(o != nullptr);
        if (o) {
            o->SetDye(2, DyeChannelId::kPrimary, DyeChannel{ true, 200, 100, 50 });
        }
        auto bytes = Encode(lib);
        bytes.resize(bytes.size() - 53);

        OutfitLibrary back;
        CHECK(!Decode(bytes, kCodecVersion, back));
    }

    {  // Drop-path alignment at v6. A two-entry v6 stream whose first entry's
        OutfitLibrary goodB;
        CHECK(goodB.Create("Bravo") == 0);
        if (auto* o = goodB.At(0)) {
            o->SetHide(kBitFeet);
        }
        const auto innerB = Encode(goodB);

        std::vector<std::byte> corruptInner;
        PutLE32(corruptInner, static_cast<std::uint32_t>(kMaxOutfits) + 1);
        PutLE32(corruptInner, 0);

        std::vector<std::byte> buf;
        PutLE32(buf, 2);  // outer entry count

        PutStrV1(buf, "Broken.esp");
        PutLE32(buf, 0x222);
        PutLE32(buf, static_cast<std::uint32_t>(corruptInner.size()));
        buf.insert(buf.end(), corruptInner.begin(), corruptInner.end());
        PutLE32(buf, 1);                        // obodyBaselineCaptured
        PutStrV1(buf, "Dropped Preset");        // obodyBaseline
        PutLE32(buf, 1);                        // hairBaselineCaptured
        PutStrV1(buf, "Dropped.esp");           // hairBaselineMod
        PutLE32(buf, 0x0BADu);                  // hairBaselineLocalID

        PutStrV1(buf, "Skyrim.esm");
        PutLE32(buf, 0x333);
        PutLE32(buf, static_cast<std::uint32_t>(innerB.size()));
        buf.insert(buf.end(), innerB.begin(), innerB.end());
        PutLE32(buf, 1);                        // obodyBaselineCaptured
        PutStrV1(buf, "Preset C");              // obodyBaseline
        PutLE32(buf, 1);                        // hairBaselineCaptured
        PutStrV1(buf, "Hair.esp");              // hairBaselineMod
        PutLE32(buf, 0xBEEFu);                  // hairBaselineLocalID

        NpcAssignmentMap out;
        CHECK(DecodeNpcAssignments(buf, kNpcRecordVersion, out));
        CHECK(out.size() == 1);
        CHECK(out.find(NpcKey{ "Broken.esp", 0x222 }) == out.end());

        const auto it = out.find(NpcKey{ "Skyrim.esm", 0x333 });
        CHECK(it != out.end());
        if (it != out.end()) {
            CHECK(it->second.library.Count() == 1);
            const auto* o = it->second.library.At(0);
            CHECK(o != nullptr);
            if (o) {
                CHECK(o->name == "Bravo");
            }
            CHECK(it->second.obodyBaseline == "Preset C");
            CHECK(it->second.hairBaselineCaptured);
            CHECK(it->second.hairBaselineMod == "Hair.esp");
            CHECK(it->second.hairBaselineLocalID == 0xBEEFu);
        }
    }

    {  // 'HCOL' round trip: the player's captured hair colour baseline
        const auto bytes = EncodeHairBaseline("Skyrim.esm", 0x0EB60Fu);

        std::string   modName;
        std::uint32_t localFormID = 0;
        CHECK(DecodeHairBaseline(bytes, modName, localFormID));
        CHECK(modName == "Skyrim.esm");
        CHECK(localFormID == 0x0EB60Fu);
    }

    {  // Truncated bytes must be refused, not half-applied. Cutting the
       // trailing form ID off leaves a coherent string but no ID; cutting
       // into the string body itself must fail the Reader's own Need() guard.
        const auto full = EncodeHairBaseline("Skyrim.esm", 0x0EB60Fu);

        auto missingID = full;
        missingID.resize(missingID.size() - 4);  // drop the trailing U32 whole
        std::string   modName;
        std::uint32_t localFormID = 0;
        CHECK(!DecodeHairBaseline(missingID, modName, localFormID));

        auto missingIDByte = full;
        missingIDByte.resize(missingIDByte.size() - 1);  // one byte short of the ID
        CHECK(!DecodeHairBaseline(missingIDByte, modName, localFormID));

        auto truncatedString = full;
        truncatedString.resize(6);  // length prefix claims 10 bytes, only 2 follow
        CHECK(!DecodeHairBaseline(truncatedString, modName, localFormID));

        CHECK(!DecodeHairBaseline({}, modName, localFormID));  // empty input
    }

    {  // Trailing garbage after an otherwise well-formed pair is refused too,
        auto bytes = EncodeHairBaseline("Skyrim.esm", 0x0EB60Fu);
        bytes.push_back(std::byte{ 0xFF });
        std::string   modName;
        std::uint32_t localFormID = 0;
        CHECK(!DecodeHairBaseline(bytes, modName, localFormID));
    }

    {  // An empty mod name decodes to "not captured" even though the bytes
        const auto bytes = EncodeHairBaseline("", 0x1234u);
        std::string   modName;
        std::uint32_t localFormID = 0;
        CHECK(!DecodeHairBaseline(bytes, modName, localFormID));
    }

    {  // 'HPBS' round trip: the player's captured pre-Fitting-Room head parts,
        const std::vector<HeadPartBaselineRow> rows{
            { 0u, "Skyrim.esm", 0x0EB60Fu },      // hair
            { 2u, "Skyrim.esm", 0x0D2004u },      // eyes
            { 110u, "Chooey.esp", 0x000801u },    // a slot this load order invented
        };
        const auto bytes = EncodeHeadPartBaseline(rows);

        std::vector<HeadPartBaselineRow> out;
        CHECK(DecodeHeadPartBaseline(bytes, out));
        CHECK(out == rows);
    }

    {  // No captures at all is a legal record rather than a malformed one: a
        const auto bytes = EncodeHeadPartBaseline({});
        std::vector<HeadPartBaselineRow> out{ { 7u, "Stale.esp", 1u } };
        CHECK(DecodeHeadPartBaseline(bytes, out));
        CHECK(out.empty());
    }

    {  // Truncation, trailing garbage and an empty plugin name are all refused
       // Whole. Half-adopting a baseline is how a character ends up with
       // someone else's face in one slot and their own in the next.
        const std::vector<HeadPartBaselineRow> rows{ { 0u, "Skyrim.esm", 0x0EB60Fu },
                                                     { 2u, "Skyrim.esm", 0x0D2004u } };
        const auto full = EncodeHeadPartBaseline(rows);

        std::vector<HeadPartBaselineRow> out;
        auto missingID = full;
        missingID.resize(missingID.size() - 4);  // drop the last row's form id
        CHECK(!DecodeHeadPartBaseline(missingID, out));

        auto cutMidString = full;
        cutMidString.resize(10);  // into the first row's plugin name
        CHECK(!DecodeHeadPartBaseline(cutMidString, out));

        auto trailing = full;
        trailing.push_back(std::byte{ 0xFF });
        CHECK(!DecodeHeadPartBaseline(trailing, out));

        CHECK(!DecodeHeadPartBaseline({}, out));  // not even a count

        const auto emptyName = EncodeHeadPartBaseline({ { 0u, "", 0x1234u } });
        CHECK(!DecodeHeadPartBaseline(emptyName, out));
    }

    {  // The "nothing" row: an empty plugin name with a zero form id means the
        const std::vector<HeadPartBaselineRow> rows{
            { 106u, "", 0u },                     // horns: they had none
            { 110u, "Chooey.esp", 0x000801u },    // ears: they had this one
        };
        const auto bytes = EncodeHeadPartBaseline(rows);
        std::vector<HeadPartBaselineRow> out;
        CHECK(DecodeHeadPartBaseline(bytes, out));
        CHECK(out == rows);
    }

    {  // A count past the cap is refused before a single row is read, so a
       // corrupt record cannot make the decoder reserve or walk an absurd
       // list. Same guard kMaxCustomHeadParts gives the outfit codec.
        std::vector<std::byte> bytes;
        const std::uint32_t    absurd = kMaxHeadPartBaselineRows + 1u;
        for (int i = 0; i < 4; ++i) {
            bytes.push_back(static_cast<std::byte>((absurd >> (i * 8)) & 0xFFu));
        }
        std::vector<HeadPartBaselineRow> out;
        CHECK(!DecodeHeadPartBaseline(bytes, out));
    }

    {
        {  // Both values round-trip, and false is a real answer rather than an
           // absent record: "this look says male" and "we were never told" are
           // different states and only the second may leave the base alone.
            bool female = true;
            CHECK(DecodeCharacterSex(EncodeCharacterSex(false), female));
            CHECK(!female);
            CHECK(DecodeCharacterSex(EncodeCharacterSex(true), female));
            CHECK(female);
        }
        {  // Empty and over-long are both refused, and a_female is untouched:
           // guessing here puts a character in the wrong body.
            bool female = true;
            CHECK(!DecodeCharacterSex(std::span<const std::byte>{}, female));
            CHECK(female);
            auto bytes = EncodeCharacterSex(false);
            bytes.push_back(std::byte{ 0x00 });
            CHECK(!DecodeCharacterSex(bytes, female));
            CHECK(female);
        }

        // ---- 'FSLD', the face sliders the engine drops on load ---------------
        {  // Round trip, bit exact. A slider the engine never set is FLT_MAX
           // and a preset it never set is -1, and both are real values that
           // have to come back as they went in.
            FaceSliders in{};
            for (std::size_t i = 0; i < in.morphs.size(); ++i) {
                in.morphs[i] = 0.1f * static_cast<float>(i) - 0.7f;
            }
            in.morphs[18] = kFaceSliderUnset;
            in.parts      = { 0, -1, 3, 7 };
            FaceSliders out{};
            CHECK(DecodeFaceSliders(EncodeFaceSliders(in), out));
            CHECK(out.morphs == in.morphs);
            CHECK(out.parts == in.parts);
            CHECK(FaceSlidersAnySet(out));
        }
        {  // A block the engine left blank is not worth a record, and that is
           // the state every load hands us.
            FaceSliders blank{};
            blank.morphs.fill(kFaceSliderUnset);
            blank.parts.fill(-1);
            CHECK(!FaceSlidersAnySet(blank));
            blank.parts[2] = 0;
            CHECK(FaceSlidersAnySet(blank));
            blank.parts[2]  = -1;
            blank.morphs[5] = 0.0f;
            CHECK(FaceSlidersAnySet(blank));
        }
        {  // Empty, truncated and over-long are all refused with a_out left
           // alone: half a face is worse than the blank one.
            FaceSliders in{};
            in.morphs.fill(0.25f);
            in.parts.fill(1);
            FaceSliders out{};
            out.morphs.fill(9.0f);
            CHECK(!DecodeFaceSliders(std::span<const std::byte>{}, out));
            auto bytes = EncodeFaceSliders(in);
            auto shortBytes = bytes;
            shortBytes.pop_back();
            CHECK(!DecodeFaceSliders(shortBytes, out));
            bytes.push_back(std::byte{ 0x00 });
            CHECK(!DecodeFaceSliders(bytes, out));
            CHECK(out.morphs[0] == 9.0f);
        }
        {  // A count that is not the engine's is a different layout, refused.
            FaceSliders in{};
            auto bytes = EncodeFaceSliders(in);
            bytes[0] = std::byte{ 18 };
            FaceSliders out{};
            CHECK(!DecodeFaceSliders(bytes, out));
        }

        // ---- 'FTNT', the export a look's baked face lives in ---------------
        {  // Round trip, including the space and the FR_ prefix a real jslot
            std::string jslot;
            CHECK(DecodeLookFaceTint(EncodeLookFaceTint("FR_Umbrael 17"), jslot));
            CHECK(jslot == "FR_Umbrael 17");
        }
        {  // Empty is refused rather than round-tripped, and that is the whole
            std::string jslot = "untouched";
            CHECK(!DecodeLookFaceTint(EncodeLookFaceTint(""), jslot));
        }
        {  // Truncated and over-long are both refused. a_jslot is not trusted
            std::string jslot;
            CHECK(!DecodeLookFaceTint(std::span<const std::byte>{}, jslot));
            auto bytes = EncodeLookFaceTint("FR_Nord 3");
            bytes.push_back(std::byte{ 0x00 });
            CHECK(!DecodeLookFaceTint(bytes, jslot));
        }

        // ---- 'SKTN', the held skin tone -----------------------------------
        {  // Round trip, including the strength quantised to a byte.
            std::uint8_t r = 0, g = 0, b = 0;
            float        s = 0.0f;
            CHECK(DecodeSkinToneHold(EncodeSkinToneHold(0, 63, 97, 0.655f), r, g, b, s));
            CHECK(r == 0 && g == 63 && b == 97);
            CHECK(s > 0.65f && s < 0.66f);  // 167/255, the byte it survives as
        }
        {  // The ends hold exactly, because 0 and 1 are the two a user actually
           // sets and a rounding slip at either would be visible on the body.
            std::uint8_t r = 0, g = 0, b = 0;
            float        s = -1.0f;
            CHECK(DecodeSkinToneHold(EncodeSkinToneHold(255, 255, 255, 1.0f), r, g, b, s));
            CHECK(s == 1.0f);
            CHECK(DecodeSkinToneHold(EncodeSkinToneHold(0, 0, 0, 0.0f), r, g, b, s));
            CHECK(s == 0.0f);
        }
        {  // Out-of-range strength is clamped at write time, so a record can
           // never be written in a shape its own decoder would have to guess
           // about. Same discipline PutStr follows for over-long fields.
            std::uint8_t r = 0, g = 0, b = 0;
            float        s = 0.0f;
            CHECK(DecodeSkinToneHold(EncodeSkinToneHold(1, 2, 3, 9.0f), r, g, b, s));
            CHECK(s == 1.0f);
            CHECK(DecodeSkinToneHold(EncodeSkinToneHold(1, 2, 3, -9.0f), r, g, b, s));
            CHECK(s == 0.0f);
        }
        {  // Truncated and over-long records are both refused, and the outputs
           // are left alone: a half-read tone is a body wearing a colour nobody
           // chose.
            auto bytes = EncodeSkinToneHold(10, 20, 30, 0.5f);
            bytes.pop_back();
            std::uint8_t r = 111, g = 111, b = 111;
            float        s = 0.25f;
            CHECK(!DecodeSkinToneHold(bytes, r, g, b, s));
            CHECK(r == 111 && g == 111 && b == 111 && s == 0.25f);

            auto extra = EncodeSkinToneHold(10, 20, 30, 0.5f);
            extra.push_back(std::byte{ 0x01 });
            CHECK(!DecodeSkinToneHold(extra, r, g, b, s));
            CHECK(r == 111 && s == 0.25f);
        }

        // ---- 'OVLB', the player's overlay art -----------------------------
        {  // The same blob reasoning as rulesJson below, and the same trap.
            const std::string json(1500, 'j');
            std::string       back;
            CHECK(DecodeOverlayBaseline(EncodeOverlayBaseline(json), back));
            CHECK(back == json);
            CHECK(back.size() == 1500);
        }
        {  // Empty decodes successfully and is not the same as an absent
            std::string back = "not touched yet";
            CHECK(DecodeOverlayBaseline(EncodeOverlayBaseline(std::string{}), back));
            CHECK(back.empty());
        }
        {  // Truncated bytes are refused, and a_out is left alone. Half a
           // record is worse than none: none is a state the load path already
           // handles, half is a character wearing part of somebody's art.
            auto bytes = EncodeOverlayBaseline("{\"overlays\":{}}");
            CHECK(bytes.size() > 4);
            bytes.resize(bytes.size() - 3);
            std::string back = "untouched";
            CHECK(!DecodeOverlayBaseline(bytes, back));
            CHECK(back == "untouched");
        }
        {  // Trailing garbage is refused for the same reason: a record that
           // decodes "successfully" while ignoring bytes it did not understand
           // is how a future version silently loses half its content.
            auto bytes = EncodeOverlayBaseline("{}");
            bytes.push_back(std::byte{ 0x7F });
            std::string back = "untouched";
            CHECK(!DecodeOverlayBaseline(bytes, back));
            CHECK(back == "untouched");
        }

        RuleRecordFields fields;
        fields.rulesJson         = std::string(800, 'x');  // > kMaxStringLen (512)
        fields.engineEnabled     = false;
        fields.pinned            = true;
        fields.pinnedName        = "Fancy Dress";
        fields.lastAppliedRuleId = "r-7f3a";
        fields.disabledPackIds   = { "pack-a", "pack-b", "pack-c" };

        const auto       bytes = EncodeRuleState(fields);
        RuleRecordFields back;
        CHECK(DecodeRuleState(bytes, back));
        CHECK(back == fields);
        CHECK(back.rulesJson.size() == 800);
    }

    {  // Defaults (no pin, engine on, empty rules) round-trip too - the shape
       // a save with an explicit but otherwise-empty 'RULE' record carries,
       // distinct from having no record at all.
        RuleRecordFields fields;  // all defaults
        RuleRecordFields back;
        CHECK(DecodeRuleState(EncodeRuleState(fields), back));
        CHECK(back == fields);
        CHECK(!back.pinned);
        CHECK(back.pinnedName.empty());
    }

    {  // A >512-char pinnedName. PutStr clamps at write time, so a
        RuleRecordFields fields;
        fields.rulesJson  = "{\"version\":1,\"rules\":[]}";
        fields.pinned     = true;
        fields.pinnedName = std::string(600, 'p');  // > kMaxStringLen (512)

        const auto       bytes = EncodeRuleState(fields);
        RuleRecordFields back;
        CHECK(DecodeRuleState(bytes, back));
        CHECK(back.pinned);
        CHECK(back.pinnedName.size() == 512);  // clamped, not lost
    }

    {  // The idCount > 4096 guard is the only hard allocation limit
        std::vector<std::byte> buf;
        detail::PutBlob(buf, "{\"version\":1,\"rules\":[]}");  // rulesJson
        detail::PutU8(buf, 1);              // engineEnabled = true
        detail::PutU8(buf, 0);              // pinned = false
        detail::PutStr(buf, "");            // pinnedName
        detail::PutStr(buf, "");            // lastAppliedRuleId
        detail::PutU32(buf, 0xFFFFFFFFu);   // idCount: absurd

        RuleRecordFields out;
        CHECK(!DecodeRuleState(buf, out));
    }

    {  // A 'RULE' record that fails to decode (empty, garbage, or a length
        RuleRecordFields seed;
        seed.pinned     = true;
        seed.pinnedName = "should not survive a failed decode";

        RuleRecordFields empty = seed;
        CHECK(!DecodeRuleState(std::vector<std::byte>{}, empty));
        CHECK(empty.pinned);
        CHECK(empty.pinnedName == "should not survive a failed decode");

        RuleRecordFields garbage = seed;
        const std::vector<std::byte> junk{ std::byte{ 0xFF }, std::byte{ 0xFF },
                                           std::byte{ 0xFF } };
        CHECK(!DecodeRuleState(junk, garbage));
        CHECK(garbage.pinned);
        CHECK(garbage.pinnedName == "should not survive a failed decode");

        RuleRecordFields       truncated = seed;
        std::vector<std::byte> claimTooLong;
        detail::PutU32(claimTooLong, 10000u);   // rulesJson claims 10000 bytes
        claimTooLong.push_back(std::byte{ '{' });  // only one byte actually follows
        CHECK(!DecodeRuleState(claimTooLong, truncated));
        CHECK(truncated.pinned);
        CHECK(truncated.pinnedName == "should not survive a failed decode");
    }

    {  // Trailing garbage after an otherwise well-formed record is refused,
       // same discipline as Decode/DecodeNpcAssignments/DecodeHairBaseline.
        RuleRecordFields fields;
        fields.rulesJson = "{\"version\":1,\"rules\":[]}";
        auto bytes       = EncodeRuleState(fields);
        bytes.push_back(std::byte{ 0x00 });
        RuleRecordFields back;
        CHECK(!DecodeRuleState(bytes, back));
    }

    {  // ---- 'DFLK' / 'DFBD': this save's character defaults -----------------
        using OS::DecodeDefaultBodies;
        using OS::DecodeDefaultLooks;
        using OS::DefaultBodyRecord;
        using OS::DefaultLookRecord;
        using OS::EncodeDefaultBodies;
        using OS::EncodeDefaultLooks;

        constexpr std::uint32_t kDflkV2 = OS::kDefaultLookVersion;

        std::vector<DefaultLookRecord> emptyLooks;
        CHECK(DecodeDefaultLooks(EncodeDefaultLooks({}), kDflkV2, emptyLooks));
        CHECK(emptyLooks.empty());

        CHECK(OS::kDefaultLookVersion == 4u);

        DefaultLookRecord a;
        a.modAndId = "Skyrim.esm|000007";
        a.hairMod  = "ApachiiSkyHair.esm";
        a.hairId   = 0x0012C4;
        a.eyesMod  = "TheEyesOfBeauty.esp";
        a.eyesId   = 0x00081F;
        DefaultLookRecord b;
        b.modAndId = "Skyrim.esm|013478";  // a follower, who is per-save too now
        b.browsMod = "Skyrim.esm";
        b.browsId  = 0x0511BC;

        a.facialMod = "Beards.esp";
        a.facialId  = 0x000A21;

        a.hairTintSet = true;
        a.hairTintR   = 0x8A;
        a.hairTintG   = 0x2B;
        a.hairTintB   = 0x0E;

        a.customHeadParts.push_back({ 106u, "ED Horns RMIntegration.esp", 0x000D41u });
        a.customHeadParts.push_back({ 110u, "ChooeyDintEarsEdit.esp", 0x0007A2u });

        std::vector<DefaultLookRecord> looksBack;
        CHECK(DecodeDefaultLooks(EncodeDefaultLooks({ a, b }), kDflkV2, looksBack));
        CHECK(looksBack.size() == 2);
        CHECK(looksBack[0] == a);
        CHECK(looksBack[1] == b);

        {
            std::vector<std::byte> v1;
            OS::detail::PutU32(v1, 1u);  // one row
            OS::detail::PutStr(v1, "Skyrim.esm|000007");
            OS::detail::PutStr(v1, "ApachiiSkyHair.esm");
            OS::detail::PutU32(v1, 0x0012C4u);
            OS::detail::PutStr(v1, "TheEyesOfBeauty.esp");
            OS::detail::PutU32(v1, 0x00081Fu);
            OS::detail::PutStr(v1, "");
            OS::detail::PutU32(v1, 0u);

            std::vector<DefaultLookRecord> old;
            CHECK(DecodeDefaultLooks(v1, 1u, old));
            CHECK(old.size() == 1);
            CHECK(old[0].hairMod == "ApachiiSkyHair.esm");
            CHECK(old[0].eyesId == 0x00081Fu);
            CHECK(old[0].facialMod.empty());  // a v1 save names no facial hair
            CHECK(old[0].facialId == 0u);
            std::vector<DefaultLookRecord> mis;
            CHECK(!DecodeDefaultLooks(v1, kDflkV2, mis));
        }

        {
            std::vector<std::byte> v2;
            OS::detail::PutU32(v2, 1u);  // one row
            OS::detail::PutStr(v2, "Skyrim.esm|000007");
            OS::detail::PutStr(v2, "ApachiiSkyHair.esm");
            OS::detail::PutU32(v2, 0x0012C4u);
            OS::detail::PutStr(v2, "TheEyesOfBeauty.esp");
            OS::detail::PutU32(v2, 0x00081Fu);
            OS::detail::PutStr(v2, "");
            OS::detail::PutU32(v2, 0u);
            OS::detail::PutStr(v2, "Beards.esp");
            OS::detail::PutU32(v2, 0x000A21u);

            std::vector<DefaultLookRecord> old;
            CHECK(DecodeDefaultLooks(v2, 2u, old));
            CHECK(old.size() == 1);
            CHECK(old[0].facialMod == "Beards.esp");
            CHECK(!old[0].hairTintSet);
            CHECK(old[0].hairTintR == 0u);
            std::vector<DefaultLookRecord> mis2;
            CHECK(!DecodeDefaultLooks(v2, kDflkV2, mis2));
        }

        {
            std::vector<std::byte> v3;
            OS::detail::PutU32(v3, 1u);  // one row
            OS::detail::PutStr(v3, "Skyrim.esm|000007");
            OS::detail::PutStr(v3, "ApachiiSkyHair.esm");
            OS::detail::PutU32(v3, 0x0012C4u);
            OS::detail::PutStr(v3, "");
            OS::detail::PutU32(v3, 0u);
            OS::detail::PutStr(v3, "");
            OS::detail::PutU32(v3, 0u);
            OS::detail::PutStr(v3, "");
            OS::detail::PutU32(v3, 0u);
            OS::detail::PutU8(v3, 1u);     // a colour is set
            OS::detail::PutU8(v3, 0x8Au);
            OS::detail::PutU8(v3, 0x2Bu);
            OS::detail::PutU8(v3, 0x0Eu);

            std::vector<DefaultLookRecord> old;
            CHECK(DecodeDefaultLooks(v3, 3u, old));
            CHECK(old.size() == 1);
            CHECK(old[0].hairTintSet);
            CHECK(old[0].hairTintR == 0x8Au);
            CHECK(old[0].customHeadParts.empty());
            std::vector<DefaultLookRecord> mis3;
            CHECK(!DecodeDefaultLooks(v3, kDflkV2, mis3));
        }

        {
            std::vector<std::byte> huge;
            OS::detail::PutU32(huge, 1u);
            OS::detail::PutStr(huge, "Skyrim.esm|000007");
            OS::detail::PutStr(huge, "");
            OS::detail::PutU32(huge, 0u);
            OS::detail::PutStr(huge, "");
            OS::detail::PutU32(huge, 0u);
            OS::detail::PutStr(huge, "");
            OS::detail::PutU32(huge, 0u);
            OS::detail::PutStr(huge, "");
            OS::detail::PutU32(huge, 0u);
            OS::detail::PutU8(huge, 0u);
            OS::detail::PutU8(huge, 0u);
            OS::detail::PutU8(huge, 0u);
            OS::detail::PutU8(huge, 0u);
            OS::detail::PutU32(huge, 0xFFFFFFFFu);  // slots
            std::vector<DefaultLookRecord> never;
            CHECK(!DecodeDefaultLooks(huge, kDflkV2, never));
        }

        {
            DefaultLookRecord none;
            none.modAndId = "Skyrim.esm|00001A";
            none.hairMod  = "ApachiiSkyHair.esm";
            none.hairId   = 0x0012C4u;
            std::vector<DefaultLookRecord> noneBack;
            CHECK(DecodeDefaultLooks(EncodeDefaultLooks({ none }), kDflkV2, noneBack));
            CHECK(noneBack.size() == 1);
            CHECK(noneBack[0].customHeadParts.empty());
            CHECK(noneBack[0] == none);
        }

        {
            DefaultLookRecord black;
            black.modAndId    = "Skyrim.esm|000019";
            black.hairTintSet = true;
            black.hairTintR   = 0u;
            black.hairTintG   = 0u;
            black.hairTintB   = 0u;
            std::vector<DefaultLookRecord> blackBack;
            CHECK(DecodeDefaultLooks(EncodeDefaultLooks({ black }), kDflkV2, blackBack));
            CHECK(blackBack.size() == 1);
            CHECK(blackBack[0] == black);
            CHECK(blackBack[0].hairTintSet);
        }

        // An unknown version is refused outright rather than guessed at.
        {
            std::vector<DefaultLookRecord> future;
            CHECK(!DecodeDefaultLooks(EncodeDefaultLooks({ a }), 99u, future));
        }

        auto looksBytes = EncodeDefaultLooks({ a });
        looksBytes.pop_back();
        std::vector<DefaultLookRecord> broken;
        CHECK(!DecodeDefaultLooks(looksBytes, kDflkV2, broken));
        auto looksTrail = EncodeDefaultLooks({ a });
        looksTrail.push_back(std::byte{ 0x00 });
        CHECK(!DecodeDefaultLooks(looksTrail, kDflkV2, broken));

        DefaultBodyRecord ib;
        ib.modAndId  = "Skyrim.esm|000007";
        ib.installed = "CBBE Curvy";
        DefaultBodyRecord cb;
        cb.modAndId = "Skyrim.esm|013478";
        cb.customId = "bs-0f3a91";

        std::vector<DefaultBodyRecord> bodiesBack;
        CHECK(DecodeDefaultBodies(EncodeDefaultBodies({ ib, cb }), bodiesBack));
        CHECK(bodiesBack.size() == 2);
        CHECK(bodiesBack[0] == ib);
        CHECK(bodiesBack[1] == cb);

        auto bodyBytes = EncodeDefaultBodies({ ib });
        bodyBytes.push_back(std::byte{ 0x7F });
        std::vector<DefaultBodyRecord> bodyBroken;
        CHECK(!DecodeDefaultBodies(bodyBytes, bodyBroken));

        // An absurd count is refused before any reserve. Without this a corrupt
        // four bytes asks for a four-billion-entry vector.
        std::vector<std::byte> huge;
        for (int i = 0; i < 4; ++i) {
            huge.push_back(std::byte{ 0xFF });
        }
        std::vector<DefaultLookRecord> never;
        CHECK(!DecodeDefaultLooks(huge, kDflkV2, never));
        std::vector<DefaultBodyRecord> neverB;
        CHECK(!DecodeDefaultBodies(huge, neverB));
    }

    {
        OutfitLibrary lib;
        lib.Create("Bodice");
        lib.Activate(0);
        if (auto* made = lib.At(0)) {
            made->pushUp = PushUpMode::kFull;
        }
        auto bytes = Encode(lib);

        OutfitLibrary back;
        CHECK(Decode(bytes, kCodecVersion, back));
        const auto* o = back.At(0);
        CHECK(o != nullptr);
        if (o) {
            CHECK(o->pushUp == PushUpMode::kFull);
        }

        auto v22 = bytes;
        v22.resize(v22.size() - 1);
        OutfitLibrary older;
        CHECK(Decode(v22, 22u, older));
        const auto* p = older.At(0);
        CHECK(p != nullptr);
        if (p) {
            CHECK(p->name == "Bodice");
            CHECK(p->pushUp == PushUpMode::kNone);
        }

        auto bad  = bytes;
        bad.back() = std::byte{ 200 };
        OutfitLibrary tolerated;
        CHECK(Decode(bad, kCodecVersion, tolerated));
        const auto* q = tolerated.At(0);
        CHECK(q != nullptr);
        if (q) {
            CHECK(q->pushUp == PushUpMode::kNone);
        }
    }

    if (g_failures == 0) {
        std::printf("PersistenceTests: all passed\n");
        return 0;
    }
    std::printf("PersistenceTests: %d failure(s)\n", g_failures);
    return 1;
}
