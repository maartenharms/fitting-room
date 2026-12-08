#include "../src/PersistenceCodec.h"
#include "../src/PreviewGrid.h"
#include "../src/SkinCardScene.h"
#include "../src/SkinImport.h"
#include "../src/SkinPlan.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#define CHECK(x)                                                              \
    do {                                                                      \
        if (!(x)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x);          \
            std::exit(1);                                                     \
        }                                                                     \
    } while (0)

int main() {
    using namespace OS::SkinPlan;

    {  // A file name is the last segment, lower-cased, whichever slash.
        CHECK(FileName("data\\textures\\actors\\character\\female\\FemaleBody_1.dds") ==
              "femalebody_1.dds");
        CHECK(FileName("Textures/!UBE/Body/femalebody_1_d.dds") == "femalebody_1_d.dds");
        CHECK(FileName("femalehands_1_msn.dds") == "femalehands_1_msn.dds");
        CHECK(FileName("").empty());
    }
    {  // The pack is the first folder under the skins root, and only that.
        CHECK(PackIdOf("FittingRoom\\skins\\Fair Skin\\femalebody_1.dds") == "Fair Skin");
        CHECK(PackIdOf("fittingroom\\SKINS\\Bijin\\female\\femalebody_1_msn.dds") == "Bijin");
        // Loose at the root: no pack.
        CHECK(PackIdOf("FittingRoom\\skins\\femalebody_1.dds").empty());
        // Somewhere else entirely: no pack.
        CHECK(PackIdOf("actors\\character\\female\\femalebody_1.dds").empty());
        CHECK(PackIdOf("").empty());
    }
    {
        std::vector<Pack> packs;
        CHECK(AddFile(packs, "FittingRoom\\skins\\Fair\\femalebody_1.dds") == "Fair");
        CHECK(AddFile(packs, "FittingRoom\\skins\\Fair\\sub\\FemaleBody_1_msn.dds") == "Fair");
        CHECK(AddFile(packs, "FittingRoom\\skins\\Fair\\readme.txt").empty());
        CHECK(AddFile(packs, "FittingRoom\\skins\\Bijin\\femalebody_1.dds") == "Bijin");
        CHECK(AddFile(packs, "FittingRoom\\skins\\Fair\\other\\femalebody_1.dds") == "Fair");
        CHECK(packs.size() == 2);
        CHECK(packs[0].id == "Fair");
        CHECK(packs[0].Count() == 2);
        CHECK(packs[0].files.at("femalebody_1.dds") == "FittingRoom\\skins\\Fair\\femalebody_1.dds");
        CHECK(packs[0].files.at("femalebody_1_msn.dds") ==
              "FittingRoom\\skins\\Fair\\sub\\FemaleBody_1_msn.dds");
        CHECK(packs[1].id == "Bijin");
        CHECK(packs[1].Count() == 1);
    }
    {  // The match is by file name and nothing else. A 3BA body slot reading
        // the vanilla path, a UBE slot reading UBE's own name, and a slot that
        // already wears another pack all resolve by their last segment.
        Pack pack{ "Fair",
                   { { "femalebody_1.dds", "FittingRoom\\skins\\Fair\\femalebody_1.dds" },
                     { "femalebody_1_msn.dds", "FittingRoom\\skins\\Fair\\femalebody_1_msn.dds" },
                     { "femalebody_1_d.dds", "FittingRoom\\skins\\Fair\\ube\\femalebody_1_d.dds" } } };
        CHECK(Match(pack, "data\\textures\\actors\\character\\female\\femalebody_1.dds") ==
              "FittingRoom\\skins\\Fair\\femalebody_1.dds");
        CHECK(Match(pack, "Textures\\!UBE\\Body\\femalebody_1_d.dds") ==
              "FittingRoom\\skins\\Fair\\ube\\femalebody_1_d.dds");
        CHECK(Match(pack, "FittingRoom\\skins\\Bijin\\femalebody_1_msn.dds") ==
              "FittingRoom\\skins\\Fair\\femalebody_1_msn.dds");
        CHECK(Match(pack, "textures\\actors\\character\\female\\femalebody_etc_v2_1.dds").empty());
        CHECK(Match(pack, "").empty());
        CHECK(Match(pack, "textures\\actors\\character\\female\\femalehands_1.dds").empty());
    }
    {  // A skin is colour, normal, subsurface and specular; nothing else is a pack's to touch
        CHECK(IsSkinSlot(0) && IsSkinSlot(1) && IsSkinSlot(2) && IsSkinSlot(7));
        CHECK(!IsSkinSlot(3) && !IsSkinSlot(4) && !IsSkinSlot(5) && !IsSkinSlot(6));
        // What one of our files stands in for, under textures\, to put back a slot a pack no longer covers
        CHECK(MirroredOriginal("FittingRoom\\skins\\UBE Natsuko v3\\!UBE\\Head\\femaleHead_rfaos.dds") ==
              "textures\\!UBE\\Head\\femaleHead_rfaos.dds");
        CHECK(MirroredOriginal("fittingroom\\SKINS\\Fair\\actors\\character\\female\\femalehead.dds") ==
              "textures\\actors\\character\\female\\femalehead.dds");
        CHECK(MirroredOriginal("textures\\actors\\character\\female\\femalehead.dds").empty());
        CHECK(MirroredOriginal("FittingRoom\\skins\\Fair").empty());

        // A face slot is a leftover when it shows one of our files the pack being put on doesn't cover. The
        // slot may still show the old pack for a frame, so what counts is what the new pack carries
        Pack tuff{ "Tuff", { { "femalehead_d.dds", "FittingRoom\\skins\\Tuff\\!UBE\\Head\\femalehead_d.dds" } } };
        const std::string oldD  = "FittingRoom\\skins\\Zhizhen\\!UBE\\Head\\femaleHead_d.dds";
        const std::string oldSk = "FittingRoom\\skins\\Zhizhen\\!UBE\\Head\\femaleHead_sk.dds";
        CHECK(!IsLeftover(&tuff, 0, true, oldD));
        CHECK(IsLeftover(&tuff, 2, true, oldSk));
        CHECK(IsLeftover(&tuff, 5, true, "FittingRoom\\skins\\Natsuko\\!UBE\\Head\\femaleHead_rfaos.dds"));
        CHECK(IsLeftover(&tuff, 0, false, oldD));  // the eyes or brows are never a pack's
        CHECK(!IsLeftover(&tuff, 0, true, "textures\\!UBE\\Head\\FemaleHead_d.dds"));
        CHECK(IsLeftover(nullptr, 0, true, oldD));  // clearing: every one of ours goes

        // A guessed game file is trusted only beside the head's own files: a vanilla-shaped pack's mirror
        // (actors\character\female) must not land on a UBE head (!UBE\Head)
        const std::vector<std::string> ubeHead{ "Textures\\!UBE\\Head\\FemaleHead_n.dds",
                                                "Textures\\!UBE\\Head\\FemaleHead_rfaos.dds" };
        CHECK(SitsBeside("textures\\!UBE\\Head\\femalehead_sk.dds", ubeHead));
        CHECK(!SitsBeside("textures\\actors\\character\\female\\femalehead_sk.dds", ubeHead));
        CHECK(!SitsBeside("textures\\!UBE\\Head\\femalehead_sk.dds", {}));
    }
    {
        // One real geometry: both keys, the empty one because that is what
        // skee looks up at attach on a single-geometry addon.
        const auto one = NodeKeys("artHands", 1);
        CHECK(one.size() == 2);
        CHECK(one[0] == "artHands");
        CHECK(one[1].empty());
        // More than one: the name alone.
        const auto many = NodeKeys("3BA", 3);
        CHECK(many.size() == 1);
        CHECK(many[0] == "3BA");
        CHECK(IsOverlayNode("Body [Ovl0]"));
        CHECK(IsOverlayNode("Hands [SOvl0]"));
        CHECK(!IsOverlayNode("artHands"));
        CHECK(!IsOverlayNode("3BA_Vagina"));
    }
    {  // The 'SKIN' record round trips, and refuses what it cannot use.
        using namespace OS;
        std::vector<SkinRow> rows;
        SkinRow              player;
        player.npcMod    = "Skyrim.esm";
        player.npcLocal  = 0x7;
        player.skin.pack = "Fair Skin";
        player.skin.written.push_back(
            Written{ "Skyrim.esm", 0xD64, "Skyrim.esm", 0xD67, "3BA", 0,
                     "textures\\actors\\character\\female\\femalebody_1.dds" });
        player.skin.written.push_back(
            Written{ "Skyrim.esm", 0xD64, "Skyrim.esm", 0xD67, "3BA", 1,
                     "textures\\actors\\character\\female\\femalebody_1_msn.dds" });
        // The empty-name twin of a one-geometry addon, and an original that
        // was itself empty: both are rows, neither is a fault.
        player.skin.written.push_back(Written{ "Skyrim.esm", 0xD64, "Skyrim.esm", 0xD67, "", 7, "" });
        rows.push_back(player);
        SkinRow follower;
        follower.npcMod   = "Serana.esp";
        follower.npcLocal = 0x1234;
        // A pack of "" with rows is legal: Default pressed, removal pending.
        follower.skin.pack = "";
        rows.push_back(follower);

        const auto           bytes = EncodeSkinRows(rows);
        std::vector<SkinRow> out;
        CHECK(DecodeSkinRows(bytes, out));
        CHECK(out == rows);

        // Empty in, empty out, and it round trips.
        std::vector<SkinRow> none;
        CHECK(DecodeSkinRows(EncodeSkinRows(none), out));
        CHECK(out.empty());

        // Truncated: refused, and the output is left as it was.
        out = rows;
        std::vector<std::byte> cut{ bytes.begin(), bytes.end() - 3 };
        CHECK(!DecodeSkinRows(cut, out));
        CHECK(out == rows);

        // Trailing garbage: refused.
        auto extra = bytes;
        extra.push_back(std::byte{ 0 });
        CHECK(!DecodeSkinRows(extra, out));

        // An actor row with no plugin name cannot find its actor: refused.
        std::vector<SkinRow> bad = rows;
        bad[0].npcMod.clear();
        CHECK(!DecodeSkinRows(EncodeSkinRows(bad), out));

        // A written row with no armour plugin cannot be taken off: refused.
        bad = rows;
        bad[0].skin.written[0].armorMod.clear();
        CHECK(!DecodeSkinRows(EncodeSkinRows(bad), out));

        // A slot the texture set cannot hold: refused.
        bad = rows;
        bad[0].skin.written[0].slot = 8;
        CHECK(!DecodeSkinRows(EncodeSkinRows(bad), out));

        // Rows are found by their key, whatever original they carry.
        const Written probe{ "Skyrim.esm", 0xD64, "Skyrim.esm", 0xD67, "3BA", 1, "" };
        CHECK(FindKey(rows[0].skin.written, probe) != nullptr);
        CHECK(FindKey(rows[0].skin.written, probe)->original ==
              "textures\\actors\\character\\female\\femalebody_1_msn.dds");
        const Written miss{ "Skyrim.esm", 0xD64, "Skyrim.esm", 0xD67, "3BA", 2, "" };
        CHECK(FindKey(rows[0].skin.written, miss) == nullptr);

        // A count past the cap is refused before anything is allocated.
        std::vector<std::byte> huge;
        detail::PutU32(huge, kMaxSkinRows + 1);
        CHECK(!DecodeSkinRows(huge, out));
    }
    {  // v2: the head rows ride after the armour rows, per actor, and a v1
        using namespace OS;
        std::vector<SkinRow> rows;
        SkinRow              player;
        player.npcMod    = "Skyrim.esm";
        player.npcLocal  = 0x7;
        player.skin.pack = "Sayble 4K";
        player.skin.written.push_back(
            Written{ "Skyrim.esm", 0xD64, "Skyrim.esm", 0xD67, "Softbody", 0,
                     "textures\\!UBE\\Body\\femalebody_1_d.dds" });
        // The face by its part's name, its normal, and an overlay clone's
        // normal: three head rows, one with an empty original.
        player.skin.head.push_back(
            HeadWritten{ "00UBE_FemaleHead", 0, "data\\TEXTURES\\!UBE\\Head\\femalehead_d.dds" });
        player.skin.head.push_back(
            HeadWritten{ "00UBE_FemaleHead", 1, "data\\TEXTURES\\!UBE\\Head\\femalehead_n.dds" });
        player.skin.head.push_back(HeadWritten{ "Face [Ovl0]", 1, "" });
        rows.push_back(player);
        SkinRow follower;
        follower.npcMod   = "Serana.esp";
        follower.npcLocal = 0x1234;
        follower.skin.head.push_back(HeadWritten{ "FemaleHeadNord", 0, "x.dds" });
        rows.push_back(follower);

        const auto           bytes = EncodeSkinRows(rows);
        std::vector<SkinRow> out;
        CHECK(DecodeSkinRows(bytes, out));
        CHECK(out == rows);
        CHECK(!DecodeSkinRows(bytes, out, kSkinLayoutV2));
        CHECK(!DecodeSkinRows(bytes, out, kSkinLayoutV1));
        CHECK(!DecodeSkinRows(bytes, out, kSkinLayout + 1));
        CHECK(!DecodeSkinRows(bytes, out, 0));

        // A v1 record, hand built exactly as the v1 encoder wrote it (no head
        // count after the armour rows), reads under v1 with empty head lists.
        std::vector<std::byte> v1;
        detail::PutU32(v1, 1);
        detail::PutStr(v1, "Skyrim.esm");
        detail::PutU32(v1, 0x7);
        detail::PutStr(v1, "Sayble 4K");
        detail::PutU32(v1, 1);
        detail::PutStr(v1, "Skyrim.esm");
        detail::PutU32(v1, 0xD64);
        detail::PutStr(v1, "Skyrim.esm");
        detail::PutU32(v1, 0xD67);
        detail::PutStr(v1, "Softbody");
        detail::PutU8(v1, 0);
        detail::PutStr(v1, "textures\\!UBE\\Body\\femalebody_1_d.dds");
        CHECK(DecodeSkinRows(v1, out, kSkinLayoutV1));
        CHECK(out.size() == 1);
        CHECK(out[0].skin.pack == "Sayble 4K");
        CHECK(out[0].skin.written.size() == 1);
        CHECK(out[0].skin.head.empty());
        CHECK(!DecodeSkinRows(v1, out, kSkinLayoutV2));

        // A head row with no node name could never be taken off: refused.
        std::vector<SkinRow> bad = rows;
        bad[0].skin.head[0].node.clear();
        CHECK(!DecodeSkinRows(EncodeSkinRows(bad), out));
        // A slot the texture set cannot hold: refused.
        bad = rows;
        bad[0].skin.head[0].slot = 8;
        CHECK(!DecodeSkinRows(EncodeSkinRows(bad), out));

        // Head rows are found by (node, slot), whatever original they carry.
        const HeadWritten probe{ "00UBE_FemaleHead", 1, "" };
        CHECK(FindKey(rows[0].skin.head, probe) != nullptr);
        CHECK(FindKey(rows[0].skin.head, probe)->original ==
              "data\\TEXTURES\\!UBE\\Head\\femalehead_n.dds");
        CHECK(FindKey(rows[0].skin.head, HeadWritten{ "00UBE_FemaleHead", 2, "" }) == nullptr);
        CHECK(FindKey(rows[0].skin.head, HeadWritten{ "Face [Ovl1]", 1, "" }) == nullptr);

        {
            std::vector<SkinRow> v3rows = rows;
            v3rows[0].skin.bare.push_back(
                HeadWritten{ "FemaleBody [Body]", 0,
                             "data\\TEXTURES\\!UBE\\Body\\femalebody_1_d.dds" });
            v3rows[0].skin.bare.push_back(
                HeadWritten{ "FemaleBody [Body]", 1,
                             "data\\TEXTURES\\!UBE\\Body\\femalebody_1_n.dds" });
            v3rows[0].skin.bare.push_back(HeadWritten{ "FemaleHands [Hands]", 0, "" });

            const auto           v3bytes = EncodeSkinRows(v3rows);
            std::vector<SkinRow> v3out;
            CHECK(DecodeSkinRows(v3bytes, v3out));
            CHECK(v3out == v3rows);
            CHECK(DecodeSkinRows(v3bytes, v3out, kSkinLayoutV3));
            CHECK(v3out == v3rows);

            std::vector<std::byte> v2;
            detail::PutU32(v2, 1);
            detail::PutStr(v2, "Skyrim.esm");
            detail::PutU32(v2, 0x7);
            detail::PutStr(v2, "Sayble 4K");
            detail::PutU32(v2, 0);  // no armour rows
            detail::PutU32(v2, 1);  // one head row
            detail::PutStr(v2, "00UBE_FemaleHead");
            detail::PutU8(v2, 0);
            detail::PutStr(v2, "data\\TEXTURES\\!UBE\\Head\\femalehead_d.dds");
            CHECK(DecodeSkinRows(v2, v3out, kSkinLayoutV2));
            CHECK(v3out.size() == 1);
            CHECK(v3out[0].skin.head.size() == 1);
            CHECK(v3out[0].skin.bare.empty());
            CHECK(!DecodeSkinRows(v2, v3out, kSkinLayoutV3));

            // A bare row with no node name could never be taken off: refused.
            std::vector<SkinRow> bare = v3rows;
            bare[0].skin.bare[0].node.clear();
            CHECK(!DecodeSkinRows(EncodeSkinRows(bare), v3out));
            // A slot the texture set cannot hold: refused.
            bare = v3rows;
            bare[0].skin.bare[0].slot = 8;
            CHECK(!DecodeSkinRows(EncodeSkinRows(bare), v3out));

            CHECK(FindKey(v3rows[0].skin.bare, HeadWritten{ "FemaleBody [Body]", 1, "" }) !=
                  nullptr);
            CHECK(FindKey(v3rows[0].skin.bare, HeadWritten{ "FemaleBody [Body]", 2, "" }) ==
                  nullptr);
            CHECK(FindKey(v3rows[0].skin.head, HeadWritten{ "FemaleBody [Body]", 0, "" }) ==
                  nullptr);
        }

        // The head's match is the body's match: by file name, so the pack's
        // femalehead_d.dds finds the UBE face slot spelled with the data root.
        Pack pack{ "Sayble 4K",
                   { { "femalehead_d.dds", "FittingRoom\\skins\\Sayble 4K\\!UBE\\Head\\femalehead_d.dds" },
                     { "femalehead_n.dds", "FittingRoom\\skins\\Sayble 4K\\!UBE\\Head\\femalehead_n.dds" } } };
        CHECK(Match(pack, "data\\TEXTURES\\!UBE\\Head\\femalehead_d.dds") ==
              "FittingRoom\\skins\\Sayble 4K\\!UBE\\Head\\femalehead_d.dds");
        // The mouth, the eyes and the tint composite's slot name nothing the
        // pack carries, so a head walk with no feature filter leaves them alone.
        CHECK(Match(pack, "Textures\\!COR\\Mouth\\MouthMap_d.dds").empty());
        CHECK(Match(pack, "textures\\actors\\character\\eyes\\eyebrown.dds").empty());
        CHECK(Match(pack, "data\\TEXTURES\\!UBE\\Head\\femalehead_sk.dds").empty());
    }

    {  // The skin card's scene: the character's parts, kind kSkin,
        using namespace OS;
        const std::vector<std::string> parts{ "!UBE\\Body\\femalebody_tangent_1.nif",
                                              "!UBE\\Head\\femaleHead_tangent.nif",
                                              "!UBE\\Hands\\femalehands_tangent_1.nif",
                                              "!UBE\\Feet\\femalefeet_tangent_1.nif" };
        Pack pack{ "Sayble 4K",
                   { { "femalebody_1_d.dds", "FittingRoom\\skins\\Sayble 4K\\!UBE\\Body\\femalebody_1_d.dds" },
                     { "femalebody_1_n.dds", "FittingRoom\\skins\\Sayble 4K\\!UBE\\Body\\femalebody_1_n.dds" },
                     { "femalehead_d.dds", "FittingRoom\\skins\\Sayble 4K\\!UBE\\Head\\femalehead_d.dds" } } };
        const auto id = SkinCardScene::Build(parts, &pack);
        CHECK(id.kind == PreviewGrid::SceneKind::kSkin);
        CHECK(id.editorId == "skin:Sayble 4K");
        CHECK(id.modelPaths == parts);
        CHECK(id.mannequinPathCount == 0 && id.morphPathCount == 0 &&
              id.dataRootedPathCount == 0);
        CHECK(id.swaps.size() == parts.size());
        for (const auto& list : id.swaps) {
            CHECK(list.size() == 3);
            // std::map order: by lower name.
            CHECK(list[0].whenTex0Name == "femalebody_1_d.dds");
            CHECK(list[0].texPaths[0] ==
                  "FittingRoom\\skins\\Sayble 4K\\!UBE\\Body\\femalebody_1_d.dds");
            CHECK(list[2].whenTex0Name == "femalehead_d.dds");
            CHECK(list[0].geomIndex == 0);  // never consulted for a by-name entry
        }
        CHECK(PreviewGrid::SwapFor(id.swaps[0], 0, "femalebody_1_d.dds") == &id.swaps[0][0]);
        CHECK(PreviewGrid::SwapFor(id.swaps[1], 0, "femalehead_d.dds") == &id.swaps[1][2]);
        CHECK(PreviewGrid::SwapFor(id.swaps[0], 0, "femalebody_etc_v2_1.dds") == nullptr);
        Pack other = pack;
        other.id   = "Tuff Dragon";
        const auto dflt = SkinCardScene::Build(parts, nullptr);
        CHECK(dflt.kind == PreviewGrid::SceneKind::kSkin);
        CHECK(dflt.editorId == "skin:");
        CHECK(dflt.swaps.empty());
        CHECK(PreviewGrid::DiskKeyFor(id) ==
              PreviewGrid::DiskKeyFor(SkinCardScene::Build(parts, &pack)));
        CHECK(PreviewGrid::DiskKeyFor(id) !=
              PreviewGrid::DiskKeyFor(SkinCardScene::Build(parts, &other)));
        CHECK(PreviewGrid::DiskKeyFor(id) != PreviewGrid::DiskKeyFor(dflt));
        // No parts: no roots and no swaps, a scene the card draws as a cross.
        const auto none = SkinCardScene::Build({}, &pack);
        CHECK(none.modelPaths.empty() && none.swaps.empty());
    }

    {  // Which packs fit this character: a pack that carries none of
        Pack ube{ "Sayble 4K",
                  { { "femalebody_1_d.dds", "FittingRoom\\skins\\Sayble 4K\\!UBE\\Body\\femalebody_1_d.dds" },
                    { "femalehead_d.dds", "FittingRoom\\skins\\Sayble 4K\\!UBE\\Head\\femalehead_d.dds" } } };
        Pack cbbe{ "Fair Skin",
                   { { "femalebody_1.dds", "FittingRoom\\skins\\Fair Skin\\femalebody_1.dds" },
                     { "femalebody_1_msn.dds", "FittingRoom\\skins\\Fair Skin\\femalebody_1_msn.dds" } } };
        Pack headOnly{ "Face Pack",
                       { { "femalehead_d.dds", "FittingRoom\\skins\\Face Pack\\femalehead_d.dds" } } };
        const std::vector<std::string> ubeNames{ "femalebody_1_d.dds", "femalebody_1_n.dds",
                                                 "femalehead_d.dds", "femalehead_n.dds",
                                                 "femalehead_sk.dds", "mouthmap_d.dds" };
        const std::vector<std::string> cbbeNames{ "femalebody_1.dds", "femalebody_1_msn.dds",
                                                  "femalebody_1_s.dds", "femalehead.dds",
                                                  "femalehead_msn.dds" };
        CHECK(Fits(ube, ubeNames));
        CHECK(!Fits(ube, cbbeNames));
        CHECK(Fits(cbbe, cbbeNames));
        CHECK(!Fits(cbbe, ubeNames));
        // One name is enough: a head-only pack fits the UBE face.
        CHECK(Fits(headOnly, ubeNames));
        CHECK(!Fits(headOnly, cbbeNames));
        CHECK(Fits(ube, { "FemaleBody_1_D.DDS" }));
        CHECK(Fits(ube, {}));
        CHECK(Fits(cbbe, {}));
        CHECK(!Fits(Pack{ "Empty", {} }, ubeNames));

        // Subsurface and specular maps are named alike by both bodies, so they
        // don't make a UBE pack fit a vanilla-named body
        Pack ubeSk{ "Siren",
                    { { "femalebody_1_d.dds", "FittingRoom\\skins\\Siren\\femalebody_1_d.dds" },
                      { "femalebody_1_sk.dds", "FittingRoom\\skins\\Siren\\femalebody_1_sk.dds" },
                      { "femalehead_sk.dds", "FittingRoom\\skins\\Siren\\femalehead_sk.dds" } } };
        const std::vector<std::string> cbbeSk{ "femalebody_1.dds", "femalebody_1_msn.dds",
                                               "femalebody_1_sk.dds", "femalebody_1_s.dds",
                                               "femalehead.dds", "femalehead_sk.dds" };
        CHECK(!Fits(ubeSk, cbbeSk));
        CHECK(Fits(ubeSk, ubeNames));
        // A pack of nothing but such maps still fits by them
        Pack skOnly{ "Sk", { { "femalebody_1_sk.dds", "FittingRoom\\skins\\Sk\\femalebody_1_sk.dds" } } };
        CHECK(Fits(skOnly, cbbeSk));
    }
    {  // What the game's own skin is called: the Mod Organizer folder
       // when the real path shows one, else the family folder, else nothing.
        CHECK(DefaultNameFromPath(
                  "C:\\Games\\Nolvus\\Instances\\Nolvus Awakening\\MODS\\mods\\Sayble 4K UBE\\textures\\!UBE\\Body\\femalebody_1_d.dds",
                  "data\\TEXTURES\\!UBE\\Body\\femalebody_1_d.dds") == "Sayble 4K UBE");
        // Any case for the segment, the mod's own spelling for the name.
        CHECK(DefaultNameFromPath("d:\\mo2\\Mods\\Bijin Skin\\Textures\\actors\\character\\female\\femalebody_1.dds",
                                  "textures\\actors\\character\\female\\femalebody_1.dds") == "Bijin Skin");
        // No mods folder (Vortex, manual, or the VFS answering with the virtual
        // path): the family folder under textures, without its sorting prefix.
        CHECK(DefaultNameFromPath("C:\\Games\\Skyrim\\Data\\textures\\!UBE\\Body\\femalebody_1_d.dds",
                                  "data\\TEXTURES\\!UBE\\Body\\femalebody_1_d.dds") == "UBE");
        CHECK(DefaultNameFromPath("", "Textures\\_Coco\\Body\\femalebody_1.dds") == "Coco");
        // The vanilla tree names nothing.
        CHECK(DefaultNameFromPath("C:\\Games\\Skyrim\\Data\\textures\\actors\\character\\female\\femalebody_1.dds",
                                  "textures\\actors\\character\\female\\femalebody_1.dds").empty());
        CHECK(DefaultNameFromPath("", "actors\\character\\female\\femalebody_1.dds").empty());
        // A slot path with no textures segment at all: nothing.
        CHECK(DefaultNameFromPath("", "femalebody_1.dds").empty());
        CHECK(DefaultNameFromPath("", "").empty());
        // A mods segment with nothing after it falls through to the fallback.
        CHECK(DefaultNameFromPath("C:\\x\\mods\\", "textures\\!UBE\\Body\\femalebody_1_d.dds") == "UBE");
    }

    {  // ---- SkinImport: who really owns a file, and where a link goes ----
        using namespace OS::SkinImport;

        const std::string nolvus =
            "C:\\Games\\Nolvus\\Instances\\Nolvus Awakening\\MODS\\mods\\"
            "UBE 2.0 Jada 8.1 Skin\\textures\\actors\\character\\female\\femalebody_1.dds";
        CHECK(OwnerOf(nolvus).mod == "UBE 2.0 Jada 8.1 Skin");
        CHECK(OwnerOf(nolvus).relative ==
              "textures\\actors\\character\\female\\femalebody_1.dds");
        CHECK(OwnerOf(nolvus).Ok());
        CHECK(ModsRootOf(nolvus) ==
              "C:\\Games\\Nolvus\\Instances\\Nolvus Awakening\\MODS\\mods\\");

        // A plain Mod Organizer install: one "\mods\" and it is the right one.
        const std::string plain =
            "D:\\MO2\\mods\\Bijin Skin\\textures\\actors\\character\\female\\femalebody_1_msn.dds";
        CHECK(OwnerOf(plain).mod == "Bijin Skin");
        CHECK(OwnerOf(plain).relative ==
              "textures\\actors\\character\\female\\femalebody_1_msn.dds");
        CHECK(ModsRootOf(plain) == "D:\\MO2\\mods\\");

        // VORTEX and a manual install have no such structure, and the feature
        // has to say it found nothing rather than invent a mod name.
        CHECK(!OwnerOf("C:\\Games\\Skyrim\\Data\\textures\\actors\\character\\female\\femalebody_1.dds").Ok());
        CHECK(ModsRootOf("C:\\Games\\Skyrim\\Data\\textures\\actors\\character\\female\\femalebody_1.dds").empty());
        CHECK(!OwnerOf("").Ok());
        CHECK(ModsRootOf("").empty());
        CHECK(!OwnerOf("C:\\x\\mods\\").Ok());
        CHECK(!OwnerOf("C:\\x\\mods\\SomeMod\\meshes\\a.nif").Ok());

        CHECK(CandidatePath("D:\\MO2\\mods\\", "Fair Skin Complexion",
                            "textures\\actors\\character\\female\\femalebody_1.dds") ==
              "D:\\MO2\\mods\\Fair Skin Complexion\\textures\\actors\\character\\female\\femalebody_1.dds");
        CHECK(CandidatePath("D:\\MO2\\mods", "Fair Skin Complexion",
                            "textures\\actors\\character\\female\\femalebody_1.dds") ==
              CandidatePath("D:\\MO2\\mods\\", "Fair Skin Complexion",
                            "textures\\actors\\character\\female\\femalebody_1.dds"));

        const std::string skins =
            "D:\\MO2\\mods\\Fitting Room\\textures\\FittingRoom\\skins";
        CHECK(LinkTarget(skins, "Fair Skin Complexion",
                         "textures\\actors\\character\\female\\femalebody_1.dds") ==
              "D:\\MO2\\mods\\Fitting Room\\textures\\FittingRoom\\skins\\"
              "Fair Skin Complexion\\actors\\character\\female\\femalebody_1.dds");
        // A trailing separator on the skins directory changes nothing.
        CHECK(LinkTarget(skins + "\\", "Fair Skin Complexion",
                         "textures\\actors\\character\\female\\femalebody_1.dds") ==
              LinkTarget(skins, "Fair Skin Complexion",
                         "textures\\actors\\character\\female\\femalebody_1.dds"));
        CHECK(LinkTarget(skins, "Rival", "textures\\actors\\character\\female\\femalebody_1.dds") !=
              LinkTarget(skins, "Rival", "textures\\actors\\character\\male\\femalebody_1.dds"));

        const auto target = LinkTarget(skins, "Fair Skin Complexion",
                                       "textures\\actors\\character\\female\\femalebody_1.dds");
        const auto at     = target.find("FittingRoom\\skins\\");
        CHECK(at != std::string::npos);
        const auto overridePath = target.substr(at);
        CHECK(PackIdOf(overridePath) == "Fair Skin Complexion");
        CHECK(FileName(overridePath) == "femalebody_1.dds");
    }

    {  // Our own staged files, which can never name what the load order gives.
        CHECK(IsOwnFile("FittingRoom\\skins\\Fair\\femalebody_1.dds"));
        CHECK(IsOwnFile("textures\\fittingroom\\SKINS\\Bijin\\femalebody_1_d.dds"));
        CHECK(!IsOwnFile("textures\\actors\\character\\female\\femalebody_1.dds"));
        CHECK(!IsOwnFile(""));
    }
    {  // A slot already showing one of our staged files is not owed a write,
        Pack pack{ "Sayble 4K", { { "femalebody_1_d.dds", "FittingRoom\\skins\\Sayble 4K\\!UBE\\Body\\femalebody_1_d.dds" } } };
        CHECK(OwedMatch(pack, "Textures\\!UBE\\Body\\femalebody_1_d.dds") ==
              "FittingRoom\\skins\\Sayble 4K\\!UBE\\Body\\femalebody_1_d.dds");
        CHECK(OwedMatch(pack, "FittingRoom\\skins\\Sayble 4K\\!UBE\\Body\\femalebody_1_d.dds").empty());
        // Another pack's file is ours too: moving it is step 1's job, from the
        // row that remembers the real original.
        CHECK(OwedMatch(pack, "textures\\fittingroom\\skins\\Scarlet\\!UBE\\Body\\femalebody_1_d.dds").empty());
        CHECK(OwedMatch(pack, "Textures\\!UBE\\Body\\unrelated.dds").empty());
    }
    {  // ---- what a pack change does to one stored row ----
        Pack pack;
        pack.id    = "Sayble 4K";
        pack.files = { { "femalebody_1_d.dds",
                         "FittingRoom\\skins\\Sayble 4K\\!UBE\\Body\\femalebody_1_d.dds" } };

        Written body;
        body.armorMod   = "Skyrim.esm";
        body.armorLocal = 0x1;
        body.addonMod   = "Skyrim.esm";
        body.addonLocal = 0x2;
        body.node       = "UMBRAEL UBE";
        body.slot       = 0;
        body.original   = "textures\\!UBE\\Body\\femalebody_1_d.dds";

        // The new pack carries this file name, so the override moves whether
        // or not the piece is on the actor.
        CHECK(FateOf(&pack, body, true) == RowFate::Move);
        CHECK(FateOf(&pack, body, false) == RowFate::Move);

        CHECK(FateOf(nullptr, body, true) == RowFate::Remove);

        CHECK(FateOf(nullptr, body, false) == RowFate::Hold);

        Pack other;
        other.id    = "Head Only";
        other.files = { { "femalehead_d.dds", "FittingRoom\\skins\\Head Only\\femalehead_d.dds" } };
        CHECK(FateOf(&other, body, true) == RowFate::Remove);
        CHECK(FateOf(&other, body, false) == RowFate::Hold);

        // A row that never recorded an original holds nothing worth keeping,
        // so there is no gap for it to survive.
        Written blank = body;
        blank.original.clear();
        CHECK(FateOf(nullptr, blank, false) == RowFate::Remove);
        CHECK(FateOf(&pack, blank, false) == RowFate::Remove);

        Pack headPack;
        headPack.id    = "Sayble 4K";
        headPack.files = { { "femalehead_d.dds",
                             "FittingRoom\\skins\\Sayble 4K\\!UBE\\Head\\femalehead_d.dds" } };
        const std::string face = "textures\\!UBE\\Head\\femalehead_d.dds";
        CHECK(FateOf(&headPack, face, true) == RowFate::Move);
        CHECK(FateOf(&headPack, face, false) == RowFate::Move);
        CHECK(FateOf(nullptr, face, true) == RowFate::Remove);
        CHECK(FateOf(nullptr, face, false) == RowFate::Hold);

        const std::string exported = "Textures\\CharGen\\Exported\\FR_Umbrael 19.dds";
        CHECK(Match(headPack, exported).empty());
        CHECK(FateOf(&headPack, exported, true) == RowFate::Remove);
        CHECK(FateOf(&headPack, exported, false) == RowFate::Hold);
    }

    {
        // Both directions, because a male character's anchor is the male one.
        CHECK(SexSiblingOf("textures\\!UBE\\Body\\femalebody_1_d.dds") ==
              "textures\\!UBE\\Body\\malebody_1_d.dds");
        CHECK(SexSiblingOf("textures\\!UBE\\Body\\malebody_1_d.dds") ==
              "textures\\!UBE\\Body\\femalebody_1_d.dds");

        CHECK(SexSiblingOf("textures\\actors\\character\\female\\femalebody_1.dds") ==
              "textures\\actors\\character\\female\\malebody_1.dds");

        // A name carrying neither sex has no sibling, and an empty key must
        // match nothing rather than everything.
        CHECK(SexSiblingOf("textures\\!UBE\\Body\\bodyskin_d.dds").empty());
        CHECK(SexSiblingOf("").empty());
        CHECK(SexSiblingOf("textures\\!UBE\\Body\\").empty());

        // Round trips, so neither direction can quietly drift into the other.
        const std::string fem = "textures\\!ube\\body\\femalebody_1_d.dds";
        CHECK(SexSiblingOf(SexSiblingOf(fem)) == fem);
    }

    {
        // Plugin and form names are often in the Windows code page, and the path conversion throws on a non-UTF-8 byte
        using OS::PreviewGrid::FileNamePart;
        CHECK(FileNamePart("Vigilant's Sabre", 64) == "Vigilant's Sabre");
        CHECK(FileNamePart("caf\xC3\xA9", 64) == "caf\xC3\xA9");
        CHECK(FileNamePart("\xF0\x9F\x98\x80", 64) == "\xF0\x9F\x98\x80");
        CHECK(FileNamePart("caf\xE9", 64) == "caf_");
        CHECK(FileNamePart("\xC3", 64) == "_");
        CHECK(FileNamePart("a\xED\xA0\x80" "b", 64) == "a___b");
        CHECK(FileNamePart("\xC0\x80", 64) == "__");
        CHECK(FileNamePart("x\xC3\xA9y", 3) == "x\xC3\xA9");
    }

    std::printf("SkinPlanTests: all passed\n");
    return 0;
}
