#include "DyeStatDeed.h"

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

using namespace OS;

int main() {
    {
        CHECK(StatNameFromDeed("stat:Dungeons Cleared") == "Dungeons Cleared");
        CHECK(StatNameFromDeed("stat:Locations Discovered") ==
              "Locations Discovered");

        // Fitting Room's own counter is not a stat and must not be dispatched to the engine, which would answer 0 and
        // lock every colour that gates on it
        CHECK(!StatNameFromDeed("channelsDyed").has_value());
    }

    {
        CHECK(StatNameFromDeed("stat:Thieves' Guild Quests Completed") ==
              "Thieves' Guild Quests Completed");
        CHECK(StatNameFromDeed("stat:The Companions Quests Completed") ==
              "The Companions Quests Completed");
        CHECK(StatNameFromDeed("stat:The Dark Brotherhood Quests Completed") ==
              "The Dark Brotherhood Quests Completed");

        CHECK(StatNameFromDeed("stat: Dungeons Cleared") == " Dungeons Cleared");
        CHECK(StatNameFromDeed("stat:Dungeons Cleared ") == "Dungeons Cleared ");

        // A colon inside the name survives; only the first prefix is consumed.
        CHECK(StatNameFromDeed("stat:stat:odd") == "stat:odd");
    }

    {
        CHECK(!StatNameFromDeed("").has_value());
        CHECK(!StatNameFromDeed("stat").has_value());
        CHECK(!StatNameFromDeed("stat:").has_value());   // prefix, no name
        CHECK(!StatNameFromDeed("Stat:Dungeons Cleared").has_value());  // case
        CHECK(!StatNameFromDeed("STAT:Dungeons Cleared").has_value());
        CHECK(!StatNameFromDeed(" stat:Dungeons Cleared").has_value());
        CHECK(!StatNameFromDeed("xstat:Dungeons Cleared").has_value());
        CHECK(!StatNameFromDeed("Dungeons Cleared").has_value());
    }

    {
        const std::string owned = "stat:Dragon Souls Collected";
        const auto        name  = StatNameFromDeed(owned);
        CHECK(name.has_value());
        CHECK(name->data() == owned.data() + kStatDeedPrefix.size());
    }

    if (g_failures == 0) {
        std::printf("DyeStatDeedTests: all passed\n");
        return 0;
    }
    std::printf("DyeStatDeedTests: %d failure(s)\n", g_failures);
    return 1;
}
