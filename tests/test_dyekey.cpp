#include "../src/DyeKey.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#define CHECK(x)                                                              \
    do {                                                                      \
        if (!(x)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x);          \
            std::exit(1);                                                     \
        }                                                                     \
    } while (0)

int main() {
    using namespace OS::DyeKey;

    {  // A flat dye's suffix is empty, so every texture cached before modes
        CHECK(RampSuffix(0, false, 0, 0, 0, 128).empty());
        CHECK(RampSuffix(0, false, 0, 0, 0, 200).empty());
    }
    {  // The collision this exists to prevent. Same primary hex, different
        // second stop, must not share a cache entry. Without this the second dye
        // silently renders as the first, forever, because the entry is cached.
        CHECK(RampSuffix(1, true, 0xC9, 0xA0, 0xD8, 128) !=
              RampSuffix(1, true, 0x20, 0x90, 0x40, 128));
    }
    {  // Same stops, different mode, also distinct: nacre and iridescent write
        // different bytes to different targets.
        CHECK(RampSuffix(1, true, 0xC9, 0xA0, 0xD8, 128) !=
              RampSuffix(2, true, 0xC9, 0xA0, 0xD8, 128));
    }
    {  // Gloss is in the key for a ramped dye, because it is baked into the
        CHECK(RampSuffix(2, true, 0xC9, 0xA0, 0xD8, 200) !=
              RampSuffix(2, true, 0xC9, 0xA0, 0xD8, 128));
    }
    {  // secondSet false ignores the stop bytes entirely, so a channel carrying
        // stale r2/g2/b2 under secondSet=false cannot fragment the cache.
        CHECK(RampSuffix(0, false, 0xFF, 0x00, 0x00, 128) ==
              RampSuffix(0, false, 0x00, 0xFF, 0x00, 128));
    }
    {  // Identical inputs are identical keys, or nothing is ever a cache hit.
        CHECK(RampSuffix(2, true, 1, 2, 3, 128) == RampSuffix(2, true, 1, 2, 3, 128));
    }
    {  // A mode with no second stop is still not flat, and it has to key
        CHECK(!RampSuffix(1, false, 0, 0, 0, 128).empty());
        CHECK(RampSuffix(1, false, 0, 0, 0, 128) != RampSuffix(2, false, 0, 0, 0, 128));
    }
    {  // The suffix never contains the separator that splits the key from its
        const auto s = RampSuffix(2, true, 0xC9, 0xA0, 0xD8, 128);
        CHECK(!s.empty());
        CHECK(s.back() != 'p' && s.back() != 'c');
    }
    {  // Every stop byte reaches the key. A formatter that dropped one would
        CHECK(RampSuffix(1, true, 0x11, 0x00, 0x00, 128) != RampSuffix(1, true, 0x00, 0x00, 0x00, 128));
        CHECK(RampSuffix(1, true, 0x00, 0x11, 0x00, 128) != RampSuffix(1, true, 0x00, 0x00, 0x00, 128));
        CHECK(RampSuffix(1, true, 0x00, 0x00, 0x11, 128) != RampSuffix(1, true, 0x00, 0x00, 0x00, 128));
    }
    {  // Fixed width per channel, so no two distinct stop triples can spell
        CHECK(RampSuffix(1, true, 0x01, 0x11, 0x01, 128) != RampSuffix(1, true, 0x11, 0x01, 0x11, 128));
    }
    {  // The whole byte range survives the format, including the top bit, which
        // a signed char passed to a %X would print as eight F's.
        CHECK(RampSuffix(1, true, 0xFF, 0xFF, 0xFF, 128) != RampSuffix(1, true, 0x7F, 0x7F, 0x7F, 128));
        CHECK(RampSuffix(255, true, 0xFF, 0xFF, 0xFF, 128).size() < 24);
    }

    {  // The purple eye. The engine's own default normal map reached the
        CHECK(IsEnginePlaceholder("BSShader_DefNormalMap"));
        CHECK(IsEnginePlaceholder("BSShader_DefDiffuseMap"));
        CHECK(IsEnginePlaceholder("BSShader_"));
    }
    {  // A nameless source is not a placeholder. Treating it as one cost
        CHECK(IsEnginePlaceholder(nullptr));
        CHECK(!IsEnginePlaceholder(""));
    }
    {  // An unkeyable source still has to be refused: every one of them
        // collapses onto a single cache key, so two would each be served the
        // other's tinted twin.
        CHECK(HasNoIdentity(nullptr));
        CHECK(HasNoIdentity(""));
        // A resolved identity passes, whether it came from the texture or from
        // the material standing in for it.
        CHECK(!HasNoIdentity("textures\\armor\\iron\\f\\CuirassPlate.dds"));
        CHECK(!HasNoIdentity("BSShader_DefNormalMap"));
    }
    {  // And an authored texture must still pass, which is the half that
        CHECK(!IsEnginePlaceholder(
            "textures\\actors\\Character\\eyes\\wDemonEyes\\UBE\\wbUbeDemonEye04.dds"));
        CHECK(!IsEnginePlaceholder("textures\\Actors\\Character\\Eyes\\EyeDarkElf.dds"));
        CHECK(!IsEnginePlaceholder("textures\\dlc01\\cubemaps\\dg_cubemap.dds"));
        // Nothing about the prefix test is case- or substring-loose: a path that merely contains the word must not be
        // refused, and only a leading match counts
        CHECK(!IsEnginePlaceholder("textures\\mymod\\BSShader_lookalike.dds"));
        CHECK(!IsEnginePlaceholder("bsshader_deftexture"));
    }

    {  // No mask, no suffix, so every texture cached before iris masks existed
        // keeps the exact key it already had. An empty name means "no mask"
        // here because Acquire refuses nameless masks before keys are built.
        CHECK(MaskSuffix(nullptr).empty());
        CHECK(MaskSuffix("").empty());
    }
    {  // The collision the mask suffix exists to prevent. Two eyes sharing a
        CHECK(MaskSuffix("textures\\!COR\\Eyes_ILV\\eye01_n.dds") !=
              MaskSuffix("textures\\actors\\character\\eyes\\wb_ube_n.dds"));
        CHECK(!MaskSuffix("textures\\!COR\\Eyes_ILV\\eye01_n.dds").empty());
    }
    {  // Identical masks are identical suffixes, or a masked build is never a
        // cache hit.
        CHECK(MaskSuffix("eye01_n.dds") == MaskSuffix("eye01_n.dds"));
    }

    {  // Iris-only is the empty suffix: every masked key cached before the
        // sclera existed survives byte for byte.
        CHECK(MaskDyeSuffix(true, false, 0, 0, 0).empty());
        CHECK(MaskDyeSuffix(true, false, 200, 40, 90).empty());
    }
    {  // A sclera colour fragments the key, and two different sclera colours
        CHECK(!MaskDyeSuffix(true, true, 200, 40, 90).empty());
        CHECK(MaskDyeSuffix(true, true, 200, 40, 90) !=
              MaskDyeSuffix(true, true, 200, 40, 91));
    }
    {  // "DYE MY IRIS BLACK" and "LEAVE MY IRIS ALONE" are different bytes.
        CHECK(MaskDyeSuffix(true, true, 200, 40, 90) !=
              MaskDyeSuffix(false, true, 200, 40, 90));
    }
    {  // Fixed width per channel, the same trap RampSuffix pins.
        CHECK(MaskDyeSuffix(true, true, 0x01, 0x11, 0x01) !=
              MaskDyeSuffix(true, true, 0x11, 0x01, 0x11));
    }
    {  // An envmask build is never an eye build. The metal
        CHECK(!EnvMaskSuffix(0.15f, 0.45f).empty());
        CHECK(EnvMaskSuffix(0.15f, 0.45f) != EnvMaskSuffix(0.16f, 0.45f));
        CHECK(EnvMaskSuffix(0.15f, 0.45f) != EnvMaskSuffix(0.15f, 0.46f));
        // Fixed width, the RampSuffix collision rule.
        CHECK(EnvMaskSuffix(0.01f, 0.11f) != EnvMaskSuffix(0.11f, 0.01f));
        CHECK(EnvMaskSuffix(0.5f, 0.12f, true) != EnvMaskSuffix(0.5f, 0.12f, false));
        CHECK(EnvMaskSuffix(0.5f, 0.12f) == EnvMaskSuffix(0.5f, 0.12f, false));
        CHECK(EnvMaskSuffix(0.5f, 0.12f, true, 51) != EnvMaskSuffix(0.5f, 0.12f, true, 128));
        CHECK(EnvMaskSuffix(0.5f, 0.12f, true) == EnvMaskSuffix(0.5f, 0.12f, true, 128));
        CHECK(EnvMaskSuffix(0.5f, 0.12f, false, 51) != EnvMaskSuffix(0.5f, 0.12f, true, 51));
        CHECK(EnvMaskSuffix(0.5f, 0.12f, false, 0) != EnvMaskSuffix(0.5f, 0.12f, false, 255));
    }

    std::printf("DyeKeyTests: all passed\n");
    return 0;
}
