// Dye palette tests. No SKSE, no engine - a dye is an id, a name, a colour
// and a price, and the store is JSON on disk.
#include "DyePalette.h"

#include <json/json.h>

#include <cstdio>
#include <string>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

int main() {
    using namespace OS;

    {
        Json::Value j;
        j["id"]   = "vanilla:ebony";
        j["name"] = "Ebony Black";
        j["hex"]  = "1C1A1F";
        j["cost"] = 250;

        Dye d;
        CHECK(DyePalette::DyeFromJson(j, 100, d));
        CHECK(d.id == "vanilla:ebony");
        CHECK(d.name == "Ebony Black");
        CHECK(d.colour == (DyeChannel{ true, 0x1C, 0x1A, 0x1F }));
        CHECK(d.cost == 250u);
    }

    {  // cost is optional and falls back to the caller's default, so a
       // hand-authored pack does not have to price every entry
        Json::Value j;
        j["id"]   = "vanilla:ash";
        j["name"] = "Ash Grey";
        j["hex"]  = "8A8A8A";

        Dye d;
        CHECK(DyePalette::DyeFromJson(j, 100, d));
        CHECK(d.cost == 100u);
    }

    {  // the root itself has to be an object: DyesFromJson will hand
        Dye out;
        CHECK(!DyePalette::DyeFromJson(Json::Value(), 100, out));
        CHECK(!DyePalette::DyeFromJson(Json::Value("nope"), 100, out));
    }

    {  // untrusted input is dropped, never guessed
        Json::Value noId;
        noId["name"] = "Nameless";
        noId["hex"]  = "FFFFFF";
        Dye out;
        CHECK(!DyePalette::DyeFromJson(noId, 100, out));
        CHECK(out.id.empty());
        CHECK(out.name.empty());
        CHECK(!out.colour.set);

        Json::Value noName;
        noName["id"]  = "vanilla:x";
        noName["hex"] = "FFFFFF";
        CHECK(!DyePalette::DyeFromJson(noName, 100, out));
        CHECK(out.id.empty());
        CHECK(out.name.empty());
        CHECK(!out.colour.set);

        Json::Value badHex;
        badHex["id"]   = "vanilla:y";
        badHex["name"] = "Bad";
        badHex["hex"]  = "nonsense";
        CHECK(!DyePalette::DyeFromJson(badHex, 100, out));
        CHECK(out.id.empty());
        CHECK(out.name.empty());
        CHECK(!out.colour.set);

        Json::Value shortHex;
        shortHex["id"]   = "vanilla:z";
        shortHex["name"] = "Short";
        shortHex["hex"]  = "FFF";
        CHECK(!DyePalette::DyeFromJson(shortHex, 100, out));
        CHECK(out.id.empty());
        CHECK(out.name.empty());
        CHECK(!out.colour.set);
    }

    {  // rarity parses and is optional. Absent means empty, which the rules
       // resolve as free, so a pack that predates the economy keeps working.
        Json::Value j;
        j["id"]     = "eso:void-pitch";
        j["name"]   = "Void Pitch";
        j["hex"]    = "000000";
        j["rarity"] = "Rare";

        Dye d;
        CHECK(DyePalette::DyeFromJson(j, 100, d));
        CHECK(d.rarity == "Rare");

        Json::Value bare;
        bare["id"]   = "vanilla:ebony";
        bare["name"] = "Ebony Black";
        bare["hex"]  = "1C1A1F";
        CHECK(DyePalette::DyeFromJson(bare, 100, d));
        CHECK(d.rarity.empty());

        Json::Value oddRarity;
        oddRarity["id"]     = "eso:x";
        oddRarity["name"]   = "X";
        oddRarity["hex"]    = "010203";
        oddRarity["rarity"] = 7;
        CHECK(DyePalette::DyeFromJson(oddRarity, 100, d));
        CHECK(d.rarity.empty());

        Json::Value blankRarity;
        blankRarity["id"]     = "eso:y";
        blankRarity["name"]   = "Y";
        blankRarity["hex"]    = "010203";
        blankRarity["rarity"] = "";
        CHECK(DyePalette::DyeFromJson(blankRarity, 100, d));
        CHECK(d.rarity.empty());
    }

    {  // A dropped rarity is counted, because dropping it is the same thing
        Json::Value root;
        Json::Value typed;
        typed["id"]     = "eso:a";
        typed["name"]   = "A";
        typed["hex"]    = "010203";
        typed["rarity"] = "Rare";
        Json::Value dropped;
        dropped["id"]     = "eso:b";
        dropped["name"]   = "B";
        dropped["hex"]    = "040506";
        dropped["rarity"] = 7;  // present and the wrong type: counted
        Json::Value absent;
        absent["id"]   = "vanilla:c";
        absent["name"] = "C";
        absent["hex"]  = "070809";  // no rarity key at all: not counted
        Json::Value blank;
        blank["id"]     = "eso:e";
        blank["name"]   = "E";
        blank["hex"]    = "0A0B0C";
        blank["rarity"] = "";
        root["dyes"].append(typed);
        root["dyes"].append(dropped);
        root["dyes"].append(absent);
        root["dyes"].append(blank);

        std::vector<Dye> out;
        const auto       tally = DyePalette::DyesFromJson(root, 100, out);
        CHECK(tally.rejected == 0);
        CHECK(tally.raritiesDropped == 2);
        CHECK(out.size() == 4);  // the colour survives losing its tier
        CHECK(out[1].rarity.empty());
        CHECK(out[2].rarity.empty());  // absent: empty, and not counted
        CHECK(out[3].rarity.empty());
    }

    {  // counted only where the entry survived. A malformed rarity on a dye
        Json::Value root;
        Json::Value doomed;
        doomed["id"]     = "eso:d";
        doomed["name"]   = "D";
        doomed["hex"]    = "zzzzzz";  // rejected: no colour, so no tier to lose
        doomed["rarity"] = Json::Value(Json::arrayValue);
        root["dyes"].append(doomed);

        std::vector<Dye> out;
        const auto       tally = DyePalette::DyesFromJson(root, 100, out);
        CHECK(tally.rejected == 1);
        CHECK(tally.raritiesDropped == 0);
        CHECK(out.empty());
    }

    {  // FindIn: the pure matching rule, split out of Find so it is testable
        std::vector<Dye> dyes = {
            Dye{ "pack:a", "A", DyeChannel{ true, 1, 2, 3 }, 10 },
            Dye{ "pack:b", "B", DyeChannel{ true, 4, 5, 6 }, 20 },
        };

        const auto hit = DyePalette::FindIn(dyes, "pack:b");
        CHECK(hit.has_value());
        CHECK(hit->id == "pack:b");
        CHECK(hit->name == "B");

        CHECK(!DyePalette::FindIn(dyes, "pack:missing").has_value());

        // Ids are opaque text compared exactly ("pack:name" convention): case
        // is part of the identity, not decoration, in both directions.
        CHECK(!DyePalette::FindIn(dyes, "pack:B").has_value());
        CHECK(!DyePalette::FindIn(dyes, "PACK:a").has_value());

        std::vector<Dye> dup = {
            Dye{ "pack:x", "First", DyeChannel{ true, 1, 1, 1 }, 10 },
            Dye{ "pack:x", "Second", DyeChannel{ true, 2, 2, 2 }, 20 },
        };
        const auto dupHit = DyePalette::FindIn(dup, "pack:x");
        CHECK(dupHit.has_value());
        CHECK(dupHit->name == "First");
    }

    {  // Find: the lock-and-copy wrapper around FindIn. This test binary
        CHECK(!DyePalette::Find("vanilla:ebony").has_value());
        CHECK(!DyePalette::Find("").has_value());
    }

    {  // a file's entries load in order, and a bad entry does not take the file
       // down with it
        Json::Value root;
        Json::Value good;
        good["id"]   = "vanilla:a";
        good["name"] = "A";
        good["hex"]  = "010203";
        Json::Value bad;
        bad["id"]   = "vanilla:b";
        bad["name"] = "B";
        bad["hex"]  = "zzzzzz";        // malformed: this entry is dropped
        Json::Value alsoGood;
        alsoGood["id"]   = "vanilla:c";
        alsoGood["name"] = "C";
        alsoGood["hex"]  = "040506";
        root["dyes"].append(good);
        root["dyes"].append(bad);
        root["dyes"].append(alsoGood);

        std::vector<Dye> out;
        CHECK(DyePalette::DyesFromJson(root, 100, out).rejected == 1);  // one rejected
        CHECK(out.size() == 2);        // the bad one dropped, the others kept
        CHECK(out[0].id == "vanilla:a");
        CHECK(out[1].id == "vanilla:c");
    }

    {  // a root that is not a JSON object must be dropped whole, not indexed.
        Json::Value arrayRoot(Json::arrayValue);
        Json::Value entry;
        entry["id"]   = "vanilla:f";
        entry["name"] = "F";
        entry["hex"]  = "0D0E0F";
        arrayRoot.append(entry);
        std::vector<Dye> out;
        // 0 rejected, not 1: there was no "dyes" array to have counted
        // entries from, the whole root was refused before that point.
        CHECK(DyePalette::DyesFromJson(arrayRoot, 100, out).rejected == 0);
        CHECK(out.empty());

        Json::Value stringRoot("just a scalar, not an object");
        CHECK(DyePalette::DyesFromJson(stringRoot, 100, out).rejected == 0);
        CHECK(out.empty());
    }

    {  // an object root with no "dyes" key, or "dyes" present but not an
       // array, is empty rather than a crash or a guess
        Json::Value noKey;
        noKey["unrelated"] = "field";
        std::vector<Dye> out;
        CHECK(DyePalette::DyesFromJson(noKey, 100, out).rejected == 0);
        CHECK(out.empty());

        Json::Value wrongShape;
        wrongShape["dyes"] = "not an array";
        CHECK(DyePalette::DyesFromJson(wrongShape, 100, out).rejected == 0);
        CHECK(out.empty());
    }

    {  // "dyes" holding bare strings and numbers: each array entry reaches
       // DyeFromJson one at a time, which drops anything that is not an object rather than crash reaching for ["id"]
        Json::Value root;
        root["dyes"].append(Json::Value("just a string"));
        root["dyes"].append(Json::Value(42));
        Json::Value good;
        good["id"]   = "vanilla:e";
        good["name"] = "E";
        good["hex"]  = "0A0B0C";
        root["dyes"].append(good);

        std::vector<Dye> out;
        // Both the bare string and the bare number are entries that reached
        // DyeFromJson and failed its isObject() check, so both count.
        CHECK(DyePalette::DyesFromJson(root, 100, out).rejected == 2);
        CHECK(out.size() == 1);
        CHECK(out[0].id == "vanilla:e");
    }

    {  // DyesFromJson appends rather than clears: Load relies on this to
        Json::Value root;
        Json::Value only;
        only["id"]   = "vanilla:d";
        only["name"] = "D";
        only["hex"]  = "070809";
        root["dyes"].append(only);

        std::vector<Dye> out;
        out.push_back(Dye{ "seed:pre", "Pre-existing", DyeChannel{ true, 9, 9, 9 }, 5 });
        CHECK(DyePalette::DyesFromJson(root, 100, out).rejected == 0);  // nothing rejected
        CHECK(out.size() == 2);
        CHECK(out[0].id == "seed:pre");   // untouched
        CHECK(out[1].id == "vanilla:d");  // appended after it
    }

    {
       // reported so a pack conflict is not silent
        std::vector<Dye> merged;
        Dye first{ "pack:x", "First", DyeChannel{ true, 1, 1, 1 }, 10 };
        Dye second{ "pack:x", "Second", DyeChannel{ true, 2, 2, 2 }, 20 };
        CHECK(DyePalette::MergeDye(merged, first));
        CHECK(!DyePalette::MergeDye(merged, second));  // refused: id already taken
        CHECK(merged.size() == 1);
        CHECK(merged[0].name == "First");
    }

    {  // two different ids both succeed and both land, in order
        std::vector<Dye> merged;
        Dye a{ "pack:a", "A", DyeChannel{ true, 1, 1, 1 }, 10 };
        Dye b{ "pack:b", "B", DyeChannel{ true, 2, 2, 2 }, 20 };
        CHECK(DyePalette::MergeDye(merged, a));
        CHECK(DyePalette::MergeDye(merged, b));
        CHECK(merged.size() == 2);
        CHECK(merged[0].id == "pack:a");
        CHECK(merged[1].id == "pack:b");
    }

    // ---- the special-dye keys: hex2, mode, gloss and sheen ----------------

    {
       // eso.json and vanilla.json carry none of the new keys, and a parser that
       // quietly changed their meaning would repaint the whole palette.
        Json::Value j;
        j["id"]     = "eso:aspect-red";
        j["name"]   = "Aspect Red";
        j["hex"]    = "8D6563";
        j["rarity"] = "Common";
        Dye d{};
        CHECK(DyePalette::DyeFromJson(j, 0, d));
        CHECK(d.colour.mode == 0);
        CHECK(!d.colour.secondSet);
        CHECK(d.colour.r2 == 0 && d.colour.g2 == 0 && d.colour.b2 == 0);
        CHECK(!d.colour.palette.sheenSet);
        CHECK(!d.colour.palette.glossSet);
        CHECK(d.colour.palette.gloss == kDyeNeutral);
    }

    {  // hex2 and mode together, which is what a pearl actually is
        Json::Value j;
        j["id"]   = "fr:abyssal-pearl";
        j["name"] = "Abyssal Pearl";
        j["hex"]  = "8FA7C4";
        j["hex2"] = "C9A0D8";
        j["mode"] = "iridescent";
        Dye d{};
        CHECK(DyePalette::DyeFromJson(j, 0, d));
        CHECK(d.colour.r == 0x8F && d.colour.g == 0xA7 && d.colour.b == 0xC4);
        CHECK(d.colour.secondSet);
        CHECK(d.colour.r2 == 0xC9 && d.colour.g2 == 0xA0 && d.colour.b2 == 0xD8);
        CHECK(d.colour.mode == 2);
    }

    {  // mode names, and an unknown one is flat rather than a parse failure: a
       // dye pack from a later version should lose its ramp, not its colour.
        auto modeOf = [](const char* m) {
            Json::Value j;
            j["id"]   = "x";
            j["name"] = "x";
            j["hex"]  = "808080";
            j["mode"] = m;
            Dye d{};
            DyePalette::DyeFromJson(j, 0, d);
            return d.colour.mode;
        };
        CHECK(modeOf("flat") == 0);
        CHECK(modeOf("nacre") == 1);
        CHECK(modeOf("iridescent") == 2);
        // The envmask modes: the shape's own environment mask draws the
        // metal-versus-cloth line these three read.
        CHECK(modeOf("metal") == 3);
        CHECK(modeOf("cloth") == 4);
        CHECK(modeOf("twotone") == 5);
        CHECK(modeOf("holographic") == 0);
        CHECK(modeOf("") == 0);
    }

    {  // The blend key, on exactly the mode's terms. Absent means the dye
        auto blendOf = [](const char* b) {
            Json::Value j;
            j["id"]    = "x";
            j["name"]  = "x";
            j["hex"]   = "808080";
            j["blend"] = b;
            Dye d{};
            DyePalette::DyeFromJson(j, 0, d);
            return d.colour.blend;
        };
        CHECK(blendOf("softlight") == 1);
        CHECK(blendOf("multiply") == 2);
        CHECK(blendOf("screen") == 3);
        CHECK(blendOf("overlay") == 4);
        CHECK(blendOf("colour") == 5);
        CHECK(blendOf("luminosity") == 6);
        // An unknown spelling defers rather than refusing, so a pack written
        // against a later build loses its blend and keeps its colour.
        CHECK(blendOf("hardlight") == 0);
        CHECK(blendOf("") == 0);
        CHECK(blendOf("color") == 5);
        CHECK(blendOf("colour") == 5);

        Json::Value none;
        none["id"]   = "x";
        none["name"] = "x";
        none["hex"]  = "808080";
        Dye plain{};
        CHECK(DyePalette::DyeFromJson(none, 0, plain));
        CHECK(plain.colour.blend == 0);  // absent is the deferring value

        Json::Value wrong;
        wrong["id"]    = "x";
        wrong["name"]  = "x";
        wrong["hex"]   = "808080";
        wrong["blend"] = 3;  // a number, not a spelling
        Dye w{};
        CHECK(DyePalette::DyeFromJson(wrong, 0, w));
        CHECK(w.colour.blend == 0);
    }

    {  // A mode of the wrong type is flat, not a refusal, matching how rarity
       // already treats a wrong type: the colour is worth more than the ramp.
        Json::Value j;
        j["id"]   = "x";
        j["name"] = "x";
        j["hex"]  = "808080";
        j["mode"] = 7;  // a number, not one of the three names
        Dye d{};
        CHECK(DyePalette::DyeFromJson(j, 0, d));
        CHECK(d.colour.mode == 0);
    }

    {  // hex2 without a mode is still flat. Two stops mean nothing without a
        Json::Value j;
        j["id"]   = "x";
        j["name"] = "x";
        j["hex"]  = "808080";
        j["hex2"] = "FF0000";
        Dye d{};
        CHECK(DyePalette::DyeFromJson(j, 0, d));
        CHECK(d.colour.mode == 0);
        CHECK(d.colour.secondSet);
        CHECK(d.colour.r2 == 0xFF);
    }

    {
       // the dye's own colour: the ramp runs between it and itself.
        Json::Value j;
        j["id"]   = "x";
        j["name"] = "x";
        j["hex"]  = "808080";
        j["mode"] = "nacre";
        Dye d{};
        CHECK(DyePalette::DyeFromJson(j, 0, d));
        CHECK(d.colour.mode == 1);
        CHECK(!d.colour.secondSet);
    }

    {  // The finish fields, which the record has carried unauthored since the
       // Body Studio work: gloss and sheen finally reachable from data. This is
       // not new storage, it is the parser a dormant struct never had.
        Json::Value j;
        j["id"]    = "fr:burnished-gold";
        j["name"]  = "Burnished Gold";
        j["hex"]   = "C9A227";
        j["gloss"] = 200;
        j["sheen"] = "FFFFFF";
        Dye d{};
        CHECK(DyePalette::DyeFromJson(j, 0, d));
        CHECK(d.colour.palette.glossSet && d.colour.palette.gloss == 200);
        CHECK(d.colour.palette.sheenSet);
        CHECK(d.colour.palette.sheenR == 0xFF);
        CHECK(d.colour.palette.sheenG == 0xFF);
        CHECK(d.colour.palette.sheenB == 0xFF);
    }

    {
       // own header records: under one bit a gloss with no sheen wrote
       // specularColor black and put the shape's highlight out.
        Json::Value j;
        j["id"]    = "x";
        j["name"]  = "x";
        j["hex"]   = "808080";
        j["gloss"] = 200;
        Dye d{};
        CHECK(DyePalette::DyeFromJson(j, 0, d));
        CHECK(d.colour.palette.glossSet);
        CHECK(!d.colour.palette.sheenSet);

        Json::Value k;
        k["id"]    = "y";
        k["name"]  = "y";
        k["hex"]   = "808080";
        k["sheen"] = "FFF4D0";
        Dye e{};
        CHECK(DyePalette::DyeFromJson(k, 0, e));
        CHECK(!e.colour.palette.glossSet);
        CHECK(e.colour.palette.sheenSet);
    }

    {
       // dye that existed before sparkle did.
        auto flakeOf = [](int f) {
            Json::Value j;
            j["id"]    = "x";
            j["name"]  = "x";
            j["hex"]   = "808080";
            j["flake"] = f;
            Dye d{};
            DyePalette::DyeFromJson(j, 0, d);
            return static_cast<int>(d.colour.flake);
        };
        CHECK(flakeOf(200) == 200);
        CHECK(flakeOf(400) == 255);
        CHECK(flakeOf(-5) == 0);

        Json::Value j;
        j["id"]   = "x";
        j["name"] = "x";
        j["hex"]  = "808080";
        Dye d{};
        CHECK(DyePalette::DyeFromJson(j, 0, d));
        CHECK(d.colour.flake == 0);

        // Wrong type is no flake, not a refusal: same trade as mode and rarity,
        // the colour is worth more than the sparkle.
        Json::Value k;
        k["id"]    = "x";
        k["name"]  = "x";
        k["hex"]   = "808080";
        k["flake"] = "lots";
        Dye e{};
        CHECK(DyePalette::DyeFromJson(k, 0, e));
        CHECK(e.colour.flake == 0);
    }

    {  // "cut", the per-piece "Metal starts" byte: optional,
        auto cutOf = [](int c) {
            Json::Value j;
            j["id"]   = "x";
            j["name"] = "x";
            j["hex"]  = "808080";
            j["cut"]  = c;
            Dye d{};
            DyePalette::DyeFromJson(j, 0, d);
            return static_cast<int>(d.colour.cut);
        };
        CHECK(cutOf(51) == 51);
        CHECK(cutOf(400) == 255);
        CHECK(cutOf(-5) == 0);

        Json::Value j;
        j["id"]   = "x";
        j["name"] = "x";
        j["hex"]  = "808080";
        Dye d{};
        CHECK(DyePalette::DyeFromJson(j, 0, d));
        CHECK(d.colour.cut == 128);

        // Wrong type says nothing, not a refusal: the colour is worth more
        // than where its metal starts.
        Json::Value k;
        k["id"]   = "x";
        k["name"] = "x";
        k["hex"]  = "808080";
        k["cut"]  = "low";
        Dye e{};
        CHECK(DyePalette::DyeFromJson(k, 0, e));
        CHECK(e.colour.cut == 128);
    }

    {
       // typing 400 gets the ceiling, not 144.
        auto glossOf = [](int g) {
            Json::Value j;
            j["id"]    = "x";
            j["name"]  = "x";
            j["hex"]   = "808080";
            j["gloss"] = g;
            Dye d{};
            DyePalette::DyeFromJson(j, 0, d);
            return static_cast<int>(d.colour.palette.gloss);
        };
        CHECK(glossOf(400) == 255);
        CHECK(glossOf(-5) == 0);
        CHECK(glossOf(0) == 0);
        CHECK(glossOf(255) == 255);
    }

    {  // A malformed hex2 is refused the way a malformed hex already is, rather
       // than parsed to black. An imported pack is untrusted and a half-read
       // colour would be applied to the player's gear.
        Json::Value j;
        j["id"]   = "x";
        j["name"] = "x";
        j["hex"]  = "808080";
        j["hex2"] = "nope";
        j["mode"] = "nacre";
        Dye d{};
        CHECK(!DyePalette::DyeFromJson(j, 0, d));
    }

    {  // And so is a malformed sheen, for the same reason: it is a colour.
        Json::Value j;
        j["id"]    = "x";
        j["name"]  = "x";
        j["hex"]   = "808080";
        j["sheen"] = "12345";  // five digits, not six
        Dye d{};
        CHECK(!DyePalette::DyeFromJson(j, 0, d));
    }

    {
       // hex refuses: a leading hash, a three-digit shorthand, trailing text.
        for (const char* bad : { "#FF0000", "F00", "FF00000", "GG0000", "" }) {
            Json::Value j;
            j["id"]   = "x";
            j["name"] = "x";
            j["hex"]  = "808080";
            j["hex2"] = bad;
            Dye d{};
            CHECK(!DyePalette::DyeFromJson(j, 0, d));
        }
    }

    {
        auto make = [](const char* id, std::uint8_t r, std::uint8_t g,
                       std::uint8_t b) {
            Dye d{};
            d.id       = id;
            d.name     = id;
            d.colour.set = true;
            d.colour.r = r;
            d.colour.g = g;
            d.colour.b = b;
            return d;
        };
        std::vector<Dye> pal{ make("p:red", 0xFF, 0, 0), make("p:green", 0, 0xFF, 0) };

        {  // an unset channel is nobody's dye, and says so as 0 matches
            DyeChannel ch{};
            const auto m = DyePalette::FindAppliedIn(pal, ch);
            CHECK(m.matches == 0);
            CHECK(!m.dye.has_value());
        }

        {  // the round trip: paint it, then recognise it
            const auto ch = ApplyPaletteDye(DyeChannel{}, pal[0].colour);
            const auto m  = DyePalette::FindAppliedIn(pal, ch);
            CHECK(m.matches == 1);
            CHECK(m.dye.has_value() && m.dye->id == "p:red");
        }

        {  // The player's own fields must not lose the name. Weakening a
            auto ch     = ApplyPaletteDye(DyeChannel{}, pal[0].colour);
            ch.strength = 40;
            ch.player.glossSet = true;
            ch.player.gloss    = 200;
            const auto m = DyePalette::FindAppliedIn(pal, ch);
            CHECK(m.matches == 1);
            CHECK(m.dye.has_value() && m.dye->id == "p:red");
        }

        {  // a colour the player mixed themselves belongs to no dye
            DyeChannel ch{};
            ch.set = true;
            ch.r = 0x12; ch.g = 0x34; ch.b = 0x56;
            const auto m = DyePalette::FindAppliedIn(pal, ch);
            CHECK(m.matches == 0);
            CHECK(!m.dye.has_value());
        }

        {  // A finish is part of the identity. Same rgb, different ramp, so
           // the flat red dye must not claim a channel carrying a pearl.
            auto ch  = ApplyPaletteDye(DyeChannel{}, pal[0].colour);
            ch.mode  = 2;
            const auto m = DyePalette::FindAppliedIn(pal, ch);
            CHECK(m.matches == 0);
        }

        {  // A tie is refused rather than broken by file order, and the count
           // is what separates it from "no palette dye made this".
            auto tie = pal;
            tie.push_back(make("other:red", 0xFF, 0, 0));
            const auto ch = ApplyPaletteDye(DyeChannel{}, pal[0].colour);
            const auto m  = DyePalette::FindAppliedIn(tie, ch);
            CHECK(m.matches == 2);
            CHECK(!m.dye.has_value());
        }
    }

    // ---- ordering the grid by hue --------------------------------
    {
        auto key = [](std::uint8_t r, std::uint8_t g, std::uint8_t b) {
            DyeChannel c{};
            c.set = true;
            c.r = r; c.g = g; c.b = b;
            return DyePalette::HueKeyOf(c);
        };

        {  // Every grey is neutral, including the two ends. Black and white
           // are the ones a tolerance-based check gets right by accident and a
           // hue calculation gets wrong on purpose.
            for (int v : { 0x00, 0x0F, 0x80, 0xC0, 0xFF }) {
                const auto k = key(static_cast<std::uint8_t>(v),
                                   static_cast<std::uint8_t>(v),
                                   static_cast<std::uint8_t>(v));
                CHECK(k.neutral);
                CHECK(k.hue == 0);
                CHECK(k.saturation == 0);
                CHECK(k.value == v);
            }
        }

        {  // A desaturated colour is still a colour. One byte apart is not
           // grey, and dragging it into the grey run is the failure the zero
           // test in the .cpp is written against.
            const auto k = key(0x81, 0x80, 0x80);
            CHECK(!k.neutral);
        }

        {  // the primaries land in wheel order and the secondaries between them
            CHECK(key(0xFF, 0, 0).hue == 0);
            CHECK(key(0, 0xFF, 0).hue == 85);
            CHECK(key(0, 0, 0xFF).hue == 171);
            const auto yellow  = key(0xFF, 0xFF, 0);
            const auto cyan    = key(0, 0xFF, 0xFF);
            const auto magenta = key(0xFF, 0, 0xFF);
            CHECK(yellow.hue > 0 && yellow.hue < 85);
            CHECK(cyan.hue > 85 && cyan.hue < 171);
            CHECK(magenta.hue > 171);
        }

        {  // The wedge below red wraps to the top rather than going negative.
            const auto k = key(0xFF, 0x00, 0x20);
            CHECK(!k.neutral);
            CHECK(k.hue > 200);
        }

        {  // full saturation reads as full, and half as roughly half
            CHECK(key(0xFF, 0, 0).saturation == 255);
            const auto half = key(0xFF, 0x80, 0x80);
            CHECK(half.saturation > 100 && half.saturation < 155);
        }

        {  // the ordering itself: colours ahead of greys, wheel order within
           // the colours, and light before dark inside the grey run
            const auto red   = key(0xFF, 0, 0);
            const auto green = key(0, 0xFF, 0);
            const auto white = key(0xFF, 0xFF, 0xFF);
            const auto black = key(0, 0, 0);
            CHECK(DyePalette::HueKeyLess(red, green));
            CHECK(!DyePalette::HueKeyLess(green, red));
            CHECK(DyePalette::HueKeyLess(red, white));
            CHECK(DyePalette::HueKeyLess(green, black));
            CHECK(DyePalette::HueKeyLess(white, black));
            CHECK(!DyePalette::HueKeyLess(black, white));
            // irreflexive, which is what makes it a strict weak ordering and
            // keeps std::stable_sort out of undefined behaviour
            CHECK(!DyePalette::HueKeyLess(red, red));
            CHECK(!DyePalette::HueKeyLess(white, white));
        }

        {  // within one hue, the strong one leads
            const auto strong = key(0xFF, 0x00, 0x00);
            const auto washed = key(0xFF, 0x80, 0x80);
            CHECK(strong.hue == washed.hue);
            CHECK(DyePalette::HueKeyLess(strong, washed));
        }
    }

    if (g_failures == 0) {
        std::printf("DyePaletteTests: all passed\n");
        return 0;
    }
    std::printf("DyePaletteTests: %d failure(s)\n", g_failures);
    return 1;
}
