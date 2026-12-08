#include "LegacyFiles.h"

#include <cstdio>
#include <fstream>
#include <string>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

namespace fs = std::filesystem;

static void Write(const fs::path& a_path, const std::string& a_text) {
    fs::create_directories(a_path.parent_path());
    std::ofstream{ a_path } << a_text;
}

static std::string Read(const fs::path& a_path) {
    std::ifstream in{ a_path };
    return std::string{ std::istreambuf_iterator<char>{ in }, std::istreambuf_iterator<char>{} };
}

int main() {
    const auto base = fs::temp_directory_path() / "fr-legacyfiles-test";
    fs::remove_all(base);
    const auto oldRoot = base / "SKSE/Plugins/FittingRoom";
    const auto newRoot = base / "FUCKs/Fitting Room";

    {  // no old folder: nothing runs, nothing is written
        const auto r = OS::LegacyFiles::CopyOnce(oldRoot, newRoot);
        CHECK(!r.ran);
        CHECK(!fs::exists(newRoot));
    }

    Write(oldRoot / "outfits.json", "old outfits");
    Write(oldRoot / "favorites.txt", "old favourites");
    Write(oldRoot / "Dyes/custom.json", "my dyes");
    Write(oldRoot / "Dyes/eso.json", "shipped pack");
    Write(oldRoot / "Exports/Knight.json", "export");
    Write(oldRoot / "Profiles/sub/Look.json", "look");
    Write(oldRoot / "Presets/shipped.json", "shipped preset");
    Write(newRoot / "favorites.txt", "new favourites");

    {  // the player's files come across, shipped ones stay, and nothing new is overwritten
        const auto r = OS::LegacyFiles::CopyOnce(oldRoot, newRoot);
        CHECK(r.ran);
        CHECK(r.copied == 4);
        CHECK(r.kept == 1);
        CHECK(r.failed == 0);
        CHECK(Read(newRoot / "outfits.json") == "old outfits");
        CHECK(Read(newRoot / "favorites.txt") == "new favourites");
        CHECK(Read(newRoot / "Dyes/custom.json") == "my dyes");
        CHECK(Read(newRoot / "Exports/Knight.json") == "export");
        CHECK(Read(newRoot / "Profiles/sub/Look.json") == "look");
        CHECK(!fs::exists(newRoot / "Dyes/eso.json"));
        CHECK(!fs::exists(newRoot / "Presets/shipped.json"));
        CHECK(fs::exists(oldRoot / "outfits.json"));
    }

    {  // only once
        fs::remove(newRoot / "outfits.json");
        const auto r = OS::LegacyFiles::CopyOnce(oldRoot, newRoot);
        CHECK(!r.ran);
        CHECK(!fs::exists(newRoot / "outfits.json"));
    }

    fs::remove_all(base);
    if (g_failures == 0) {
        std::printf("legacyfiles: all passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
