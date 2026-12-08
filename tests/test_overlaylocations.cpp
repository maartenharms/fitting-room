#include "OverlayLocations.h"

#include <process.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (false)

using namespace OS::OverlayLocations;
using OS::OverlayPlan::Location;

int main() {
    {  // The key the table is written under, which the generator has to match
        // exactly or every lookup misses and the whole filter reads as "no pack
        // ever said anything".
        CHECK(Key("Actors\\Character\\Overlays\\CO 3\\52 Body F.dds") ==
              "actors\\character\\overlays\\co 3\\52 body f.dds");
        CHECK(Key("Actors/Character/Overlays/A.dds") == "actors\\character\\overlays\\a.dds");
        CHECK(Key("\\Actors\\A.dds") == "actors\\a.dds");
        CHECK(Key("textures\\Actors\\A.dds") == "actors\\a.dds");
        CHECK(Key("Textures\\Actors\\A.dds") == "actors\\a.dds");
    }

    {  // The generator's vocabulary.
        CHECK(FromLists("body") == Bit(Location::kBody));
        CHECK(FromLists("body,feet") == (Bit(Location::kBody) | Bit(Location::kFeet)));
        CHECK(FromLists("body, feet") == (Bit(Location::kBody) | Bit(Location::kFeet)));
        CHECK(FromLists("face,feet,hands,body") == kAll);
        CHECK(FromLists("") == kNone);

        CHECK(!HasLocation(FromLists("warp")));
        CHECK(IsWarpaint(FromLists("warp")));
        CHECK(IsWarpaint(FromLists("warpaint")));
        CHECK(LocationBits(FromLists("warp,body")) == Bit(Location::kBody));
        CHECK(IsWarpaint(FromLists("warp,body")));
        CHECK(!IsWarpaint(FromLists("body")));
        CHECK(FromLists("something-a-newer-generator-writes") == kNone);

        // The warpaint bit is outside kAll, so nothing that reasons about
        // locations can ever pick it up by accident.
        CHECK((kWarpaint & kAll) == 0);
    }

    {
        CHECK(FromPathTokens("actors\\character\\overlays\\co 3\\52 Body F.dds") ==
              Bit(Location::kBody));
        CHECK(FromPathTokens("actors\\character\\overlays\\co 3\\63 Head F.dds") ==
              Bit(Location::kFace));
        CHECK(FromPathTokens("actors\\character\\overlays\\co 3\\52 Hands O.dds") ==
              Bit(Location::kHands));
        CHECK(FromPathTokens("!ube\\[spaz490]\\nail overlays\\UBE_ToeNails_Basic.dds") ==
              (Bit(Location::kHands) | Bit(Location::kFeet)));

        CHECK(FromPathTokens("actors\\character\\overlays\\bodypaints\\63 Head F.dds") ==
              Bit(Location::kFace));

        // The folder answers when the name says nothing, which is how a pack
        // that sorts its art into directories gets placed at all.
        CHECK(FromPathTokens("actors\\character\\overlays\\sfo\\face\\01.dds") ==
              Bit(Location::kFace));
        CHECK(FromPathTokens("actors\\character\\overlays\\wnb\\hand\\01.dds") ==
              Bit(Location::kHands));

        // And nothing is the honest answer for most of the library. Two thirds
        // of the installed textures look like this.
        CHECK(FromPathTokens("actors\\character\\overlays\\shepstattoocollection\\shep1.dds") ==
              kNone);
        CHECK(FromPathTokens("actors\\character\\overlays\\obistuff\\ow_01.dds") == kNone);
    }

    {  // The whole rule, in order.
        const auto path = "actors\\character\\overlays\\co 3\\63 Head F.dds";
        // The pack's own word wins, even against a name that disagrees.
        CHECK(Resolve(Bit(Location::kBody), path) == Bit(Location::kBody));
        // With no registration the name answers.
        CHECK(Resolve(kNone, path) == Bit(Location::kFace));

        CHECK(Resolve(kWarpaint, path) == Bit(Location::kFace));
        CHECK(Resolve(kWarpaint, "actors\\character\\overlays\\shepstattoocollection\\"
                                 "shep1.dds") == kAll);
        // And the bit never leaks out of Resolve, whose answer is a location set.
        CHECK(!IsWarpaint(Resolve(kWarpaint, path)));
        CHECK(!IsWarpaint(Resolve(static_cast<Mask>(Bit(Location::kBody) | kWarpaint), path)));
        CHECK(Resolve(kNone, "actors\\character\\overlays\\obistuff\\ow_01.dds") == kAll);
        CHECK(Resolve(kNone, "") == kAll);
    }

    {
        const auto body = Bit(Location::kBody);
        CHECK(Allows(body, Location::kBody));
        CHECK(!Allows(body, Location::kFace));
        CHECK(!Allows(body, Location::kHands));
        CHECK(!Allows(body, Location::kFeet));
        for (const auto location : { Location::kFace, Location::kBody, Location::kHands,
                                     Location::kFeet }) {
            CHECK(Allows(kAll, location));
            CHECK(!Allows(kNone, location));
        }
    }

    {  // The mask suffix, before any table is loaded: pure name work.
        CHECK(MaskTwinOf("actors\\character\\overlays\\sfo\\face\\face freckles 4 m.dds") ==
              "actors\\character\\overlays\\sfo\\face\\face freckles 4.dds");
        CHECK(MaskTwinOf("actors\\character\\overlays\\p\\a_m.dds") ==
              "actors\\character\\overlays\\p\\a.dds");
        CHECK(MaskTwinOf("actors\\character\\overlays\\p\\a mask.dds") ==
              "actors\\character\\overlays\\p\\a.dds");
        // Case and slashes are normalised on the way in, as everywhere else.
        CHECK(MaskTwinOf("Actors/Character/Overlays/P/A M.DDS") ==
              "actors\\character\\overlays\\p\\a.dds");
        // Nothing to strip.
        CHECK(MaskTwinOf("actors\\character\\overlays\\p\\a.dds").empty());
        CHECK(MaskTwinOf("actors\\character\\overlays\\p\\album.dds").empty());
        // A name that is nothing but the suffix has no twin, and must not
        // resolve to the directory itself.
        CHECK(MaskTwinOf("actors\\character\\overlays\\p\\m.dds").empty());
        CHECK(MaskTwinOf("m.dds").empty());
        CHECK(MaskTwinOf("actors\\character\\overlays\\p\\a.png").empty());
    }

    {  // A missing table is a supported state and leaves the page showing more
        // rather than less.
        const auto report = LoadFrom("no-such-file-anywhere.json");
        CHECK(!report.loaded);
        CHECK(report.placed == 0);
        CHECK(!report.diagnostic.empty());
        CHECK(!Loaded());
        CHECK(For("actors\\character\\overlays\\obistuff\\ow_01.dds") == kAll);
    }

    {  // ---- the corrections file, against a table written here -------------
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path  box = fs::temp_directory_path(ec) /
                             ("FittingRoomOverlayLocationsTests-" + std::to_string(_getpid()));
        fs::remove_all(box, ec);
        fs::create_directories(box, ec);
        CHECK(!ec);

        const std::string a = "actors\\character\\overlays\\shep\\a.dds";
        const std::string b = "actors\\character\\overlays\\shep\\b.dds";
        const std::string c = "actors\\character\\overlays\\other\\c.dds";
        // A path as JSON spells it: every backslash doubled.
        const auto j = [](const std::string& a_path) {
            std::string out;
            for (const char ch : a_path) {
                if (ch == '\\') {
                    out += '\\';
                }
                out += ch;
            }
            return out;
        };

        const fs::path table  = box / "overlay-locations.json";
        const fs::path fixups = box / "overlay-locations-fixups.json";
        const fs::path bare   = box / "overlay-locations-no-by-source.json";
        {
            std::ofstream(table)
                << "{ \"by_source\": {"
                   "  \"Some Mod On This Rig\\\\Scripts\\\\Sheps_Tattoo_Collection.pex\": ["
                   "    \"" << j(a) << "\", \"" << j(b) << "\" ],"
                   "  \"Other Mod\\\\Other.bsa!other.pex\": [ \"" << j(c) << "\" ] },"
                   "  \"paints\": {"
                   "    \"" << j(a) << "\": \"warp\","
                   "    \"" << j(b) << "\": \"face,warp\","
                   "    \"" << j(c) << "\": \"warp\" } }";
            // Typed by hand: the case differs from the table's, one fixup names a
            // script no table has, one says "warp" and so places nothing.
            std::ofstream(fixups)
                << "{ \"fixups\": ["
                   "  { \"script\": \"sheps_tattoo_collection.PEX\", \"warpaint_is\": \"body\" },"
                   "  { \"script\": \"nobody.pex\", \"warpaint_is\": \"face\" },"
                   "  { \"script\": \"other.pex\", \"warpaint_is\": \"warp\" } ] }";
            std::ofstream(bare)
                << "{ \"paints\": { \"" << j(a) << "\": \"warp\" } }";
        }
        {
            const auto report = LoadFrom(table, fixups);
            CHECK(report.loaded);
            CHECK(report.entries == 3);
            CHECK(report.corrected == 1);
            CHECK(report.fixups == 1);
            CHECK(report.placed == 2);
            CHECK(report.diagnostic.find("1 corrected by 1 fixup(s)") != std::string::npos);
            // a: body added, warpaint kept, so it is on the body page and in the
            // Makeup library, which is where RaceMenu has it.
            CHECK(HasLocation(Registered(a)));
            CHECK(Allows(Registered(a), Location::kBody));
            CHECK(!Allows(Registered(a), Location::kFace));
            CHECK(IsWarpaint(Registered(a)));
            CHECK(For(a) == Bit(Location::kBody));
            // b: the pack placed it on face itself, and the fixup left it alone.
            CHECK(Registered(b) == static_cast<Mask>(Bit(Location::kFace) | kWarpaint));
            CHECK(For(b) == Bit(Location::kFace));
            // c: a fixup that names no location is skipped, not applied as
            // nothing.
            CHECK(!HasLocation(Registered(c)));
            CHECK(IsWarpaint(Registered(c)));
            CHECK(WarpaintPaths().size() == 3);
        }
        {  // The table alone: no correction, a is warpaint-only as written.
            const auto report = LoadFrom(table);
            CHECK(report.loaded);
            CHECK(report.corrected == 0);
            CHECK(report.fixups == 0);
            CHECK(report.placed == 1);
            CHECK(!HasLocation(Registered(a)));
            CHECK(IsWarpaint(Registered(a)));
        }
        {  // No fixups file: the table loads, nothing is corrected, and the line
            const auto report = LoadFrom(table, box / "missing-fixups.json");
            CHECK(report.loaded);
            CHECK(report.corrected == 0);
            CHECK(report.diagnostic.find("no fixups file") != std::string::npos);
            CHECK(!HasLocation(Registered(a)));
        }
        {  // A table from before by_source existed cannot take a fixup, and the
            // line says to re-run the generator.
            const auto report = LoadFrom(bare, fixups);
            CHECK(report.loaded);
            CHECK(report.corrected == 0);
            CHECK(report.diagnostic.find("no by_source") != std::string::npos);
            CHECK(!HasLocation(Registered(a)));
        }
        {  // A fixups file that will not parse corrects nothing and hides
            // nothing.
            std::ofstream(fixups) << "{ this is not json";
            const auto report = LoadFrom(table, fixups);
            CHECK(report.loaded);
            CHECK(report.entries == 3);
            CHECK(report.corrected == 0);
            CHECK(report.diagnostic.find("did not parse") != std::string::npos);
        }
        fs::remove_all(box, ec);
    }

    {  // ---- the scrape's own vocabulary ---------------------------------
        {
            const auto one = PathsInEntry("Lovely Blush;;Actors\\Character\\Overlays\\a.dds");
            CHECK(one.size() == 1);
            CHECK(one.front() == "Actors\\Character\\Overlays\\a.dds");
        }
        {
            const auto many = PathsInEntry("Set;;a.dds|b.dds|c.dds");
            CHECK(many.size() == 3);
            CHECK(many.front() == "a.dds");
            CHECK(many.back() == "c.dds");
        }
        // The Ex forms pad to eight slots and the empty ones are not textures.
        CHECK(PathsInEntry("Set;;a.dds|||b.dds||||").size() == 2);
        CHECK(PathsInEntry("just a name").empty());
        CHECK(PathsInEntry("Name;;").empty());
        CHECK(PathsInEntry("").empty());

        for (const Mask mask : { kNone, kAll, kWarpaint,
                                 static_cast<Mask>(Bit(Location::kBody) | kWarpaint),
                                 static_cast<Mask>(Bit(Location::kFeet) | Bit(Location::kFace)),
                                 static_cast<Mask>(kAll | kWarpaint) }) {
            CHECK(FromLists(MaskToLists(mask)) == mask);
        }
        CHECK(MaskToLists(kNone).empty());
        CHECK(MaskToLists(Bit(Location::kBody)) == "body");
        CHECK(MaskToLists(kWarpaint) == "warp");
    }

    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const auto      box = fs::temp_directory_path() /
                         ("fr-ovl-scrape-" + std::to_string(_getpid()));
        fs::remove_all(box, ec);
        fs::create_directories(box, ec);
        CHECK(!ec);

        const std::string added   = "actors\\character\\overlays\\newpack\\n.dds";
        const std::string wider   = "actors\\character\\overlays\\shep\\a.dds";
        const std::string narrow  = "actors\\character\\overlays\\lovely\\l.dds";
        const std::string untouch = "actors\\character\\overlays\\co3\\52 body f.dds";
        const auto        j       = [](const std::string& a_path) {
            std::string out;
            for (const char ch : a_path) {
                if (ch == '\\') {
                    out += '\\';
                }
                out += ch;
            }
            return out;
        };

        const fs::path table   = box / "overlay-locations.json";
        const fs::path scraped = box / "overlay-locations-scraped.json";
        const fs::path fixups  = box / "overlay-locations-fixups.json";
        std::ofstream(table)
            << "{ \"by_source\": {"
               "  \"Rig\\\\Scripts\\\\Sheps_Tattoo_Collection.pex\": [ \"" << j(wider) << "\" ] },"
               "  \"paints\": {"
               "    \"" << j(wider) << "\": \"warp\","
               "    \"" << j(narrow) << "\": \"face,warp\","
               "    \"" << j(untouch) << "\": \"body\" } }";
        std::ofstream(fixups)
            << "{ \"fixups\": [ { \"script\": \"sheps_tattoo_collection.pex\", "
               "\"warpaint_is\": \"body\" } ] }";
        std::ofstream(scraped)
            << "{ \"scraped\": { \"rows\": 3 }, \"paints\": {"
               "    \"" << j(added) << "\": \"warp\","
               "    \"" << j(wider) << "\": \"body,warp\","
               "    \"" << j(narrow) << "\": \"warp\" } }";

        {
            const auto report = LoadFrom(table, scraped, fixups);
            CHECK(report.loaded);
            CHECK(report.entries == 4);
            CHECK(report.scraped == 3);
            CHECK(report.scrapedAdded == 1);
            CHECK(report.scrapedOverrode == 2);
            CHECK(report.diagnostic.find("1 the table had never heard of") != std::string::npos);
            CHECK(report.diagnostic.find("2 it disagreed with") != std::string::npos);

            CHECK(Known(added));
            CHECK(IsWarpaint(Registered(added)));
            CHECK(!HasLocation(Registered(added)));

            CHECK(!HasLocation(Registered(narrow)));
            CHECK(IsWarpaint(Registered(narrow)));

            CHECK(Allows(Registered(wider), Location::kBody));
            CHECK(For(wider) == Bit(Location::kBody));

            CHECK(Allows(Registered(untouch), Location::kBody));
            CHECK(!Allows(Registered(untouch), Location::kFace));
        }
        {  // A scraped row that is not text must not end the process.
            const fs::path junk = box / "overlay-locations-scraped-junk.json";
            std::ofstream(junk) << "{ \"paints\": {"
                                   "    \"" << j(added) << "\": \"warp\","
                                   "    \"" << j(narrow) << "\": 42,"
                                   "    \"" << j(untouch) << "\": [ \"body\" ] } }";
            const auto report = LoadFrom(table, junk, fixups);
            CHECK(report.loaded);
            CHECK(report.scraped == 1);         // the one string row
            CHECK(report.scrapedSkipped == 2);  // the number and the array
            CHECK(report.diagnostic.find("were not text and were skipped") !=
                  std::string::npos);
            CHECK(Known(added));
            CHECK(Allows(Registered(narrow), Location::kFace));
            CHECK(Allows(Registered(untouch), Location::kBody));
        }
        {  // And A paints that is not an object at all, which getMemberNames()
            const fs::path notobj = box / "overlay-locations-scraped-notobj.json";
            std::ofstream(notobj) << "{ \"paints\": \"this is not an object\" }";
            const auto report = LoadFrom(table, notobj, fixups);
            CHECK(report.loaded);
            CHECK(report.scraped == 0);
            CHECK(report.entries == 3);
            CHECK(report.diagnostic.find("has no paints object") != std::string::npos);
            CHECK(Allows(Registered(narrow), Location::kFace));
        }
        {  // No scrape yet is the normal state and says so rather than warning.
            const auto report = LoadFrom(table, box / "no-scrape.json", fixups);
            CHECK(report.loaded);
            CHECK(report.scraped == 0);
            CHECK(report.entries == 3);
            CHECK(report.diagnostic.find("No scrape yet") != std::string::npos);
            CHECK(Allows(Registered(narrow), Location::kFace));
            // And the fixup does its old job on Shep's warpaint-only row.
            CHECK(Allows(Registered(wider), Location::kBody));
        }
        {  // A broken scrape falls back to the table rather than emptying
            std::ofstream(scraped) << "{ this is not json";
            const auto report = LoadFrom(table, scraped, fixups);
            CHECK(report.loaded);
            CHECK(report.entries == 3);
            CHECK(report.scraped == 0);
            CHECK(report.diagnostic.find("did not parse") != std::string::npos);
            CHECK(Allows(Registered(narrow), Location::kFace));
        }
        fs::remove_all(box, ec);
    }

