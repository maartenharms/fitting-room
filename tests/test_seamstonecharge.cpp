#include "SeamstoneCharge.h"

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
    using namespace OS::SeamstoneCharge;

    // ---- the bill mirrors the gold economy: per slot, per dye, per look ----
    const Price p{ 100, 250, 100 };
    CHECK(CostFor(p, 0, 0, 0) == 0);
    CHECK(CostFor(p, 1, 0, 0) == 100);
    CHECK(CostFor(p, 5, 0, 0) == 500);
    CHECK(CostFor(p, 0, 1, 0) == 250);
    CHECK(CostFor(p, 3, 2, 0) == 300 + 500);
    CHECK(CostFor(p, 0, 0, 1) == 100);
    CHECK(CostFor(p, 0, 0, 6) == 600);
    CHECK(CostFor(p, 3, 2, 4) == 300 + 500 + 400);

    const Price huge{ 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
    CHECK(CostFor(huge, 32, 8, 6) == 0xFFFFFFFFu);
    CHECK(0xFFFFFFFEu < CostFor(huge, 32, 8, 6));
    // The look term alone can saturate, so it is not merely riding on the other
    // two being large.
    CHECK(CostFor(Price{ 0, 0, 0xFFFFFFFFu }, 0, 0, 6) == 0xFFFFFFFFu);

    // ---- soul gems ----
    CHECK(ValueOf(SoulSize::kNone) == 0);
    CHECK(ValueOf(SoulSize::kPetty) < ValueOf(SoulSize::kLesser));
    CHECK(ValueOf(SoulSize::kLesser) < ValueOf(SoulSize::kCommon));
    CHECK(ValueOf(SoulSize::kCommon) < ValueOf(SoulSize::kGreater));
    CHECK(ValueOf(SoulSize::kGreater) < ValueOf(SoulSize::kGrand));
    CHECK(ValueOf(SoulSize::kPetty) >= CostFor(p, 2, 0, 0));
    CHECK(ValueOf(SoulSize::kGrand) >= CostFor(p, 20, 0, 0));

    // ---- the meter ----
    CHECK(Fraction(0, 100) == 0.0f);
    CHECK(Fraction(50, 100) == 0.5f);
    CHECK(Fraction(100, 100) == 1.0f);
    CHECK(Fraction(150, 100) == 1.0f);
    CHECK(Fraction(10, 0) == 0.0f);  // a hand-edited zero capacity cannot divide

    if (g_failures == 0) {
        std::printf("SeamstoneChargeTests: all passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
