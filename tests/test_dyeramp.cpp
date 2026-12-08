#include "../src/DyeRamp.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#define CHECK(x)                                                              \
    do {                                                                      \
        if (!(x)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x);          \
            std::exit(1);                                                     \
        }                                                                     \
    } while (0)

namespace {
    [[nodiscard]] bool Near(float a, float b) { return (a - b) < 0.002f && (b - a) < 0.002f; }
}

int main() {
    using namespace OS::DyeRamp;

    {  // Strength 0 collapses the ramp onto the first stop, which is flat.
        // This is what keeps the slider meaningful on a special dye instead of
        // undefined: 0 is the plain colour, 255 is the full two-stop ramp.
        CHECK(Near(NarrowStop(0.2f, 0.9f, 0), 0.2f));
        CHECK(Near(NarrowStop(0.9f, 0.2f, 0), 0.9f));
    }
    {  // Strength 255 reaches the second stop exactly.
        CHECK(Near(NarrowStop(0.2f, 0.9f, 255), 0.9f));
    }
    {  // Halfway is halfway.
        CHECK(Near(NarrowStop(0.0f, 1.0f, 128), 0.502f));
    }
    {  // Two equal stops are flat at every strength, so a dye authored with
        // hex2 == hex behaves exactly like one authored without hex2 at all.
        for (int s = 0; s <= 255; ++s) {
            CHECK(Near(NarrowStop(0.4f, 0.4f, static_cast<std::uint8_t>(s)), 0.4f));
        }
    }
    {  // The byte overload is what the paint path actually calls, and it must
        CHECK(NarrowStopByte(0x20, 0xC0, 0) == 0x20);
        CHECK(NarrowStopByte(0x20, 0xC0, 255) == 0xC0);
        CHECK(NarrowStopByte(0x40, 0x40, 128) == 0x40);
        for (int s = 1; s <= 255; ++s) {
            const auto lo = NarrowStopByte(0x20, 0xC0, static_cast<std::uint8_t>(s - 1));
            const auto hi = NarrowStopByte(0x20, 0xC0, static_cast<std::uint8_t>(s));
            CHECK(hi >= lo);
        }
        // And downward, since a second stop darker than the first is ordinary.
        for (int s = 1; s <= 255; ++s) {
            const auto hi = NarrowStopByte(0xC0, 0x20, static_cast<std::uint8_t>(s - 1));
            const auto lo = NarrowStopByte(0xC0, 0x20, static_cast<std::uint8_t>(s));
            CHECK(lo <= hi);
        }
    }
    {  // The carrier rule. An iridescent dye's second colour
        CHECK(EffectiveMode(Mode::kIridescent, Carrier::kCubemap) == Mode::kIridescent);
        CHECK(EffectiveMode(Mode::kIridescent, Carrier::kPbrPearl) == Mode::kNacre);
        CHECK(EffectiveMode(Mode::kIridescent, Carrier::kNone) == Mode::kFlat);
        CHECK(EffectiveMode(Mode::kNacre, Carrier::kCubemap) == Mode::kNacre);
        CHECK(EffectiveMode(Mode::kNacre, Carrier::kPbrPearl) == Mode::kNacre);
        CHECK(EffectiveMode(Mode::kNacre, Carrier::kNone) == Mode::kNacre);
        CHECK(EffectiveMode(Mode::kFlat, Carrier::kCubemap) == Mode::kFlat);
        CHECK(EffectiveMode(Mode::kFlat, Carrier::kPbrPearl) == Mode::kFlat);
        CHECK(EffectiveMode(Mode::kFlat, Carrier::kNone) == Mode::kFlat);
    }
    {  // The cubemap outranks the pearl, which pins the order OutfitDye.cpp
        CHECK(CarrierFor(true, false) == Carrier::kCubemap);
        CHECK(CarrierFor(true, true) == Carrier::kCubemap);
        CHECK(CarrierFor(false, true) == Carrier::kPbrPearl);
        CHECK(CarrierFor(false, false) == Carrier::kNone);
    }
    {  // The ramp lands on exactly one target, and this is the pair of
        CHECK(!RampsDiffuse(Mode::kFlat));
        CHECK(RampsDiffuse(Mode::kNacre));
        CHECK(!RampsDiffuse(Mode::kIridescent));

        CHECK(!RampsReflection(Mode::kFlat));
        CHECK(!RampsReflection(Mode::kNacre));
        CHECK(RampsReflection(Mode::kIridescent));
    }
    {  // And composed with the degrade, which is what each shape of one garment
        CHECK(RampsReflection(EffectiveMode(Mode::kIridescent, Carrier::kCubemap)));
        CHECK(!RampsDiffuse(EffectiveMode(Mode::kIridescent, Carrier::kCubemap)));
        CHECK(RampsDiffuse(EffectiveMode(Mode::kIridescent, Carrier::kPbrPearl)));
        CHECK(!RampsReflection(EffectiveMode(Mode::kIridescent, Carrier::kPbrPearl)));
        CHECK(!RampsDiffuse(EffectiveMode(Mode::kIridescent, Carrier::kNone)));
        CHECK(!RampsReflection(EffectiveMode(Mode::kIridescent, Carrier::kNone)));
        CHECK(RampsDiffuse(EffectiveMode(Mode::kNacre, Carrier::kNone)));
    }
    {  // A pearl carrier's diffuse never ramps. Its second stop
        CHECK(PearlRidesMaterial(Carrier::kPbrPearl,
                                 EffectiveMode(Mode::kIridescent, Carrier::kPbrPearl)));
        CHECK(PearlRidesMaterial(Carrier::kPbrPearl,
                                 EffectiveMode(Mode::kNacre, Carrier::kPbrPearl)));
        // A flat dye and the mask modes have no ramp to hand over.
        for (const auto m : { Mode::kFlat, Mode::kMetal, Mode::kCloth, Mode::kTwoTone }) {
            CHECK(!PearlRidesMaterial(Carrier::kPbrPearl, EffectiveMode(m, Carrier::kPbrPearl)));
        }
        CHECK(!PearlRidesMaterial(Carrier::kCubemap,
                                  EffectiveMode(Mode::kIridescent, Carrier::kCubemap)));
        CHECK(!PearlRidesMaterial(Carrier::kCubemap, Mode::kNacre));
        CHECK(!PearlRidesMaterial(Carrier::kNone,
                                  EffectiveMode(Mode::kNacre, Carrier::kNone)));
        CHECK(!PearlRidesMaterial(Carrier::kNone,
                                  EffectiveMode(Mode::kIridescent, Carrier::kNone)));
    }
    {  // An unknown byte from a future record reads as flat rather than as
        // whatever the enum's last value happens to be.
        CHECK(ModeFromByte(0) == Mode::kFlat);
        CHECK(ModeFromByte(1) == Mode::kNacre);
        CHECK(ModeFromByte(2) == Mode::kIridescent);
        CHECK(ModeFromByte(3) == Mode::kMetal);
        CHECK(ModeFromByte(4) == Mode::kCloth);
        CHECK(ModeFromByte(5) == Mode::kTwoTone);
        CHECK(ModeFromByte(6) == Mode::kFlat);
        CHECK(ModeFromByte(255) == Mode::kFlat);
    }

    {  // Mask modes are exactly the three, and nothing else is one.
        CHECK(!IsMaskMode(Mode::kFlat));
        CHECK(!IsMaskMode(Mode::kNacre));
        CHECK(!IsMaskMode(Mode::kIridescent));
        CHECK(IsMaskMode(Mode::kMetal));
        CHECK(IsMaskMode(Mode::kCloth));
        CHECK(IsMaskMode(Mode::kTwoTone));
    }
    {  // The carrier does not move a mask mode: EffectiveMode is the ramp
        // degrade, and a mask mode has no ramp to degrade.
        for (const auto m : { Mode::kMetal, Mode::kCloth, Mode::kTwoTone }) {
            CHECK(EffectiveMode(m, Carrier::kCubemap) == m);
            CHECK(EffectiveMode(m, Carrier::kPbrPearl) == m);
            CHECK(EffectiveMode(m, Carrier::kNone) == m);
            CHECK(!RampsDiffuse(m));
            CHECK(!RampsReflection(m));
        }
    }
    {  // What the diffuse gets, per shape, and the engine's own reflectivity
        CHECK(DiffuseTakeFor(Mode::kMetal, true, true) == Take::kSplit);
        CHECK(DiffuseTakeFor(Mode::kMetal, true, false) == Take::kPrimary);
        CHECK(DiffuseTakeFor(Mode::kMetal, false, true) == Take::kUntouched);
        CHECK(DiffuseTakeFor(Mode::kMetal, false, false) == Take::kUntouched);
        // cloth: the reverse, so an all-metal shape has nothing to dye.
        CHECK(DiffuseTakeFor(Mode::kCloth, true, true) == Take::kSplit);
        CHECK(DiffuseTakeFor(Mode::kCloth, true, false) == Take::kUntouched);
        CHECK(DiffuseTakeFor(Mode::kCloth, false, true) == Take::kPrimary);
        CHECK(DiffuseTakeFor(Mode::kCloth, false, false) == Take::kPrimary);
        // twotone: hex on the cloth, hex2 on the metal, both sides painted.
        CHECK(DiffuseTakeFor(Mode::kTwoTone, true, true) == Take::kSplit);
        CHECK(DiffuseTakeFor(Mode::kTwoTone, true, false) == Take::kSecond);
        CHECK(DiffuseTakeFor(Mode::kTwoTone, false, true) == Take::kPrimary);
        CHECK(DiffuseTakeFor(Mode::kTwoTone, false, false) == Take::kPrimary);
        // Every ramp or flat mode keeps what it always had: the request's own
        // tint on the diffuse, whatever the shape.
        for (const auto m : { Mode::kFlat, Mode::kNacre, Mode::kIridescent }) {
            CHECK(DiffuseTakeFor(m, true, true) == Take::kPrimary);
            CHECK(DiffuseTakeFor(m, true, false) == Take::kPrimary);
            CHECK(DiffuseTakeFor(m, false, false) == Take::kPrimary);
        }
    }
    {  // Which side of the mask takes which colour on a split build. Inside
        // is the reflective side (the mask high), outside the rest. This is
        // what pins the paint path's construction of its two-sided request.
        CHECK(SplitFor(Mode::kMetal).inside == Take::kPrimary);
        CHECK(SplitFor(Mode::kMetal).outside == Take::kUntouched);
        CHECK(SplitFor(Mode::kCloth).inside == Take::kUntouched);
        CHECK(SplitFor(Mode::kCloth).outside == Take::kPrimary);
        CHECK(SplitFor(Mode::kTwoTone).inside == Take::kSecond);
        CHECK(SplitFor(Mode::kTwoTone).outside == Take::kPrimary);
    }
    {  // Which map, and "AUTHORED" is the test, not "BOUND".
        CHECK(MapSourceFor(true, true) == MapSource::kEnvMask);
        CHECK(MapSourceFor(true, false) == MapSource::kEnvMask);
        CHECK(MapSourceFor(false, true) == MapSource::kNormalAlpha);
        CHECK(MapSourceFor(false, false) == MapSource::kNone);
    }
    {  // The reflection (the cubemap, or under Community Shaders the marker
        CHECK(ReflectionTakeFor(Mode::kTwoTone) == Take::kSecond);
        CHECK(ReflectionTakeFor(Mode::kCloth) == Take::kUntouched);
        CHECK(ReflectionTakeFor(Mode::kMetal) == Take::kPrimary);
        CHECK(ReflectionTakeFor(Mode::kFlat) == Take::kPrimary);
        CHECK(ReflectionTakeFor(Mode::kNacre) == Take::kPrimary);
        CHECK(ReflectionTakeFor(Mode::kIridescent) == Take::kPrimary);
    }

    {  // ---- the metal starts slider ------------------------------
        CHECK(Near(CutFor(0.2f, 0.6f, 0), 0.2f));
        CHECK(Near(CutFor(0.2f, 0.6f, 255), 0.6f));
        CHECK(Near(CutFor(0.2f, 0.6f, 128), 0.4f));
        CHECK(Near(CutFor(0.027f, 0.544f, 51), 0.130f));
        // Monotone over the byte, the property a dragged handle feels.
        for (int s = 1; s <= 255; ++s) {
            CHECK(CutFor(0.027f, 0.544f, static_cast<std::uint8_t>(s)) >=
                  CutFor(0.027f, 0.544f, static_cast<std::uint8_t>(s - 1)));
        }
    }
    {  // The blend band around the cut, feathered as a fraction of the class
        const auto w51 = WindowFor(0.027f, 0.544f, 51, 0.5f);
        CHECK(w51.lo >= (0.027f + CutFor(0.027f, 0.544f, 51)) * 0.5f - 0.0001f);
        CHECK(w51.lo >= 0.05f);  // the cloth: t = 0
        CHECK(w51.hi <= 0.20f);  // the duller gold: t = 1
        CHECK(w51.lo < w51.hi);
        const auto  w128    = WindowFor(0.027f, 0.544f, 128, 0.5f);
        const float cut128  = CutFor(0.027f, 0.544f, 128);
        const float half128 = (0.544f - 0.027f) * 0.5f * 0.5f;
        CHECK(Near(w128.lo, cut128 - half128));
        CHECK(Near(w128.hi, cut128 + half128));
        const auto  w200   = WindowFor(0.2f, 0.6f, 200, 0.5f);
        const float cut200 = CutFor(0.2f, 0.6f, 200);
        CHECK(Near(w200.lo, cut200 - 0.1f));
        CHECK(Near(w200.hi, cut200 + 0.1f));
        const auto w0 = WindowFor(0.2f, 0.6f, 0, 0.5f);
        CHECK(Near(w0.lo, 0.2f));
        CHECK(Near(w0.hi, 0.2f));
    }

    std::printf("DyeRampTests: all passed\n");
    return 0;
}
