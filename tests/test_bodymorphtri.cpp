#include "BodyMorphTri.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

namespace {
    void PutU16(std::string& a_out, std::uint16_t a_v) {
        a_out.push_back(static_cast<char>(a_v & 0xFF));
        a_out.push_back(static_cast<char>((a_v >> 8) & 0xFF));
    }

    void PutStr(std::string& a_out, const std::string& a_s) {
        a_out.push_back(static_cast<char>(a_s.size()));
        a_out += a_s;
    }

    void PutMorph(std::string& a_out, const std::string& a_name, std::uint16_t a_verts) {
        PutStr(a_out, a_name);
        a_out.append(4, '\xAB');  // multiplier
        PutU16(a_out, a_verts);
        a_out.append(static_cast<std::size_t>(a_verts) * 8u, '\xCD');
    }

    [[nodiscard]] bool Has(const std::vector<std::string>& a_names, const std::string& a_want) {
        for (const auto& n : a_names) {
            if (n == a_want) {
                return true;
            }
        }
        return false;
    }
}  // namespace

int main() {
    using OS::BodyMorphTri::ParseNames;
    using OS::BodyMorphTri::TriPathFor;

    // ---- a single-shape file, the shape a body tri has --------------------
    {
        std::string t = "PIRT";
        PutU16(t, 1);  // one shape
        PutStr(t, "BaseShape");
        PutU16(t, 3);  // three morphs
        PutMorph(t, "Amazon", 4);
        PutMorph(t, "anime breast", 0);  // a zero-vertex morph is still a name
        PutMorph(t, "BreastsBigger", 12);

        const auto names = ParseNames(t);
        CHECK(names.size() == 3);
        CHECK(Has(names, "Amazon"));
        CHECK(Has(names, "BreastsBigger"));
        CHECK(Has(names, "anime breast"));
    }

    {
        std::string t = "PIRT";
        PutU16(t, 3);
        PutStr(t, "Body");
        PutU16(t, 1);
        PutMorph(t, "OnlyOnBody", 2);
        PutStr(t, "Hands");
        PutU16(t, 0);  // a shape with no morphs at all
        PutStr(t, "Feet");
        PutU16(t, 2);
        PutMorph(t, "OnlyOnFeet", 1);
        PutMorph(t, "OnlyOnBody", 3);

        const auto names = ParseNames(t);
        CHECK(names.size() == 3);
        CHECK(Has(names, "OnlyOnBody"));
        CHECK(Has(names, "OnlyOnFeet"));
    }

    // ---- anything that is not a trip file reads as no names ---------------
    {
        CHECK(ParseNames("").empty());
        CHECK(ParseNames("PIRT").empty());          // magic and nothing else
        CHECK(ParseNames("FRTI\x01\x00").empty());  // wrong magic
        // A NIF handed in by mistake must not parse as a tri.
        CHECK(ParseNames("Gamebryo File Format").empty());
    }

    {
        std::string full = "PIRT";
        PutU16(full, 1);
        PutStr(full, "BaseShape");
        PutU16(full, 2);
        PutMorph(full, "First", 6);
        PutMorph(full, "Second", 6);
        CHECK(ParseNames(full).size() == 2);

        for (std::size_t cut = 1; cut < full.size(); ++cut) {
            const auto partial = ParseNames(full.substr(0, cut));
            CHECK(partial.empty());
        }
    }

    // ---- a corrupt count is refused rather than reserved against ----------
    {
        std::string t = "PIRT";
        PutU16(t, 0xFFFF);  // 65535 shapes in a six-byte file
        PutStr(t, "BaseShape");
        CHECK(ParseNames(t).empty());

        // A vertex count far past the end of the buffer stops the parse instead
        // of skipping off it.
        std::string v = "PIRT";
        PutU16(v, 1);
        PutStr(v, "BaseShape");
        PutU16(v, 1);
        PutStr(v, "Runaway");
        v.append(4, '\xAB');
        PutU16(v, 0xFFFF);  // claims 524280 bytes of diffs that are not there
        CHECK(ParseNames(v).empty());
    }

    {
        std::string t = "PIRT";
        PutU16(t, 1);
        PutStr(t, "BaseShape");
        PutU16(t, 1);
        PutMorph(t, "Kept", 1);
        t += "something a later version appended";
        const auto names = ParseNames(t);
        CHECK(names.size() == 1);
        CHECK(Has(names, "Kept"));
    }

    // ---- the tri that belongs to a built mesh -----------------------------
    {
        // The weight suffix comes off: BodySlide builds a _0 and a _1 and one
        // tri for the pair.
        CHECK(TriPathFor("!UBE\\Body\\femalebody_tangent_1.nif") ==
              "!UBE/Body/femalebody_tangent.tri");
        CHECK(TriPathFor("!UBE\\Body\\femalebody_tangent_0.nif") ==
              "!UBE/Body/femalebody_tangent.tri");
        CHECK(TriPathFor("Actors\\Character\\Character Assets\\MaleBody_1.NIF") ==
              "Actors/Character/Character Assets/MaleBody.tri");
        // No weight suffix keeps the whole stem, which is what a head needs.
        CHECK(TriPathFor("!UBE\\Head\\femaleHead_tangent.nif") ==
              "!UBE/Head/femaleHead_tangent.tri");
        // A digit that is not a weight suffix is left alone.
        CHECK(TriPathFor("meshes\\thing2.nif") == "meshes/thing2.tri");
        // Not a mesh, so there is nothing to look for.
        CHECK(TriPathFor("").empty());
        CHECK(TriPathFor("femalebody_1.tri").empty());
        CHECK(TriPathFor("noextension").empty());
        CHECK(TriPathFor("_1.nif").empty());
    }

    if (g_failures == 0) {
        std::printf("BodyMorphTriTests: all passed\n");
        return 0;
    }
    std::printf("BodyMorphTriTests: %d failure(s)\n", g_failures);
    return 1;
}
