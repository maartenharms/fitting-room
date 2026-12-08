#include "../src/PbrPearl.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CHECK(x)                                                              \
    do {                                                                      \
        if (!(x)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x);          \
            std::exit(1);                                                     \
        }                                                                     \
    } while (0)

namespace {
    [[nodiscard]] bool Near(float a, float b) {
        return (a - b) < 0.002f && (b - a) < 0.002f;
    }

    struct FakeRtti {
        unsigned char image[256]{};
        std::uintptr_t vtblStorage[4]{};  // [0] = COL*, [1..] = fake slots
        std::uintptr_t objStorage[1]{};   // [0] = the object's vptr
        void* object{};                   // what the walk is handed

        // a_name lands at image[0x40], TypeDescriptor at image[0x30]
        // (name at td+0x10), COL at image[0x00].
        void Build(const char* a_name, std::uint32_t a_signature) {
            auto* const col = reinterpret_cast<std::uint32_t*>(image + 0x00);
            col[0] = a_signature;  // signature
            col[1] = 0;            // offset
            col[2] = 0;            // cdOffset
            col[3] = 0x30;         // TypeDescriptor RVA
            col[4] = 0x60;         // ClassDescriptor RVA, unused by the walk
            col[5] = 0x00;         // the COL's own RVA
            std::strcpy(reinterpret_cast<char*>(image + 0x40), a_name);
            vtblStorage[0] = reinterpret_cast<std::uintptr_t>(col);
            // The object's vptr points at slot 1 so that [-1] is the COL, which
            // is where the linker puts it in a real image.
            objStorage[0] = reinterpret_cast<std::uintptr_t>(&vtblStorage[1]);
            object        = &objStorage[0];
        }
    };
}

int main() {
    using namespace OS::PbrPearl;

    {  // No colour, no writes, whatever the material declares. A flat dye on
        CHECK(!PlanFor(kFuzz | kTwoLayer | kColoredCoat, false).Any());
        CHECK(!PlanFor(0, false).Any());
    }
    {  // Fuzz takes the pearl on its own bit and nothing else's.
        CHECK(PlanFor(kFuzz, true).fuzz);
        CHECK(!PlanFor(kFuzz, true).coat);
        CHECK(!PlanFor(0, true).fuzz);
    }
    {  // Coat needs both bits. TwoLayer alone is a clear coat: the shader
        CHECK(!PlanFor(kTwoLayer, true).coat);
        CHECK(!PlanFor(kColoredCoat, true).coat);
        CHECK(PlanFor(kTwoLayer | kColoredCoat, true).coat);
    }
    {  // Both features on one material take both writes; the shader runs the
        // branches independently and each write lands on its own constants.
        const auto w = PlanFor(kFuzz | kTwoLayer | kColoredCoat, true);
        CHECK(w.fuzz);
        CHECK(w.coat);
        CHECK(w.Any());
    }
    {  // Subsurface must not attract a write. Its colour shares the coat
        CHECK(!PlanFor(kSubsurface, true).Any());
    }
    {  // The sRGB ends are exact and the middle is the curve, not the line.
        CHECK(Near(SrgbToLinear(0), 0.0f));
        CHECK(Near(SrgbToLinear(255), 1.0f));
        CHECK(Near(SrgbToLinear(128), 0.2158f));
        CHECK(SrgbToLinear(128) < 128.0f / 255.0f);
    }
    {  // The weight lifts toward the ceiling, never a cut and never past
        CHECK(Near(FuzzWeightFor(0.2f, 255, 0.5f), 0.5f));
        CHECK(Near(FuzzWeightFor(0.4f, 255, 0.5f), 0.5f));
        CHECK(Near(FuzzWeightFor(0.2f, 128, 0.5f), 0.2f + 0.3f * 128.0f / 255.0f));
        CHECK(Near(FuzzWeightFor(0.9f, 255, 0.5f), 0.9f));
        CHECK(Near(FuzzWeightFor(0.2f, 0, 0.5f), 0.2f));
        // Ceiling 0 is the off switch: every artist value survives untouched.
        CHECK(Near(FuzzWeightFor(0.2f, 255, 0.0f), 0.2f));
        CHECK(Near(FuzzWeightFor(0.0f, 255, 0.0f), 0.0f));
        CHECK(Near(FuzzWeightFor(0.2f, 255, 5.0f), 1.0f));
    }
    {
        CHECK(Near(FuzzEnergyScale(1.0f), 1.0f));
        CHECK(Near(FuzzEnergyScale(0.5f), 2.0f));
        CHECK(Near(FuzzEnergyScale(0.1f), 10.0f));
        CHECK(Near(FuzzEnergyScale(0.0f), 0.0f));
        CHECK(Near(FuzzEnergyScale(kFuzzHueEpsilon / 2.0f), 0.0f));
        const float r = SrgbToLinear(0x5A);
        CHECK(Near(r * FuzzEnergyScale(r), 1.0f));
    }
    {  // Gloss 128 is unchanged; shine and roughness move opposite ways; and
        // the clamp holds both rails, matching the classic path's own rule
        // that a nudge is never a replacement.
        CHECK(Near(RoughnessScaleFor(1.0f, 128), 1.0f));
        CHECK(Near(RoughnessScaleFor(1.0f, 192), 0.5f));
        CHECK(Near(RoughnessScaleFor(1.0f, 64), 2.0f));
        CHECK(Near(RoughnessScaleFor(0.06f, 255), 0.05f));
        CHECK(Near(RoughnessScaleFor(3.9f, 0), 4.0f));
    }
    {  // The RTTI walk reads the fabricated chain back by pointer arithmetic
        // alone, which is exactly what it will do to a live vtable.
        FakeRtti fake;
        fake.Build(".?AVBSLightingShaderMaterialPBR@@", 1);
        const char* const name = MsvcRttiName(fake.object);
        CHECK(name != nullptr);
        CHECK(kMaterialRttiName == name);
        CHECK(IsTruePbrMaterial(fake.object));
    }
    {  // A different class walks fine and is refused by name, which is the
        // half the gate exists for: the envmap material would take these
        // offsets as an out-of-bounds write.
        FakeRtti fake;
        fake.Build(".?AVBSLightingShaderMaterialEnvmap@@", 1);
        CHECK(MsvcRttiName(fake.object) != nullptr);
        CHECK(!IsTruePbrMaterial(fake.object));
    }
    {  // Signature 1 or nothing. Signature 0 is the absolute-pointer layout
        FakeRtti fake;
        fake.Build(".?AVBSLightingShaderMaterialPBR@@", 0);
        CHECK(MsvcRttiName(fake.object) == nullptr);
        CHECK(!IsTruePbrMaterial(fake.object));
        CHECK(MsvcRttiName(nullptr) == nullptr);
        CHECK(!IsTruePbrMaterial(nullptr));
    }
    {
        CHECK(kPbrFlagsOffset == 0xA4);
        CHECK(kCoatColorOffset == 0x38);
        CHECK(kRoughnessScaleOffset == 0x8C);
        CHECK(kFuzzColorOffset == 0xB0);
        CHECK(kFuzzWeightOffset == 0xBC);
        CHECK(kFuzz == 0x20u);
        CHECK(kTwoLayer == 0x02u);
        CHECK(kColoredCoat == 0x04u);
        CHECK(kSubsurface == 0x01u);
    }

    std::printf("PbrPearlTests: all passed\n");
    return 0;
}
