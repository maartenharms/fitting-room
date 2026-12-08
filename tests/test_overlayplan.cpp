#include "../src/OverlayPlan.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

[[nodiscard]] inline bool Near(float a_lhs, float a_rhs, float a_epsilon = 0.001f) {
    return std::fabs(a_lhs - a_rhs) <= a_epsilon;
}

#define CHECK(x)                                                              \
    do {                                                                      \
        if (!(x)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x);          \
            std::exit(1);                                                     \
        }                                                                     \
    } while (0)

int main() {
    using namespace OS::OverlayPlan;

    {  // The fault this whole file exists for. skee's formats are
        CHECK(NodeName("Body [Ovl{}]", 0) == "Body [Ovl0]");
        CHECK(NodeName("Body [Ovl{}]", 5) == "Body [Ovl5]");
        CHECK(NodeName("Face [SOvl{}]", 2) == "Face [SOvl2]");
        CHECK(NodeName("Body [Ovl%d]", 0).empty());
        CHECK(NodeName("", 0).empty());
    }
    {
        // own defines.
        CHECK(NodeName("Hands [Ovl{}]", 1) == "Hands [Ovl1]");
        CHECK(NodeName("Feet [Ovl{}]", 2) == "Feet [Ovl2]");
    }
    {
        const Formats formats{ "Face [Ovl{}]", "Body [Ovl{}]", "Hands [Ovl{}]",
                               "Feet [Ovl{}]" };
        const Counts  counts{ 3, 6, 3, 3 };
        const auto    layers = BuildLayers(formats, counts);
        CHECK(layers.size() == 15);
        // Face leads, because that is the page's order and not skee's.
        CHECK(layers.front().location == Location::kFace);
        CHECK(layers.front().node == "Face [Ovl0]");
        CHECK(layers[3].location == Location::kBody);
        CHECK(layers[3].node == "Body [Ovl0]");
        CHECK(layers[8].node == "Body [Ovl5]");
        CHECK(layers.back().node == "Feet [Ovl2]");
    }
    {  // A location whose count is zero contributes nothing. Face ships with no
        const Formats formats{ "Face [SOvl{}]", "Body [SOvl{}]", "Hands [SOvl{}]",
                               "Feet [SOvl{}]" };
        const Counts  counts{ 0, 1, 1, 1 };
        CHECK(BuildLayers(formats, counts).size() == 3);
    }
    {  // An unusable format drops its own location and leaves the rest alone,
        // rather than taking the page down with it.
        const Formats formats{ "Face [Ovl%d]", "Body [Ovl{}]", "Hands [Ovl{}]",
                               "Feet [Ovl{}]" };
        const Counts  counts{ 3, 2, 1, 1 };
        const auto    layers = BuildLayers(formats, counts);
        CHECK(layers.size() == 4);
        CHECK(layers.front().location == Location::kBody);
    }
    {  // Only the texture key carries an index. The other two have theirs
        CHECK(KeyTakesIndex(kKeyTexture));
        CHECK(!KeyTakesIndex(kKeyTint));
        CHECK(!KeyTakesIndex(kKeyAlpha));
    }
    {
        CHECK(IndexFor(kKeyTint, 0) == kIndexNone);
        CHECK(IndexFor(kKeyAlpha, 0) == kIndexNone);
        CHECK(IndexFor(kKeyTint, 7) == kIndexNone);  // the slot is ignored outright
        // The texture key keeps whichever slot it was given, which is the whole
        // reason a normal is reachable at all.
        CHECK(IndexFor(kKeyTexture, kSlotDiffuse) == 0);
        CHECK(IndexFor(kKeyTexture, kSlotNormal) == 1);
    }
    {  // The three numbers, pinned. These are what RaceMenu wrote into 331
        // presets on disk; changing one changes what we read back out of them.
        CHECK(kKeyTint == 7);
        CHECK(kKeyAlpha == 8);
        CHECK(kKeyTexture == 9);
        CHECK(kSlotDiffuse == 0);
        CHECK(kSlotNormal == 1);
    }
    {  // Tint packing round-trips, and the top byte never becomes a red
        // channel on the way back. It is the alpha on the way out.
        CHECK(PackTint(0xC9, 0xA0, 0xD8, 0xFF) == 0xFFC9A0D8u);
        CHECK(UnpackTint(0x00C9A0D8u) == (Rgb{ 0xC9, 0xA0, 0xD8 }));
        CHECK(UnpackTint(0xFFC9A0D8u) == (Rgb{ 0xC9, 0xA0, 0xD8 }));
        CHECK(UnpackTint(PackTint(1, 2, 3)) == (Rgb{ 1, 2, 3 }));

        CHECK(PackTint(0, 0, 0) == 0xFF000000u);
        CHECK(PackTint(0, 0, 0, 0) == 0x00000000u);

        CHECK(AlphaByte(0.0f) == 0);
        CHECK(AlphaByte(1.0f) == 255);
        CHECK(AlphaByte(0.294117659f) == 75);
        CHECK(AlphaByte(0.768627465f) == 196);
        CHECK(AlphaByte(0.615686297f) == 157);
        // Out of range cannot wrap the byte round to the far end.
        CHECK(AlphaByte(-1.0f) == 0);
        CHECK(AlphaByte(2.0f) == 255);
        CHECK((PackTint(0x20, 0x40, 0x60, AlphaByte(0.5f)) >> 24) == AlphaByte(0.5f));
    }
    {
        CHECK(ClampAlpha(-0.5f) == 0.0f);
        CHECK(ClampAlpha(1.5f) == 1.0f);
        CHECK(ClampAlpha(0.25f) == 0.25f);
    }
    {  // The glow strength is the glow colour's alpha byte over ten, and
        CHECK(kGlowStrengthWireMax == 25.5f);
        CHECK(kGlowStrengthMax == 25.5f);
        CHECK(GlowAlphaByte(0.0f) == 0);
        CHECK(GlowAlphaByte(25.5f) == 255);
        CHECK(GlowAlphaByte(4.0f) == 40);
        // The values the presets actually hold, rounded rather than truncated.
        CHECK(GlowAlphaByte(2.9f) == 29);
        CHECK(GlowAlphaByte(4.4f) == 44);
        CHECK(GlowAlphaByte(12.4f) == 124);
        // Out of range cannot wrap the byte round to the far end, which for a
        // glow would turn "far too bright" into "off" without a word.
        CHECK(GlowAlphaByte(-1.0f) == 0);
        CHECK(GlowAlphaByte(100.0f) == 255);

        CHECK(ClampGlow(-1.0f) == 0.0f);
        CHECK(ClampGlow(30.0f) == kGlowStrengthMax);
        CHECK(ClampGlow(0.4f) == 0.4f);
        CHECK(ClampGlow(4.4f) == 4.4f);

        // Round trip on the wire range, which is what lets a layer RaceMenu
        // wrote read back without the packing corrupting it.
        for (const float strength : { 0.0f, 0.1f, 1.0f, 4.0f, 12.4f, 25.5f }) {
            CHECK(GlowStrengthFromByte(GlowAlphaByte(strength)) == strength);
        }

        CHECK(GlowFromPercent(0.0f) == 0.0f);
        CHECK(GlowFromPercent(100.0f) == kGlowStrengthMax);
        CHECK(Near(GlowFromPercent(10.0f), 0.255f));
        CHECK(Near(GlowFromPercent(20.0f), 1.02f));
        CHECK(Near(GlowFromPercent(50.0f), 6.375f));
        CHECK(GlowPercent(0.0f) == 0.0f);
        CHECK(Near(GlowPercent(kGlowStrengthMax), 100.0f));
        CHECK(Near(GlowPercent(6.375f), 50.0f));
        // Out of range in either direction lands on an end, never wraps.
        CHECK(GlowFromPercent(-10.0f) == 0.0f);
        CHECK(GlowFromPercent(200.0f) == kGlowStrengthMax);
        // The round trip holds, or a drag would drift the value it started from
        // every frame it did not move.
        for (const float percent : { 0.0f, 10.0f, 25.0f, 50.0f, 100.0f }) {
            CHECK(Near(GlowPercent(GlowFromPercent(percent)), percent));
        }

        // The pair as it goes on the wire: colour in the low three bytes, the
        // strength in the top one.
        CHECK(PackTint(0x11, 0x22, 0x33, GlowAlphaByte(4.0f)) == 0x28112233u);
        CHECK((PackTint(0, 0, 0, GlowAlphaByte(0.0f))) == 0x00000000u);
    }
    {  // A layer holding the default texture is empty. skee writes it on
        // reset, so counting it as content would leave every reset slot reading
        // as used forever.
        CHECK(IsDefaultTexture("Actors\\Character\\Overlays\\Default.dds"));
        CHECK(IsDefaultTexture("actors\\character\\overlays\\default.dds"));
        CHECK(IsDefaultTexture("Actors/Character/Overlays/Default.dds"));
        CHECK(!IsDefaultTexture("Actors\\Character\\Overlays\\Freckles.dds"));
        CHECK(!IsDefaultTexture(""));

        LayerState state;
        CHECK(!Occupied(state));
        state.hasTexture = true;
        state.texture    = "Actors\\Character\\Overlays\\Default.dds";
        CHECK(!Occupied(state));
        state.texture = "Actors\\Character\\Overlays\\Community Overlays\\ink.dds";
        CHECK(Occupied(state));
    }
    {  // What key 9 holds is the source, or its bake, and never a hash
        // for an identity transform. `texture` stays the source either way.
        LayerState state;
        CHECK(WirePath(state) == std::string{ kDefaultTexture });
        state.hasTexture = true;
        state.texture    = "Actors\\Character\\Overlays\\Pack\\ink.dds";
        CHECK(WirePath(state) == state.texture);
        state.transform.offsetX = 0.0004f;  // identity after quantising
        CHECK(WirePath(state) == state.texture);
        state.transform.offsetX = 0.25f;
        const auto wire = WirePath(state);
        CHECK(wire != state.texture);
        CHECK(OS::OverlayTransform::IsBakedPath(wire));
        CHECK(wire == OS::OverlayTransform::BakedPath(state.texture, state.transform));
        CHECK(Occupied(state));  // a moved layer is still an occupied layer
    }
    {  // The path is relative to textures\ and not to Data\. Leaving the
        CHECK(ToOverridePath("textures\\Actors\\Character\\Overlays\\ink.dds") ==
              "Actors\\Character\\Overlays\\ink.dds");
        CHECK(ToOverridePath("Textures/Actors/Character/Overlays/ink.dds") ==
              "Actors\\Character\\Overlays\\ink.dds");
        CHECK(ToOverridePath("\\Actors\\Character\\ink.dds") == "Actors\\Character\\ink.dds");
        CHECK(ToOverridePath("texturesque\\a.dds") == "texturesque\\a.dds");
    }
    {
        CHECK(FromScanPath("..\\..\\mods\\Pretty Makeup - UBE - Racemenu Overlays\\"
                           "Textures\\Actors\\Character\\Overlays\\(SDZ21)\\Lips 1.dds") ==
              "Actors\\Character\\Overlays\\(SDZ21)\\Lips 1.dds");
        CHECK(FromScanPath("C:\\Games\\Skyrim\\Data\\textures\\actors\\character\\"
                           "overlays\\ink.dds") == "actors\\character\\overlays\\ink.dds");
        CHECK(FromScanPath("Data/textures/actors/character/overlays/ink.dds") ==
              "actors\\character\\overlays\\ink.dds");
        // Already relative to the textures root.
        CHECK(FromScanPath("textures\\actors\\ink.dds") == "actors\\ink.dds");
        // The last segment wins, since a mod folder may itself be called
        // textures and the game path is always the deeper one.
        CHECK(FromScanPath("D:\\textures\\mymod\\textures\\actors\\ink.dds") ==
              "actors\\ink.dds");
        // Nothing usable is dropped rather than guessed at.
        CHECK(FromScanPath("C:\\somewhere\\else\\ink.dds").empty());
        CHECK(FromScanPath("").empty());
    }
    {  // The pack folder is what the picker groups by, and art sitting loose
        // at the top of the overlays directory belongs to no pack.
        CHECK(PackFolder("Actors\\Character\\Overlays\\Koralina\\freckles.dds") ==
              "Koralina");
        CHECK(PackFolder("actors\\character\\overlays\\ink.dds").empty());
        CHECK(PackFolder("Actors\\Character\\Overlays\\A\\B\\deep.dds") == "A");
        CHECK(PackFolder("Actors\\Character\\ink.dds").empty());
    }
    {
        CHECK(DisplayName("Actors\\Character\\Overlays\\Community\\ink.dds") == "ink");
        CHECK(DisplayName("ink.DDS") == "ink");
        CHECK(DisplayName("Actors/Character/ink.dds") == "ink");
        CHECK(DisplayName("") == "");
    }
    {  // Without this the picker offers every normal map as art. Packs ship
        CHECK(IsMapTexture("Actors\\Character\\Overlays\\ink_n.dds"));
        CHECK(IsMapTexture("Actors\\Character\\Overlays\\ink_msn.dds"));
        CHECK(IsMapTexture("ink_s.dds"));
        CHECK(IsMapTexture("ink_sk.DDS"));
        CHECK(IsMapTexture("INK_N.DDS"));
        CHECK(!IsMapTexture("Actors\\Character\\Overlays\\ink.dds"));
        // A stem that merely ends in the letter is not a map, and a folder
        // named with a suffix must not disqualify the file inside it.
        CHECK(!IsMapTexture("scars.dds"));
        CHECK(!IsMapTexture("Overlays_n\\ink.dds"));
        CHECK(!IsMapTexture("readme.txt"));
    }
    {
        // so it refuses anything that is not a .dds rather than inventing one.
        CHECK(GuessNormal("Actors\\Character\\Overlays\\ink.dds") ==
              "Actors\\Character\\Overlays\\ink_n.dds");
        CHECK(GuessNormal("ink.txt").empty());
        CHECK(GuessNormal(".dds").empty());
    }

    {  // ---- the finish, specular keys --------------------------------------
        CHECK(kKeyGloss == 2);
        CHECK(kKeySpecular == 3);
        CHECK(!KeyTakesIndex(kKeyGloss));
        CHECK(!KeyTakesIndex(kKeySpecular));
        CHECK(IndexFor(kKeyGloss, 0) == kIndexNone);
        CHECK(IndexFor(kKeySpecular, 0) == kIndexNone);
    }
    {
        CHECK(Near(kDefaultGloss, 30.0f));
        CHECK(Near(kDefaultSpecular, 3.0f));
        const LayerState fresh;
        CHECK(!fresh.hasFinish);
        CHECK(Near(fresh.gloss, kDefaultGloss));
        CHECK(Near(fresh.specular, kDefaultSpecular));
    }
    {  // The ceilings have to reach what authors already wrote. Scanning the
        CHECK(Near(ClampGloss(500.0f), 500.0f));
        CHECK(Near(ClampGloss(5.0f), 5.0f));
        CHECK(Near(ClampSpecular(10.0f), 10.0f));
        CHECK(Near(ClampSpecular(5.0f), 5.0f));
        // And they are clamps, not assertions.
        CHECK(Near(ClampGloss(-1.0f), 0.0f));
        CHECK(Near(ClampGloss(9999.0f), kGlossMax));
        CHECK(Near(ClampSpecular(-1.0f), 0.0f));
        CHECK(Near(ClampSpecular(99.0f), kSpecularMax));
    }
    {  // The gloss curve, which exists so the useful end of a 0 to 500 range is
        CHECK(Near(GlossPercent(0.0f), 0.0f));
        CHECK(Near(GlossPercent(kGlossMax), 100.0f));
        CHECK(Near(GlossFromPercent(0.0f), 0.0f));
        CHECK(Near(GlossFromPercent(100.0f), kGlossMax));
        CHECK(Near(GlossFromPercent(10.0f), 5.0f));
        CHECK(Near(GlossFromPercent(50.0f), 125.0f));
        CHECK(GlossPercent(kDefaultGloss) > 20.0f);
        CHECK(GlossPercent(kDefaultGloss) < 30.0f);
        // Round trip through the slider's own units.
        CHECK(Near(GlossFromPercent(GlossPercent(30.0f)), 30.0f, 0.01f));
        CHECK(Near(GlossFromPercent(GlossPercent(500.0f)), 500.0f, 0.01f));
        // Out of range percentages are clamped rather than extrapolated.
        CHECK(Near(GlossFromPercent(-10.0f), 0.0f));
        CHECK(Near(GlossFromPercent(500.0f), kGlossMax));
    }

    {  // An overlay clone's two diffuses, and when one is pulled to the other.
        const char* const kReset = "Actors\\Character\\Overlays\\default.dds";
        const char* const kArt   = "textures\\actors\\character\\overlays\\scales.dds";
        CHECK(IsCloneArt(kArt));
        CHECK(!IsCloneArt(""));
        CHECK(!IsCloneArt(kReset));
        CHECK(!IsCloneArt("textures/actors/character/OVERLAYS/Default.dds"));
        // The flat-skin bug: the engine's placeholder over an empty set is an
        // unpainted clone, not a diverged one.
        CHECK(!IsCloneArt("BSShader_DefNormalMap"));
        CHECK(!IsCloneArt("BSShader_DefHeightMap"));
        CHECK(!CloneNeedsRebind("", "BSShader_DefNormalMap"));
        CHECK(!CloneNeedsRebind(kReset, "BSShader_DefNormalMap"));
        // An empty set is never a target, whatever is bound over it.
        CHECK(!CloneNeedsRebind("", kArt));
        // What the repair is for: a reset path under stale art, and its mirror,
        // a painted path the renderer never picked up.
        CHECK(CloneNeedsRebind(kReset, kArt));
        CHECK(CloneNeedsRebind(kArt, kReset));
        CHECK(CloneNeedsRebind(kArt, "BSShader_DefNormalMap"));
        // Two art names are never compared: set and bound spell one file with
        // different prefixes, and a mismatch there would rebind forever.
        CHECK(!CloneNeedsRebind("Actors\\Character\\Overlays\\scales.dds", kArt));
        CHECK(!CloneNeedsRebind(kReset, kReset));
    }

    std::printf("OverlayPlanTests OK\n");
    return 0;
}
