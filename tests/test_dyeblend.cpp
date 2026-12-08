#include "DyeBlend.h"

#include <cstdio>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

int main() {
    using namespace OS::DyeBlend;

    {  // The one that matters. Zero defers, so a channel decoded from a v18
        CHECK(ChoiceFromByte(0) == Choice::kDefault);
        CHECK(Choice{} == Choice::kDefault);
        CHECK(static_cast<std::uint8_t>(Choice::kDefault) == 0);
    }

    {  // The byte is the wire, the JSON index and the stepper position at once,
       // so the order is pinned rather than left to the enumerator list.
        CHECK(static_cast<std::uint8_t>(Choice::kSoftLight) == 1);
        CHECK(static_cast<std::uint8_t>(Choice::kMultiply) == 2);
        CHECK(static_cast<std::uint8_t>(Choice::kScreen) == 3);
        CHECK(static_cast<std::uint8_t>(Choice::kOverlay) == 4);
        CHECK(static_cast<std::uint8_t>(Choice::kColour) == 5);
        CHECK(static_cast<std::uint8_t>(Choice::kLuminosity) == 6);
        // Appended past the six so no byte already written changes meaning.
        CHECK(static_cast<std::uint8_t>(Choice::kRecolour) == 7);
        CHECK(kChoiceCount == 8);
    }

    {  // An unknown byte defers, it is not the last enumerator. A record
        CHECK(ChoiceFromByte(8) == Choice::kDefault);
        CHECK(ChoiceFromByte(99) == Choice::kDefault);
        CHECK(ChoiceFromByte(255) == Choice::kDefault);
    }

    {  // Every real choice survives the byte, in both directions.
        for (std::uint8_t i = 0; i < static_cast<std::uint8_t>(kChoiceCount); ++i) {
            CHECK(static_cast<std::uint8_t>(ChoiceFromByte(i)) == i);
        }
    }

    {  // The spellings are the pack file's and the INI's, character for
       // character. A pack author writing "multiply" on a dye and an INI
       // writing "multiply" on the install must mean one curve.
        CHECK(ChoiceFromName("softlight") == Choice::kSoftLight);
        CHECK(ChoiceFromName("multiply") == Choice::kMultiply);
        CHECK(ChoiceFromName("screen") == Choice::kScreen);
        CHECK(ChoiceFromName("overlay") == Choice::kOverlay);
        CHECK(ChoiceFromName("colour") == Choice::kColour);
        CHECK(ChoiceFromName("luminosity") == Choice::kLuminosity);
        CHECK(ChoiceFromName("recolour") == Choice::kRecolour);
    }

    {  // The INI cannot spell recolour, and this is the arm that holds it.
       // DyeTexture::BlendFromName has never accepted "recolour" and must not start: an install-wide key naming it
       // would point the armour walk at a curve chosen by texture kind
        CHECK(ChoiceFromIniName("recolour") == Choice::kSoftLight);
        CHECK(ChoiceFromIniName("") == Choice::kSoftLight);
        CHECK(ChoiceFromIniName("hardlight") == Choice::kSoftLight);
        CHECK(ChoiceFromIniName("softlight") == Choice::kSoftLight);
        CHECK(ChoiceFromIniName("multiply") == Choice::kMultiply);
        CHECK(ChoiceFromIniName("luminosity") == Choice::kLuminosity);
        for (std::uint8_t i = 0; i < static_cast<std::uint8_t>(kChoiceCount); ++i) {
            CHECK(ChoiceFromIniName(kChoiceNames[i]) != Choice::kDefault);
        }
    }

    {  // An unknown spelling defers, never refuses. A pack written against a
        CHECK(ChoiceFromName("softLight") == Choice::kDefault);   // case matters
        CHECK(ChoiceFromName("soft light") == Choice::kDefault);
        CHECK(ChoiceFromName("hardlight") == Choice::kDefault);
        CHECK(ChoiceFromName("") == Choice::kDefault);
    }

    {  // Both spellings of colour, and this case once asserted the bug.
        CHECK(ChoiceFromName("color") == Choice::kColour);
        CHECK(ChoiceFromName("colour") == Choice::kColour);
        CHECK(ChoiceFromIniName("color") == Choice::kColour);
        CHECK(ChoiceFromIniName("colour") == Choice::kColour);
        CHECK(NameForChoice(Choice::kColour) == "colour");
    }

    {  // kDefault has no spelling, and that is what tells the writer to omit
        CHECK(NameForChoice(Choice::kDefault).empty());
        CHECK(NameForChoice(Choice::kOverlay) == "overlay");
        // And an out-of-range byte cast in cannot read past the table.
        CHECK(NameForChoice(static_cast<Choice>(200)).empty());
    }

    {  // Round trip through the name, which is what a pack file save and reload
       // does. kDefault is excluded because it has no name by construction.
        for (std::uint8_t i = 1; i < static_cast<std::uint8_t>(kChoiceCount); ++i) {
            const auto c = static_cast<Choice>(i);
            CHECK(ChoiceFromName(NameForChoice(c)) == c);
        }
    }

    if (g_failures == 0) {
        std::printf("test_dyeblend: all passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
