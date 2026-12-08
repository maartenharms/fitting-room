#include "MakeupPlan.h"

#include <cstdio>
#include <string>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (false)

using namespace OS::MakeupPlan;
using OS::OverlayPlan::Rgb;

namespace {
    [[nodiscard]] bool NearlyEqual(float a_lhs, float a_rhs) {
        const float diff = a_lhs - a_rhs;
        return (diff < 0.0f ? -diff : diff) < 0.002f;
    }

    [[nodiscard]] LayerState MakeLayer(const char* a_texture, Rgb a_tint, float a_strength) {
        LayerState state{};
        state.texture    = a_texture;
        state.hasTexture = !state.texture.empty();
        state.tint       = a_tint;
        state.strength   = a_strength;
        return state;
    }
}  // namespace

int main() {
    {  // The type table lines up with the enum, which is the only thing keeping
        // a label from naming the wrong layer.
        CHECK(kTypes.size() == kTypeCount);
        CHECK(kTypeCount == 15);
        for (std::size_t i = 0; i < kTypes.size(); ++i) {
            CHECK(static_cast<std::uint32_t>(kTypes[i].type) == static_cast<std::uint32_t>(i));
            CHECK(kTypes[i].id != nullptr && kTypes[i].id[0] != '\0');
            CHECK(kTypes[i].labelKey != nullptr && kTypes[i].labelKey[0] == '$');
        }
        CHECK(std::string{ IdFor(static_cast<std::uint32_t>(Type::kLips)) } == "lips");
        CHECK(std::string{ IdFor(static_cast<std::uint32_t>(Type::kSkinTone)) } == "skintone");
    }

    {
        CHECK(KnownType(0));
        CHECK(KnownType(14));
        CHECK(!KnownType(15));
        CHECK(!KnownType(99));
        CHECK(std::string{ LabelKeyFor(99) } == "$MFR_Mk_Other");
        CHECK(std::string{ IdFor(99) } == "other");
    }

    {
        CHECK(PackColour(Rgb{ 0xB7, 0x9C, 0x91 }, 1.0f) == 0xFFB79C91u);
        CHECK(PackColour(Rgb{ 0xFF, 0xFF, 0xFF }, 0.0f) == 0x00FFFFFFu);

        CHECK(TintFromPacked(0xFFB79C91u) == (Rgb{ 0xB7, 0x9C, 0x91 }));
        CHECK(TintFromPacked(0x30A95452u) == (Rgb{ 0xA9, 0x54, 0x52 }));
        CHECK(NearlyEqual(StrengthFromPacked(0xFFB79C91u), 1.0f));
        CHECK(NearlyEqual(StrengthFromPacked(0x00FFFFFFu), 0.0f));
        CHECK(NearlyEqual(StrengthFromPacked(0x30A95452u), 48.0f / 255.0f));

        CHECK(TintFromPacked(0x30A95452u).r == 0xA9);
    }

    {  // The round trip, which is what a slider does every frame it moves.
        for (const std::uint32_t packed : { 0xFFB79C91u, 0x00FFFFFFu, 0x30A95452u, 0x7F102030u }) {
            const auto tint     = TintFromPacked(packed);
            const auto strength = StrengthFromPacked(packed);
            CHECK(PackColour(tint, strength) == packed);
        }
    }

    {  // ---- the engine's word is ABGR and the preset's is ARGB -------------
        const Rgb red{ 255, 0, 0 };
        const Rgb blue{ 0, 0, 255 };
        const Rgb green{ 0, 255, 0 };

        CHECK(PackColour(red, 1.0f) == 0xFFFF0000u);
        CHECK(PackEngineColour(red, 1.0f) == 0xFF0000FFu);
        CHECK(PackColour(blue, 1.0f) == 0xFF0000FFu);
        CHECK(PackEngineColour(blue, 1.0f) == 0xFFFF0000u);

        CHECK(PackColour(green, 1.0f) == PackEngineColour(green, 1.0f));
        CHECK(PackColour(green, 1.0f) == 0xFF00FF00u);

        // The alpha does not move either. Alpha is byte 3, which is the top
        // byte on little-endian, and the top byte of the preset word too.
        for (const float s : { 0.0f, 0.25f, 1.0f }) {
            CHECK((PackColour(red, s) >> 24) == (PackEngineColour(red, s) >> 24));
            CHECK(NearlyEqual(EngineStrengthFrom(PackEngineColour(red, s)), s));
        }

        // Both directions round trip on their own form.
        for (const Rgb c : { red, blue, green, Rgb{ 0xB7, 0x9C, 0x91 }, Rgb{ 1, 2, 3 } }) {
            CHECK(EngineTintFrom(PackEngineColour(c, 1.0f)) == c);
            CHECK(TintFromPacked(PackColour(c, 1.0f)) == c);
        }

        // And the two converters are each other's inverse.
        for (const std::uint32_t preset : { 0xFFB79C91u, 0x30A95452u, 0x00FFFFFFu, 0x7F102030u }) {
            CHECK(EngineToPreset(PresetToEngine(preset)) == preset);
        }
        CHECK(PresetToEngine(0xFFB79C91u) == 0xFF919CB7u);
    }

    {  // Occupied is the strength and nothing else. Every one of these
        // carries real art and only the last two are worn.
        CHECK(!Occupied(MakeLayer("Actors\\Character\\Character Assets\\TintMasks\\SkinTone.dds",
                              Rgb{ 255, 255, 255 }, 0.0f)));
        CHECK(!Occupied(LayerState{}));
        CHECK(Occupied(MakeLayer("Actors\\Character\\Character Assets\\TintMasks\\SkinTone.dds",
                             Rgb{ 0xB7, 0x9C, 0x91 }, 1.0f)));
        CHECK(Occupied(MakeLayer("x.dds", Rgb{ 0, 0, 0 }, 0.05f)));

        CHECK(Occupied(MakeLayer("x.dds", Rgb{ 0, 0, 0 }, 1.0f)));
    }

    {
        CHECK(NearlyEqual(ClampStrength(-1.0f), 0.0f));
        CHECK(NearlyEqual(ClampStrength(0.5f), 0.5f));
        CHECK(NearlyEqual(ClampStrength(3.0f), 1.0f));
    }

    {  // The count a section header shows.
        Snapshot state;
        state.push_back(MakeLayer("a.dds", Rgb{ 1, 2, 3 }, 0.0f));
        state.push_back(MakeLayer("b.dds", Rgb{ 1, 2, 3 }, 0.5f));
        state.push_back(MakeLayer("c.dds", Rgb{ 1, 2, 3 }, 1.0f));
        CHECK(UsedIn(state) == 2);
        CHECK(UsedIn(Snapshot{}) == 0);
    }

    {  // ---- the revert -----------------------------------------------------
        Snapshot before;
        before.push_back(MakeLayer("a.dds", Rgb{ 1, 2, 3 }, 0.5f));
        before.push_back(MakeLayer("b.dds", Rgb{ 4, 5, 6 }, 0.0f));
        before.push_back(MakeLayer("c.dds", Rgb{ 7, 8, 9 }, 1.0f));

        Snapshot after = before;
        CHECK(Differences(before, after).empty());

        after[1].strength = 0.75f;
        const auto one    = Differences(before, after);
        CHECK(one.size() == 1);
        CHECK(one[0] == 1);

        after       = before;
        after[2].tint = Rgb{ 9, 9, 9 };
        CHECK(Differences(before, after).size() == 1);

        // So does a texture change.
        after         = before;
        after[0].texture = "z.dds";
        CHECK(Differences(before, after).size() == 1);

        // A shorter or longer list is a difference on every slot past the overlap, not a crash and not a silent
        // truncation
        Snapshot shorter{ before.begin(), before.begin() + 1 };
        const auto grown = Differences(shorter, before);
        CHECK(grown.size() == 2);
        CHECK(grown[0] == 1);
        CHECK(grown[1] == 2);
        CHECK(Differences(before, shorter).size() == 2);
        CHECK(Differences(Snapshot{}, Snapshot{}).empty());
    }

    {  // ---- the ceiling ----------------------------------------------------
        CHECK(kMaxWornLayers == 15);

        Snapshot state;
        for (std::size_t i = 0; i < 20; ++i) {
            state.push_back(MakeLayer("a.dds", Rgb{ 1, 2, 3 }, 0.0f));
        }
        CHECK(UsedIn(state) == 0);
        CHECK(RemainingLayers(state) == 15);
        CHECK(WithinCeiling(state));

        for (std::size_t i = 0; i < 14; ++i) {
            state[i].strength = 1.0f;
        }
        CHECK(UsedIn(state) == 14);
        CHECK(RemainingLayers(state) == 1);
        CHECK(WithinCeiling(state));
        CHECK(MayWear(state, 19));

        // Exactly at the ceiling: legal to send, but nothing new may go on.
        state[14].strength = 1.0f;
        CHECK(UsedIn(state) == 15);
        CHECK(RemainingLayers(state) == 0);
        CHECK(WithinCeiling(state));
        CHECK(!MayWear(state, 19));

        CHECK(MayWear(state, 0));
        CHECK(MayWear(state, 14));

        // Over the ceiling, which is reachable from a preset or another mod
        // rather than from this page.
        state[15].strength = 1.0f;
        CHECK(UsedIn(state) == 16);
        CHECK(!WithinCeiling(state));
        CHECK(RemainingLayers(state) == 0);
        CHECK(MayWear(state, 15));
        state[15].strength = 0.0f;
        CHECK(WithinCeiling(state));

        // A black layer at full strength counts, because black is a colour.
        Snapshot black;
        black.push_back(MakeLayer("x.dds", Rgb{ 0, 0, 0 }, 1.0f));
        CHECK(UsedIn(black) == 1);
        CHECK(RemainingLayers(black) == 14);

        // An empty list is trivially within, and a bad index does not read out
        // of range.
        CHECK(WithinCeiling(Snapshot{}));
        CHECK(MayWear(Snapshot{}, 0));
        CHECK(MayWear(Snapshot{}, 999));
    }

    {  // ---- what backs the head's tint texture ----------------------------
        CHECK(JudgeTintBacking(false, false) == TintBacking::kNone);
        CHECK(JudgeTintBacking(false, true) == TintBacking::kNone);
        CHECK(JudgeTintBacking(true, false) == TintBacking::kAlias);
        CHECK(JudgeTintBacking(true, true) == TintBacking::kPrivate);
        CHECK(std::string{ TintBackingLabel(TintBacking::kAlias) } ==
              "ALIAS of the tint render target");
        CHECK(std::string{ TintBackingLabel(TintBacking::kPrivate) } == "private");
        CHECK(std::string{ TintBackingLabel(TintBacking::kNone) } == "no backing");
    }

    {
        // structural type is one slot per character with a texture the race fixes, so it takes a colour and nothing
        // else
        for (const auto type : { Type::kLips, Type::kCheeks, Type::kLowerCheeks,
                                 Type::kEyeliner, Type::kUpperEyeSocket,
                                 Type::kLowerEyeSocket, Type::kSkinTone, Type::kFrownLines,
                                 Type::kNose, Type::kChin, Type::kNeck, Type::kForehead }) {
            const auto category = CategoryOf(static_cast<std::uint32_t>(type));
            CHECK(category == Category::kFace);
            CHECK(!AllowsTexture(category));
            CHECK(!AllowsClear(category));
        }
        CHECK(CategoryOf(static_cast<std::uint32_t>(Type::kWarPaint)) == Category::kWarPaint);
        CHECK(CategoryOf(static_cast<std::uint32_t>(Type::kDirt)) == Category::kDirt);
        CHECK(AllowsTexture(Category::kWarPaint));
        CHECK(AllowsClear(Category::kWarPaint));
        CHECK(AllowsTexture(Category::kDirt));
        CHECK(AllowsClear(Category::kDirt));

        // Type 0 is "None" to the race record and no vanilla slot carries it, so it sorts with the unknowns and keeps
        // every control rather than being locked as a face slot on the strength of a guessed name
        CHECK(CategoryOf(0) == Category::kOther);
        CHECK(CategoryOf(99) == Category::kOther);
        CHECK(AllowsTexture(Category::kOther));
        CHECK(AllowsClear(Category::kOther));

        CHECK(kCategories.size() == kCategoryCount);
        for (std::size_t i = 0; i < kCategories.size(); ++i) {
            CHECK(CategoryIndex(kCategories[i].category) == i);
            CHECK(kCategories[i].labelKey[0] == '$');
        }
        CHECK(std::string{ CategoryId(Category::kDirt) } == "dirt");
    }

    {  // The budget has to be legible per section, because a normal
        // character spends most of the fifteen on structural slots before any
        // war paint goes on.
        std::vector<Layer> layers;
        Snapshot           state;
        const auto         add = [&](Type a_type, float a_strength) {
            layers.push_back(Layer{ static_cast<std::uint32_t>(layers.size()),
                                    static_cast<std::uint32_t>(a_type) });
            state.push_back(MakeLayer("x.dds", Rgb{ 10, 20, 30 }, a_strength));
        };
        add(Type::kSkinTone, 1.0f);
        add(Type::kLips, 0.5f);
        add(Type::kNeck, 0.0f);  // present but off
        add(Type::kWarPaint, 1.0f);
        add(Type::kWarPaint, 0.0f);
        add(Type::kDirt, 0.25f);

        CHECK(UsedIn(state) == 4);
        CHECK(UsedIn(state, layers, Category::kFace) == 2);
        CHECK(UsedIn(state, layers, Category::kWarPaint) == 1);
        CHECK(UsedIn(state, layers, Category::kDirt) == 1);
        CHECK(UsedIn(state, layers, Category::kOther) == 0);

        // A layer list shorter than the snapshot counts the tail as unknown
        // rather than dropping it, so no worn layer ever falls out of the total.
        std::vector<Layer> shortList{ layers.front() };
        CHECK(UsedIn(state, shortList, Category::kFace) == 1);
        CHECK(UsedIn(state, shortList, Category::kOther) == 3);
    }

    {  // The round-fourteen skull, replayed. The look was captured against a
        const auto warpaint = static_cast<std::uint32_t>(Type::kWarPaint);
        const auto freckles = static_cast<std::uint32_t>(Type::kFreckles);
        const auto skintone = static_cast<std::uint32_t>(Type::kSkinTone);
        const auto eyeliner = static_cast<std::uint32_t>(Type::kEyeliner);

        std::vector<Layer> layers;
        auto               addLayer = [&](std::uint32_t a_type) {
            layers.push_back(Layer{ static_cast<std::uint32_t>(layers.size()), a_type });
        };
        addLayer(skintone);
        addLayer(freckles);
        addLayer(warpaint);
        addLayer(warpaint);
        addLayer(warpaint);
        addLayer(eyeliner);

        Snapshot live;
        live.push_back(MakeLayer("Tintmasks\\SkinTone.dds", Rgb{ 200, 180, 170 }, 1.0f));
        live.push_back(MakeLayer("Tintmasks\\Freckles.dds", Rgb{ 90, 60, 50 }, 0.0f));
        live.push_back(MakeLayer("CO 3\\StrangersPaint.dds", Rgb{ 10, 10, 10 }, 0.8f));
        live.push_back(MakeLayer("Tintmasks\\Blank.dds", Rgb{ 255, 255, 255 }, 0.0f));
        live.push_back(MakeLayer("Tintmasks\\Blank.dds", Rgb{ 255, 255, 255 }, 0.0f));
        live.push_back(MakeLayer("Tintmasks\\Eyeliner01.dds", Rgb{ 0, 0, 0 }, 0.0f));

        std::vector<bool> claimed(live.size(), false);

        const auto skull =
            MakeLayer("CO 3\\56 Head 2 F M.dds", Rgb{ 255, 255, 255 }, 0.388f);

        const auto slot = MatchSlot(1, warpaint, skull, layers, live, claimed);
        CHECK(slot == 3);
        CHECK(!Occupied(live[slot]));
        claimed[slot] = true;

        const auto second =
            MakeLayer("CO 3\\OtherPaint.dds", Rgb{ 0, 0, 0 }, 1.0f);
        const auto slot2 = MatchSlot(1, warpaint, second, layers, live, claimed);
        CHECK(slot2 == 4);
        claimed[slot2] = true;

        // A third paint finds every canvas claimed or worn: honest kNoSlot,
        // never the stranger's slot 2.
        const auto third = MakeLayer("CO 3\\Third.dds", Rgb{ 0, 0, 0 }, 1.0f);
        CHECK(MatchSlot(1, warpaint, third, layers, live, claimed) == kNoSlot);

        Snapshot after = live;
        after[3]       = skull;
        std::vector<bool> fresh(live.size(), false);
        const auto        reapply =
            MakeLayer("co 3/56 head 2 f m.dds", Rgb{ 255, 255, 255 }, 0.388f);
        CHECK(MatchSlot(1, warpaint, reapply, layers, after, fresh) == 3);

        const auto liner = MakeLayer("Tintmasks\\Eyeliner01.dds", Rgb{ 20, 20, 20 }, 0.7f);
        CHECK(MatchSlot(30, eyeliner, liner, layers, live, fresh) == 5);
        LayerState colourOnly{};
        colourOnly.tint     = Rgb{ 1, 2, 3 };
        colourOnly.strength = 1.0f;
        CHECK(MatchSlot(0, skintone, colourOnly, layers, live, fresh) == 0);

        // Colour-only capture of a multi-slot type keeps the old index rule:
        // index in range and type matching writes there, anything else skips.
        CHECK(MatchSlot(2, warpaint, colourOnly, layers, live, fresh) == 2);
        CHECK(MatchSlot(1, warpaint, colourOnly, layers, live, fresh) == kNoSlot);

        // Path compare: separators and case fold, lengths do not.
        CHECK(SameTexturePath("A\\b/C.dds", "a/B\\c.dds"));
        CHECK(!SameTexturePath("a.dds", "ab.dds"));
    }

    {
        const auto warpaint = static_cast<std::uint32_t>(Type::kWarPaint);
        const auto freckles = static_cast<std::uint32_t>(Type::kFreckles);
        const auto skintone = static_cast<std::uint32_t>(Type::kSkinTone);

        std::vector<Layer> layers;
        auto               addLayer = [&](std::uint32_t a_type) {
            layers.push_back(Layer{ static_cast<std::uint32_t>(layers.size()), a_type });
        };
        addLayer(skintone);
        addLayer(freckles);  // the reshaped slot, and the paint is on it
        addLayer(warpaint);
        addLayer(warpaint);

        Snapshot live;
        live.push_back(MakeLayer("Tintmasks\\SkinTone.dds", Rgb{ 200, 180, 170 }, 1.0f));
        live.push_back(
            MakeLayer("CO 3\\56 Head 2 F M.dds", Rgb{ 255, 255, 255 }, 0.388f));
        live.push_back(MakeLayer("Makeup\\Makeup_009.dds", Rgb{ 102, 75, 75 }, 0.0f));
        live.push_back(MakeLayer("Tintmasks\\Blank.dds", Rgb{ 255, 255, 255 }, 0.0f));

        const auto        paint =
            MakeLayer("CO 3\\56 Head 2 F M.dds", Rgb{ 255, 255, 255 }, 0.388f);
        std::vector<bool> claimed(live.size(), false);
        CHECK(MatchSlot(11, warpaint, paint, layers, live, claimed) == 1);

        std::vector<bool> taken(live.size(), false);
        taken[1] = true;
        CHECK(MatchSlot(11, warpaint, paint, layers, live, taken) == 2);

        Snapshot both = live;
        both[3]       = paint;
        std::vector<bool> fresh(live.size(), false);
        CHECK(MatchSlot(11, warpaint, paint, layers, both, fresh) == 3);
    }

    {  // Whose texture is on the head's tint slot
        CHECK(IsLiveFaceBake("Player face tint"));
        CHECK(IsLiveFaceBake(kLiveFaceBakeName));
        CHECK(!IsLiveFaceBake("Textures\\CharGen\\Exported\\FR_Umbrael 17.dds"));
        CHECK(!IsLiveFaceBake(""));
        CHECK(!IsLiveFaceBake("player face tint"));
        CHECK(!IsLiveFaceBake("Player face tint 2"));
        CHECK(IsChargenExport("Textures\\CharGen\\Exported\\FR_Umbrael 19.dds"));
        CHECK(IsChargenExport("textures\\chargen\\exported\\anything.dds"));
        CHECK(IsChargenExport("Textures/CharGen/Exported/FR_Nord 3.dds"));
        CHECK(!IsChargenExport("Textures\\Actors\\Character\\Female\\femalehead_d.dds"));
        CHECK(!IsChargenExport("Player face tint"));
        CHECK(!IsChargenExport("chargen\\exported"));  // the folder, no file under it
        CHECK(!IsChargenExport(""));
        CHECK(!IsLiveFaceBake("Player face"));
    }

    {  // Which export is this character's face, and which is somebody's residue
        CHECK(NamesTheSameExport("Textures\\CharGen\\Exported\\FR_Almalexia.dds",
                                 "Textures\\CharGen\\Exported\\FR_Almalexia.dds"));
        // Case and slash fold, because the bound name comes off the engine and
        // the held one is built by PathFor, and they need not agree.
        CHECK(NamesTheSameExport("textures/chargen/exported/fr_almalexia.dds",
                                 "Textures\\CharGen\\Exported\\FR_Almalexia.dds"));
        CHECK(!NamesTheSameExport("Textures\\CharGen\\Exported\\FR_Umbrael 19.dds",
                                  "Textures\\CharGen\\Exported\\FR_Almalexia.dds"));
        // A prefix is not a match. 'FR_Alma' must not spare 'FR_Almalexia'.
        CHECK(!NamesTheSameExport("Textures\\CharGen\\Exported\\FR_Alma.dds",
                                  "Textures\\CharGen\\Exported\\FR_Almalexia.dds"));
        // Nothing held, and nothing bound, are both "not this character's".
        CHECK(!NamesTheSameExport("Textures\\CharGen\\Exported\\FR_Almalexia.dds", ""));
        CHECK(!NamesTheSameExport("", "Textures\\CharGen\\Exported\\FR_Almalexia.dds"));
        CHECK(!NamesTheSameExport("", ""));
    }

    {  // The four answers the head's tint slot can give
        CHECK(JudgeFaceTint(true, "") == FaceTintVerdict::kCompositeGone);
        // And not when there is no head. Same empty string, different answer,
        // which is exactly the pair that was conflated.
        CHECK(JudgeFaceTint(false, "") == FaceTintVerdict::kNoHead);
        CHECK(JudgeFaceTint(false, "Player face tint") == FaceTintVerdict::kNoHead);
        CHECK(JudgeFaceTint(true, "Player face tint") == FaceTintVerdict::kOurs);
        CHECK(JudgeFaceTint(true, kLiveFaceBakeName) == FaceTintVerdict::kOurs);
        CHECK(JudgeFaceTint(true, "Textures\\CharGen\\Exported\\FR_Umbrael 17.dds") ==
              FaceTintVerdict::kPresetFace);
        // A near miss is displaced, never ours. A stand-down that reads a near
        // miss as ours is silent, which is the worst shape this can take.
        CHECK(JudgeFaceTint(true, "player face tint") == FaceTintVerdict::kDisplaced);
        CHECK(JudgeFaceTint(true, "Player face tint 2") == FaceTintVerdict::kDisplaced);
        CHECK(JudgeFaceTint(true, "Textures\\Actors\\Character\\femalehead_d.dds") ==
              FaceTintVerdict::kDisplaced);
    }

    {  // The face watch's schedule, which is a window and not a look count
        CHECK(FaceWatchWindowMs(kFaceWriteFirstLookMs) == 6000);
        CHECK(FaceWatchWindowMs(kFaceBuildFirstLookMs) == 6000);
        CHECK(kFaceWriteFirstLookMs <= 1000);
        CHECK(kFaceBuildFirstLookMs <= 1000);
        CHECK(kFaceLookSpacingMs <= 1000);
        CHECK(kFaceLookCount > 3);
        CHECK(kFaceWatchQuietAfterApplyMs > FaceWatchWindowMs(kFaceWriteFirstLookMs));
        CHECK(kFaceWatchQuietAfterApplyMs > FaceWatchWindowMs(kFaceBuildFirstLookMs));
    }

    // ---- what path a layer's mask should hold -------------------------------
    {
        LayerState none;
        CHECK(WirePath(none).empty());
        none.hasTexture = true;
        CHECK(WirePath(none).empty());  // flag set, path still empty

        LayerState plain;
        plain.hasTexture = true;
        plain.texture    = "textures\\actors\\character\\makeup\\rose.dds";
        CHECK(WirePath(plain) == plain.texture);

        // Moved, and the answer is the baked file rather than the art.
        LayerState moved = plain;
        moved.transform.offsetX = 0.25f;
        const auto wire         = WirePath(moved);
        CHECK(wire != moved.texture);
        CHECK(OS::OverlayTransform::IsBakedPath(wire));
        CHECK(wire == OS::OverlayTransform::BakedPath(moved.texture, moved.transform));

        CHECK(wire == OS::OverlayPlan::WirePath([&] {
                  OS::OverlayPlan::LayerState ovl;
                  ovl.hasTexture = true;
                  ovl.texture    = moved.texture;
                  ovl.transform  = moved.transform;
                  return ovl;
              }()));

        LayerState scaled = plain;
        scaled.transform.scale = 2.0f;
        LayerState turned      = plain;
        turned.transform.rotationDeg = 90.0f;
        LayerState up                = plain;
        up.transform.offsetY         = -0.5f;
        CHECK(WirePath(scaled) != wire);
        CHECK(WirePath(turned) != wire);
        CHECK(WirePath(up) != wire);
        CHECK(WirePath(scaled) != WirePath(turned));

        Snapshot before{ plain };
        Snapshot after{ moved };
        CHECK(Differences(before, after).size() == 1);
        CHECK(Differences(before, before).empty());

        CHECK(!AllowsTexture(Category::kFace));
        CHECK(AllowsTexture(Category::kWarPaint));
        CHECK(AllowsTexture(Category::kDirt));
        CHECK(AllowsTexture(Category::kOther));
    }

    {  // The face-carried plan: everything the look wears goes in except
        struct Captured {
            std::uint32_t index;
            std::uint32_t type;
            LayerState    state;
        };
        const auto warpaint = static_cast<std::uint32_t>(Type::kWarPaint);
        const auto dirt     = static_cast<std::uint32_t>(Type::kDirt);
        const auto skintone = static_cast<std::uint32_t>(Type::kSkinTone);
        const auto lips     = static_cast<std::uint32_t>(Type::kLips);

        std::vector<Layer> layers;
        auto               addLayer = [&](std::uint32_t a_type) {
            layers.push_back(Layer{ static_cast<std::uint32_t>(layers.size()), a_type });
        };
        addLayer(skintone);
        addLayer(warpaint);  // the previous look's marking, worn
        addLayer(warpaint);  // a free canvas
        addLayer(dirt);      // race art, unworn
        addLayer(lips);      // the race's lips mask, worn by the previous look

        Snapshot live;
        live.push_back(MakeLayer("Tintmasks\\SkinTone.dds", Rgb{ 200, 180, 170 }, 1.0f));
        live.push_back(MakeLayer("CO 3\\Stranger.dds", Rgb{ 10, 10, 10 }, 0.9f));
        live.push_back(MakeLayer("Makeup\\Default.dds", Rgb{ 255, 255, 255 }, 0.0f));
        live.push_back(MakeLayer("Tintmasks\\Dirt01.dds", Rgb{ 90, 70, 50 }, 0.0f));
        live.push_back(MakeLayer("Tintmasks\\FemaleHeadNord_Lips.dds", Rgb{ 60, 30, 40 }, 0.8f));

        {  // The look brings a war paint, a dirt tone and its lips beside its
            std::vector<Captured> captured;
            captured.push_back({ 0, skintone,
                                 MakeLayer("", Rgb{ 1, 2, 3 }, 1.0f) });
            captured.push_back({ 1, warpaint,
                                 MakeLayer("CO 3\\A.dds", Rgb{ 255, 0, 0 }, 0.5f) });
            LayerState dirtTone{};
            dirtTone.tint     = Rgb{ 80, 60, 40 };
            dirtTone.strength = 0.4f;
            captured.push_back({ 3, dirt, dirtTone });
            captured.push_back({ 6, lips,
                                 MakeLayer("!COR\\TintMasks\\femaleheadnord_lips.dds",
                                           Rgb{ 0x78, 0x48, 0x61 }, 0.73f) });

            const auto plan = PlanFaceCarried(captured, layers, live);
            CHECK(plan.written == 3);   // the war paint, the dirt and the lips
            CHECK(plan.kept == 1);      // the skin tone stays the preset's
            CHECK(plan.cleared == 1);   // the stranger's marking goes
            CHECK(plan.skipped == 0);
            // The skin tone slot is byte-for-byte the live one.
            CHECK(plan.target[0].texture == live[0].texture);
            CHECK(NearlyEqual(plan.target[0].strength, live[0].strength));
            CHECK(plan.target[0].tint == live[0].tint);
            // The payload landed on the free canvas, not the worn one.
            CHECK(plan.target[2].texture == "CO 3\\A.dds");
            CHECK(NearlyEqual(plan.target[2].strength, 0.5f));
            // The stranger's slot is emptied, texture released to the race.
            CHECK(!plan.target[1].hasTexture);
            CHECK(NearlyEqual(plan.target[1].strength, 0.0f));
            // A colour-only capture keeps the slot's own art.
            CHECK(plan.target[3].hasTexture);
            CHECK(plan.target[3].texture == "Tintmasks\\Dirt01.dds");
            CHECK(NearlyEqual(plan.target[3].strength, 0.4f));
            CHECK(plan.target[4].texture == "!COR\\TintMasks\\femaleheadnord_lips.dds");
            CHECK(plan.target[4].tint == (Rgb{ 0x78, 0x48, 0x61 }));
            CHECK(NearlyEqual(plan.target[4].strength, 0.73f));
            // Every touched slot is named for the write, and only those.
            CHECK(plan.indices.size() == 4);
        }

        {  // A capture held at zero strength writes nothing and resurrects
            std::vector<Captured> captured;
            captured.push_back({ 1, warpaint,
                                 MakeLayer("CO 3\\Stranger.dds", Rgb{ 10, 10, 10 }, 0.0f) });
            const auto plan = PlanFaceCarried(captured, layers, live);
            CHECK(plan.written == 0);
            CHECK(plan.cleared == 4);  // stranger, canvas art, dirt art, lips
            CHECK(!plan.target[1].hasTexture);
            CHECK(!plan.target[2].hasTexture);
            CHECK(!plan.target[3].hasTexture);
            CHECK(!plan.target[4].hasTexture);
            CHECK(NearlyEqual(plan.target[4].strength, 0.0f));
            CHECK(plan.target[0].hasTexture);
            CHECK(NearlyEqual(plan.target[0].strength, 1.0f));
        }

        {  // A reapply of the paint already worn claims its own slot: updated in
            // place, never cleared-and-elsewhere. The unclaimed canvas, dirt
            // art and lips are released.
            std::vector<Captured> captured;
            captured.push_back({ 1, warpaint,
                                 MakeLayer("co 3/stranger.dds", Rgb{ 0, 255, 0 }, 0.7f) });
            const auto plan = PlanFaceCarried(captured, layers, live);
            CHECK(plan.written == 1);
            CHECK(plan.cleared == 3);
            CHECK(plan.target[1].tint == (Rgb{ 0, 255, 0 }));
            CHECK(NearlyEqual(plan.target[1].strength, 0.7f));
            CHECK(plan.indices.size() == 4);
        }

        {  // More payloads than canvases: the honest skip, and the count says so.
            std::vector<Captured> captured;
            captured.push_back({ 1, warpaint,
                                 MakeLayer("CO 3\\A.dds", Rgb{ 255, 0, 0 }, 0.5f) });
            captured.push_back({ 2, warpaint,
                                 MakeLayer("CO 3\\B.dds", Rgb{ 0, 0, 255 }, 0.5f) });
            captured.push_back({ 3, warpaint,
                                 MakeLayer("CO 3\\C.dds", Rgb{ 0, 255, 255 }, 0.5f) });
            const auto plan = PlanFaceCarried(captured, layers, live);
            CHECK(plan.written == 1);
            CHECK(plan.skipped == 2);
            CHECK(plan.cleared == 3);
        }

        {  // The 'NORD 3' shape: a look that wears nothing beyond its tone
            std::vector<Captured> captured;
            captured.push_back({ 0, skintone,
                                 MakeLayer("", Rgb{ 200, 180, 170 }, 1.0f) });
            const auto plan = PlanFaceCarried(captured, layers, live);
            CHECK(plan.written == 0);
            CHECK(plan.kept == 1);
            CHECK(plan.cleared == 4);
            CHECK(plan.target[0].hasTexture);         // the tone stands
            CHECK(!plan.target[4].hasTexture);        // the lips do not
            CHECK(plan.indices.size() == 4);
        }

        {  // The restore shape: a restore after a load replaces the list, so a
            std::vector<Layer> loaded;
            auto               addLoaded = [&](std::uint32_t a_type) {
                loaded.push_back(Layer{ static_cast<std::uint32_t>(loaded.size()), a_type });
            };
            addLoaded(skintone);
            addLoaded(lips);
            for (int i = 0; i < 8; ++i) {
                addLoaded(warpaint);  // slots 2..9
            }
            Snapshot afterLoad;
            afterLoad.push_back(MakeLayer("Tintmasks\\SkinTone.dds", Rgb{ 244, 244, 244 }, 1.0f));
            afterLoad.push_back(MakeLayer("Tintmasks\\FemaleHeadNord_Lips.dds", Rgb{ 9, 9, 9 }, 0.38f));
            afterLoad.push_back(MakeLayer("Tintmasks\\WarPaint_01.dds", Rgb{ 1, 1, 1 }, 1.0f));
            afterLoad.push_back(MakeLayer("Tintmasks\\WarPaint_02.dds", Rgb{ 1, 1, 1 }, 1.0f));
            afterLoad.push_back(MakeLayer("Tintmasks\\WarPaint_03.dds", Rgb{ 1, 1, 1 }, 0.4f));
            afterLoad.push_back(MakeLayer("Tintmasks\\WarPaint_04.dds", Rgb{ 1, 1, 1 }, 0.0f));
            afterLoad.push_back(MakeLayer("Tintmasks\\WarPaint_05.dds", Rgb{ 1, 1, 1 }, 1.0f));
            afterLoad.push_back(MakeLayer("Tintmasks\\WarPaint_06.dds", Rgb{ 1, 1, 1 }, 1.0f));
            afterLoad.push_back(MakeLayer("Tintmasks\\WarPaint_07.dds", Rgb{ 1, 1, 1 }, 0.0f));
            afterLoad.push_back(MakeLayer("Tintmasks\\WarPaint_08.dds", Rgb{ 1, 1, 1 }, 1.0f));

            std::vector<Captured> record;
            record.push_back({ 0, skintone, MakeLayer("", Rgb{ 244, 244, 244 }, 1.0f) });
            record.push_back({ 1, lips,
                               MakeLayer("Tintmasks\\FemaleHeadNord_Lips.dds", Rgb{ 90, 20, 30 }, 0.38f) });
            const char* const art[] = { "YMMP\\A.dds", "YMMP\\B.dds", "FMS\\C.dds",
                                        "FMS\\D.dds",  "Kor\\E.dds",  "Kor\\F.dds" };
            for (std::uint32_t i = 0; i < 6; ++i) {
                record.push_back({ 2 + i, warpaint,
                                   MakeLayer(art[i], Rgb{ static_cast<std::uint8_t>(10 * i), 0, 0 }, 1.0f) });
            }

            {  // The look-apply rule is unchanged: a worn slot may be a
                // stranger's, so only the two free canvases take a payload.
                const auto plan = PlanFaceCarried(record, loaded, afterLoad);
                CHECK(plan.written == 3);  // the lips and two war paints
                CHECK(plan.skipped == 4);
            }
            {  // The restore takes each layer back to its own index.
                const auto plan =
                    PlanFaceCarried(record, loaded, afterLoad, Slots::kReplaceWorn);
                CHECK(plan.written == 7);
                CHECK(plan.skipped == 0);
                CHECK(plan.kept == 1);
                CHECK(plan.cleared == 2);  // slots 8 and 9 hold nothing of his
                for (std::size_t i = 0; i < 6; ++i) {
                    CHECK(plan.target[2 + i].texture == art[i]);
                    CHECK(NearlyEqual(plan.target[2 + i].strength, 1.0f));
                }
                CHECK(plan.target[1].tint == (Rgb{ 90, 20, 30 }));
                CHECK(NearlyEqual(plan.target[9].strength, 0.0f));
                CHECK(plan.target[0].texture == afterLoad[0].texture);
            }
            {  // A texture already worn somewhere is that layer's home, and it
                // is settled before anybody falls back to an index, so an
                // earlier entry cannot take a later entry's slot by number.
                Snapshot moved = afterLoad;
                moved[2]       = MakeLayer("ymmp/b.dds", Rgb{ 5, 5, 5 }, 1.0f);  // B sits where A was captured
                const auto plan = PlanFaceCarried(record, loaded, moved, Slots::kReplaceWorn);
                CHECK(plan.skipped == 0);
                CHECK(plan.written == 7);
                CHECK(plan.target[2].texture == "YMMP\\B.dds");
                // A lost its index to B's texture claim and took B's vacated
                // index or a free canvas, never nothing.
                bool aLanded = false;
                for (std::size_t i = 2; i < plan.target.size(); ++i) {
                    aLanded = aLanded || plan.target[i].texture == "YMMP\\A.dds";
                }
                CHECK(aLanded);
            }
            {  // More layers than the race has canvases is still an honest skip.
                std::vector<Captured> tooMany = record;
                for (std::uint32_t i = 0; i < 4; ++i) {
                    tooMany.push_back({ 20 + i, warpaint,
                                        MakeLayer("Extra\\X.dds", Rgb{ 0, 0, static_cast<std::uint8_t>(i) }, 1.0f) });
                }
                // Four more distinct payloads would need four more textures;
                // give them their own.
                tooMany[8].state.texture  = "Extra\\X1.dds";
                tooMany[9].state.texture  = "Extra\\X2.dds";
                tooMany[10].state.texture = "Extra\\X3.dds";
                tooMany[11].state.texture = "Extra\\X4.dds";
                const auto plan =
                    PlanFaceCarried(tooMany, loaded, afterLoad, Slots::kReplaceWorn);
                CHECK(plan.written == 9);  // the lips and all eight canvases
                CHECK(plan.skipped == 2);
            }
        }

        {  // A restore that could not land everything never shrinks the record.
            // Same log, 52 ms later: "the record re-synced from the live list
            // (5 worn entries)", down from 14, and the next save carried five.
            CHECK(BanksALoss(9, 14, 5));
            CHECK(!BanksALoss(0, 14, 5));
            CHECK(!BanksALoss(9, 14, 14));  // everything is on the face after all
            CHECK(!BanksALoss(9, 14, 15));
        }
    }

    {  // ---- the saved tint layers, the third copy --------
        Snapshot live;
        live.push_back(MakeLayer("skintone.dds", Rgb{ 167, 134, 122 }, 1.0f));
        live.push_back(MakeLayer("56 Head 2 F M.dds", Rgb{ 255, 255, 255 }, 0.388f));
        live.push_back(MakeLayer("Makeup_010.dds", Rgb{ 10, 20, 30 }, 0.0f));
        live.push_back(MakeLayer("stranger.dds", Rgb{ 1, 2, 3 }, 0.5f));
        live.push_back(MakeLayer("Makeup_015.dds", Rgb{ 0, 0, 0 }, 1.0f));
        const std::vector<int> indices{ 0, 11, 13, kNoTintIndex, 14 };
        const auto             plan = PlanSavedLayers(live, indices);
        CHECK(plan.size() == 4);
        CHECK(plan[0].tintIndex == 0 && NearlyEqual(plan[0].strength, 1.0f));
        CHECK(plan[1].tintIndex == 11 && plan[1].tint.r == 255 &&
              NearlyEqual(plan[1].strength, 0.388f));
        CHECK(InterpolationOf(plan[1].strength) == 39);
        CHECK(plan[2].tintIndex == 13 && NearlyEqual(plan[2].strength, 0.0f));
        CHECK(InterpolationOf(plan[2].strength) == 0);
        CHECK(plan[3].tintIndex == 14 && InterpolationOf(plan[3].strength) == 100);
        CHECK(InterpolationOf(0.333f) == 33);
        CHECK(InterpolationOf(1.7f) == 100);
        CHECK(InterpolationOf(-0.2f) == 0);
        // A live list longer than the race's index table stops at the table.
        const std::vector<int> shorter{ 0, 11 };
        CHECK(PlanSavedLayers(live, shorter).size() == 2);
    }

    {  // ---- the skin tone slot by its file name ----
        CHECK(IsSkinToneTexture("Actors\\Character\\Character Assets\\TintMasks\\SkinTone.dds"));
        CHECK(IsSkinToneTexture("actors/character/character assets/tintmasks/skintone.dds"));
        CHECK(IsSkinToneTexture("SkinTone.dds"));
        CHECK(!IsSkinToneTexture("!COR\\TintMasks\\femaleheadnord_lips.dds"));
        CHECK(!IsSkinToneTexture("Actors\\Character\\MySkinTone.dds"));
        CHECK(!IsSkinToneTexture("tone.dds"));
        CHECK(!IsSkinToneTexture(""));
    }

    {  // ---- the worn-set watch reads a change by content ----
        const auto slot = [](std::uint32_t a_index, std::uint8_t a_alpha, const char* a_texture,
                             bool a_tone = false) {
            WornSlot s;
            s.index   = a_index;
            s.alpha   = a_alpha;
            s.texture = a_texture;
            s.tone    = a_tone;
            return s;
        };
        WornSet before;
        before.size  = 108;
        before.slots = { slot(0, 167, "SkinTone.dds", true), slot(11, 99, "56 Head 2 F M.dds"),
                         slot(13, 85, "Makeup_010.dds") };
        CHECK(ClassifyWornChange(before, before) == WornChange::kNone);
        CHECK(WornSlotsChanged(before, before) == 0);
        // one slider tick: one slot's strength
        WornSet oneAlpha = before;
        oneAlpha.slots[1].alpha = 100;
        CHECK(ClassifyWornChange(before, oneAlpha) == WornChange::kSingle);
        WornSet oneArt = before;
        oneArt.slots[2].texture = "Makeup_011.dds";
        CHECK(ClassifyWornChange(before, oneArt) == WornChange::kSingle);
        WornSet spelled = before;
        spelled.slots[2].texture = "MAKEUP_010.DDS";
        CHECK(ClassifyWornChange(before, spelled) == WornChange::kNone);
        // a slot switched off is one slot
        WornSet oneOff = before;
        oneOff.slots.pop_back();
        CHECK(ClassifyWornChange(before, oneOff) == WornChange::kSingle);
        // the tone dragged in RaceMenu is one slot too
        WornSet toneDrag = before;
        toneDrag.slots[0].alpha = 255;
        CHECK(ClassifyWornChange(before, toneDrag) == WornChange::kSingle);
        // the 03:44:49 replay: the Nord's four over Umbrael's, in one tick
        WornSet replay;
        replay.size  = 108;
        replay.slots = { slot(0, 255, "SkinTone.dds", true), slot(1, 107, "MaleUpperEyeSocket.dds"),
                         slot(2, 96, "MaleLowerEyeSocket.dds"), slot(6, 48, "MaleHeadNord_Lips.dds") };
        CHECK(ClassifyWornChange(before, replay) == WornChange::kWholesale);
        CHECK(WornSlotsChanged(before, replay) == 6);
        // a list whose length moved was rebuilt, whatever it wears
        WornSet rebuilt = before;
        rebuilt.size    = 34;
        CHECK(ClassifyWornChange(before, rebuilt) == WornChange::kWholesale);

        WornSet closeEdge;
        closeEdge.size  = 34;
        closeEdge.slots = { slot(0, 255, "SkinTone.dds", true), slot(1, 107, "a.dds"),
                            slot(2, 96, "b.dds"), slot(6, 48, "c.dds") };
        CHECK(SameWornSet(closeEdge, replay));
        WornSet toneMoved = closeEdge;
        toneMoved.slots[0].alpha = 167;  // the held tone re-asserted at the close edge
        CHECK(SameWornSet(toneMoved, replay));
        WornSet strengthOff = replay;
        strengthOff.slots[3].alpha = 49;
        CHECK(!SameWornSet(closeEdge, strengthOff));
        WornSet extra = replay;
        extra.slots.push_back(slot(7, 10, "d.dds"));
        CHECK(!SameWornSet(closeEdge, extra));
        WornSet fewer = replay;
        fewer.slots.pop_back();
        CHECK(!SameWornSet(closeEdge, fewer));
        WornSet shuffled;
        shuffled.size  = 108;
        shuffled.slots = { slot(6, 48, "c.dds"), slot(2, 96, "b.dds"), slot(1, 107, "a.dds"),
                           slot(0, 255, "SkinTone.dds", true) };
        CHECK(SameWornSet(closeEdge, shuffled));

        WornSet cameIn;
        cameIn.size  = 33;
        cameIn.slots = { slot(0, 255, "Actors\\Character\\Character Assets\\TintMasks\\SkinTone.dds", true),
                         slot(6, 96, "Actors\\Character\\TintMasks\\Lips.dds"),
                         slot(11, 255, "Actors\\Pack\\Eyeliner 02.dds") };
        CHECK(!VisitChangedMakeup(cameIn, cameIn));
        WornSet tattooAdded = cameIn;
        tattooAdded.slots.push_back(slot(12, 255, "Actors\\Pack\\Tattoo 4.dds"));
        CHECK(VisitChangedMakeup(cameIn, tattooAdded));
        CHECK(VisitChangedMakeup(tattooAdded, cameIn));  // and one taken off
        WornSet artSwapped = cameIn;
        artSwapped.slots[2].texture = "Actors\\Pack\\Eyeliner 11.dds";
        CHECK(VisitChangedMakeup(cameIn, artSwapped));    // same slot, same strength, other art
        WornSet strengthMoved = cameIn;
        strengthMoved.slots[1].alpha = 97;
        CHECK(VisitChangedMakeup(cameIn, strengthMoved));
        WornSet moved = cameIn;
        moved.slots[2].index = 19;                        // the same layer on another slot
        CHECK(!VisitChangedMakeup(cameIn, moved));
        WornSet relisted = cameIn;
        relisted.size = 108;                              // a rebuilt list wearing the same face
        CHECK(!VisitChangedMakeup(cameIn, relisted));
        WornSet respelled = cameIn;
        respelled.slots[2].texture = "textures/actors/pack/EYELINER 02.DDS";
        CHECK(!VisitChangedMakeup(cameIn, respelled));    // one file, spelled the engine's way
        WornSet toneHeld = cameIn;
        toneHeld.slots[0].alpha = 167;                    // the close edge re-asserts a held tone
        CHECK(!VisitChangedMakeup(cameIn, toneHeld));
        WornSet twice = cameIn;
        twice.slots.push_back(slot(12, 255, "Actors\\Pack\\Eyeliner 02.dds"));
        CHECK(VisitChangedMakeup(cameIn, twice));         // the same art worn twice is not once
        WornSet bareA;
        bareA.size  = 108;
        bareA.slots = { slot(0, 255, "SkinTone.dds", true) };
        WornSet bareB;
        bareB.size = 34;
        CHECK(SameWornSet(bareA, bareB));

        CHECK(JudgeEditorChange(true, WornChange::kWholesale, false, false) == EditorVerdict::kInit);
        CHECK(JudgeEditorChange(true, WornChange::kSingle, true, true) == EditorVerdict::kInit);
        CHECK(JudgeEditorChange(false, WornChange::kNone, true, true) == EditorVerdict::kNothing);
        CHECK(JudgeEditorChange(true, WornChange::kNone, true, true) == EditorVerdict::kNothing);
        CHECK(JudgeEditorChange(false, WornChange::kSingle, true, true) == EditorVerdict::kUsersSlot);
        CHECK(JudgeEditorChange(false, WornChange::kWholesale, true, true) == EditorVerdict::kReplay);
        CHECK(JudgeEditorChange(false, WornChange::kWholesale, true, false) ==
              EditorVerdict::kUsersWholesale);
        CHECK(JudgeEditorChange(false, WornChange::kWholesale, false, false) ==
              EditorVerdict::kUnknownWholesale);
        // a match claimed with no copy on record is no match
        CHECK(JudgeEditorChange(false, WornChange::kWholesale, false, true) ==
              EditorVerdict::kUnknownWholesale);
    }

    {  // ---- the list is rebuilt to the race's slots after a switch ----
        // The engine's editor init rebuilds the live list from the race; the apply path never did, so a race-switching
        // apply kept the old race's list all session
        CHECK(NeedsRaceRebuild(true, 108, 108));
        CHECK(NeedsRaceRebuild(true, 34, 34));
        CHECK(NeedsRaceRebuild(false, 108, 34));
        CHECK(NeedsRaceRebuild(false, 34, 0));
        CHECK(!NeedsRaceRebuild(false, 108, 108));
        CHECK(!NeedsRaceRebuild(false, 0, 34));
        CHECK(!NeedsRaceRebuild(true, 0, 34));
    }

    {  // ---- which foreign change names RaceMenu's copy ----
        CHECK(RemembersAsCopy(WornChange::kWholesale, 108, true, false));
        CHECK(RemembersAsCopy(WornChange::kWholesale, 108, false, true));
        CHECK(!RemembersAsCopy(WornChange::kWholesale, 108, false, false));
        CHECK(!RemembersAsCopy(WornChange::kSingle, 108, true, true));
        CHECK(!RemembersAsCopy(WornChange::kNone, 108, true, true));
        CHECK(!RemembersAsCopy(WornChange::kWholesale, 0, true, true));
    }

    if (g_failures == 0) {
        std::printf("MakeupPlanTests OK\n");
        return 0;
    }
    std::printf("MakeupPlanTests: %d failure(s)\n", g_failures);
    return 1;
}
