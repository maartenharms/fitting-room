#include "BodyPreset.h"

#include <cstdlib>
#include <iostream>

namespace {
    int failures = 0;
#define CHECK(x) do { if (!(x)) { std::cerr << "FAIL " << __LINE__ << ": " #x "\n"; ++failures; } } while (false)
}

int main() {
    using namespace OS;

    // ---- an unknown body hides nothing ------------------------------------
    {
        const BuiltBody nothing;
        CHECK(!nothing.Known());
        CHECK(BodyFitCompatible("CBBE 3BBB Body Amazing", BodyFamily::k3BA, nothing));
        CHECK(BodyFitCompatible("UBE", BodyFamily::kUBE, nothing));
        CHECK(BodyFitCompatible("HIMBO", BodyFamily::kHIMBO, nothing));
        CHECK(BodyFitCompatible("", BodyFamily::kUnknown, nothing));
    }

    {
        BuiltBody setOnly;
        setOnly.sourceSet = "UBE";
        CHECK(setOnly.Known());

        BuiltBody familyOnly;
        familyOnly.family = BodyFamily::kUBE;
        CHECK(familyOnly.Known());
    }

    // ---- the same slider set fits, whatever else disagrees -----------------
    {
        BuiltBody built;
        built.sourceSet = "CBBE 3BBB Body Amazing";
        built.family    = BodyFamily::k3BA;
        CHECK(BodyFitCompatible("CBBE 3BBB Body Amazing", BodyFamily::k3BA, built));
        CHECK(BodyFitCompatible("cbbe 3bbb body amazing", BodyFamily::k3BA, built));
        CHECK(BodyFitCompatible("CBBE 3BBB BODY AMAZING", BodyFamily::k3BA, built));
        CHECK(!BodyFitCompatible("CBBE 3BBB", BodyFamily::kUBE, built));
        CHECK(!BodyFitCompatible("CBBE 3BBB Body Amazing Special", BodyFamily::kUBE, built));
    }

    // ---- a proven family mismatch is the only thing that hides -------------
    {
        BuiltBody built;
        built.sourceSet = "CBBE 3BBB Body Amazing";
        built.family    = BodyFamily::k3BA;
        CHECK(!BodyFitCompatible("UBE", BodyFamily::kUBE, built));
        CHECK(!BodyFitCompatible("HIMBO", BodyFamily::kHIMBO, built));
        CHECK(BodyFitCompatible("UNP Female Body", BodyFamily::kGenericV1, built));
        CHECK(BodyFitCompatible("CBBE 3BBB Body Amazing SMP", BodyFamily::k3BA, built));
        CHECK(BodyFitCompatible("", BodyFamily::k3BA, built));
    }

    // ---- either side unclassified is not a mismatch ------------------------
    {
        BuiltBody built;
        built.sourceSet = "UBE";
        built.family    = BodyFamily::kUBE;
        CHECK(BodyFitCompatible("Some Body", BodyFamily::kUnknown, built));
        CHECK(BodyFitCompatible("", BodyFamily::kUnknown, built));

        // The body could not be classified, but its set is known. A preset for
        // that same set fits; anything else is unproven and stays.
        BuiltBody setOnly;
        setOnly.sourceSet = "UBE";
        CHECK(BodyFitCompatible("UBE", BodyFamily::kUBE, setOnly));
        CHECK(BodyFitCompatible("CBBE 3BBB Body Amazing", BodyFamily::k3BA, setOnly));
    }

    {
        BuiltBody built;
        built.sourceSet = "UNP Female Body";
        built.family    = BodyFamily::kGenericV1;
        CHECK(BodyFitCompatible("BHUNP 3BBB Advanced", BodyFamily::kGenericV1, built));
        CHECK(BodyFitCompatible("CBBE Body", BodyFamily::kGenericV1, built));
        CHECK(BodyFitCompatible("UBE", BodyFamily::kUBE, built));
    }

    {
        BuiltBody built;
        built.meshKey = "actors\\character\\character assets\\femalebody";
        built.family  = BodyFamily::k3BA;
        CHECK(!BodyFitCompatible("HIMBO Body - SOS", BodyFamily::kGenericV1,
                                 "actors\\character\\character assets\\malebody",
                                 built));
        CHECK(BodyFitCompatible("UNP Female Body", BodyFamily::kGenericV1,
                                "actors\\character\\character assets\\femalebody",
                                built));
    }

    // ---- the whole-preset overload reads the same two fields ---------------
    {
        BuiltBody built;
        built.sourceSet = "CBBE 3BBB Body Amazing";
        built.family    = BodyFamily::k3BA;

        BodyPreset preset;
        preset.name      = "Curvy Custom";
        preset.sex       = BodySex::kFemale;
        preset.family    = BodyFamily::k3BA;
        preset.sourceSet = "CBBE 3BBB Body Amazing";
        CHECK(BodyFitCompatible(preset, built));

        preset.family    = BodyFamily::kUBE;
        preset.sourceSet = "UBE";
        CHECK(!BodyFitCompatible(preset, built));

        preset.family    = BodyFamily::k3BA;
        preset.sourceSet = "CBBE 3BBB Body Amazing";
        preset.sex       = BodySex::kMale;
        CHECK(BodyFitCompatible(preset, built));
        CHECK(!BodySexCompatible(preset.sex, true));
    }

    // ---- a HIMBO character is the mirror of the above ----------------------
    {
        BuiltBody built;
        built.sourceSet = "HIMBO";
        built.family    = BodyFamily::kHIMBO;
        CHECK(BodyFitCompatible("HIMBO", BodyFamily::kHIMBO, built));
        CHECK(!BodyFitCompatible("CBBE 3BBB Body Amazing", BodyFamily::k3BA, built));
        CHECK(BodyFitCompatible("Vanilla Male", BodyFamily::kUnknown, built));
    }

    if (failures == 0) {
        std::cout << "body fit tests passed\n";
    }
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