#ifdef FR_DIST_DIR
    {
        const std::filesystem::path file =
            std::filesystem::path{ FR_DIST_DIR } / "Overlays" / "overlay-locations.json";
        const auto report = LoadFrom(file);
        CHECK(report.loaded);
        CHECK(Loaded());
        // Pinned low enough to survive a load order change and high enough that
        // an empty or half written file cannot pass.
        CHECK(report.entries > 1000);
        CHECK(report.placed > 400);

        const auto body =
            For("Actors\\Character\\Overlays\\Community Overlays\\CO 3\\52 Body F.dds");
        CHECK(Allows(body, Location::kBody));
        CHECK(!Allows(body, Location::kFace));

        const auto head =
            For("Actors\\Character\\Overlays\\Community Overlays\\CO 3\\63 Head F.dds");
        CHECK(Allows(head, Location::kFace));
        CHECK(!Allows(head, Location::kBody));

        CHECK(For("actors/character/overlays/community overlays/co 3/52 body f.dds") == body);

        // Shep's body tattoos are registered as warpaints, so the table places
        // them nowhere, their names say nothing, and they stay visible.
        CHECK(For("Actors\\Character\\Overlays\\ShepsTattooCollection\\shep1.dds") == kAll);

        {
            const std::string mask = "actors\\character\\overlays\\sfo\\face\\"
                                     "face freckles 4 m.dds";
            const auto        twin = MaskTwinOf(mask);
            CHECK(twin == "actors\\character\\overlays\\sfo\\face\\face freckles 4.dds");
            CHECK(Known(mask));
            CHECK(Known(twin));
            CHECK(!HasLocation(Registered(mask)));  // registered, placed nowhere
            CHECK(IsWarpaint(Registered(mask)));    // and the table says why
            CHECK(HasLocation(Registered(twin)));   // real overlay art
            CHECK(MaskTwinIsRedundant(mask, twin));
        }

        // And community overlays 3's " m" is male. Same suffix, same shape, and
        // it must survive: it is registered for a location of its own.
        {
            const std::string male = "actors\\character\\overlays\\community overlays\\"
                                     "co 3\\52 body m.dds";
            CHECK(HasLocation(Registered(male)));
            CHECK(Allows(For(male), Location::kBody));
            CHECK(!MaskTwinIsRedundant(male, MaskTwinOf(male)));
        }

        {
            const auto warpaints = WarpaintPaths();
            CHECK(warpaints.size() > 1000);
            // Sorted, so the grid does not reshuffle between sessions.
            CHECK(std::is_sorted(warpaints.begin(), warpaints.end()));
            // Every one of them is what it says it is, and none of them is a
            // texture the overlays table placed on a location of its own.
            for (const auto& path : warpaints) {
                CHECK(IsWarpaint(Registered(path)));
            }
            CHECK(std::binary_search(warpaints.begin(), warpaints.end(),
                                     std::string{ "actors\\character\\overlays\\sfo\\face\\"
                                                  "face freckles 4 m.dds" }));
        }

        // Neither half known: a pack with no script at all keeps both files.
        CHECK(!MaskTwinIsRedundant("actors\\character\\overlays\\nopack\\thing m.dds",
                                   "actors\\character\\overlays\\nopack\\thing.dds"));
        // No twin at all is not a mask, whatever the name says.
        CHECK(!MaskTwinIsRedundant("actors\\character\\overlays\\sfo\\face\\"
                                   "face freckles 4 m.dds",
                                   ""));

        {
            const std::filesystem::path fixups =
                std::filesystem::path{ FR_DIST_DIR } / "Overlays" /
                "overlay-locations-fixups.json";
            const auto fixed = LoadFrom(file, fixups);
            CHECK(fixed.loaded);
            CHECK(fixed.fixups == 2);
            CHECK(fixed.corrected >= 200);
            CHECK(fixed.diagnostic.find("fixup(s)") != std::string::npos);

            const std::string shepF = "actors\\character\\overlays\\shepstattoocollection\\shep1.dds";
            const std::string shepM = "actors\\character\\overlays\\shepsmaletattoocollection\\shep1.dds";
            for (const auto& shep : { shepF, shepM }) {
                CHECK(Known(shep));
                CHECK(HasLocation(Registered(shep)));
                CHECK(Allows(Registered(shep), Location::kBody));
                CHECK(!Allows(Registered(shep), Location::kFace));
                CHECK(IsWarpaint(Registered(shep)));  // still in the Makeup library
                CHECK(For(shep) == Bit(Location::kBody));
            }

            for (const auto path : {
                     "actors\\character\\overlays\\(sdz21) lovely makeup\\"
                     "sdz21 lovely makeup blush cheeks full.dds",
                     "actors\\character\\overlays\\shepstattoocollection\\shep1.dds" }) {
                CHECK(Known(path));
                CHECK(IsWarpaint(Registered(path)));
            }
            CHECK(!HasLocation(Registered("actors\\character\\overlays\\(sdz21) lovely makeup\\"
                                          "sdz21 lovely makeup blush cheeks full.dds")));
        }
    }
#endif

    if (g_failures == 0) {
        std::printf("OverlayLocationsTests OK\n");
        return 0;
    }
    std::printf("OverlayLocationsTests: %d failure(s)\n", g_failures);
    return 1;
}
