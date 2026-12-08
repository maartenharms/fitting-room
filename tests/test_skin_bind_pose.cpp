#include "SkinBindPose.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int g_failures = 0;
#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition)) {                                                    \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition);   \
            ++g_failures;                                                      \
        }                                                                      \
    } while (false)

namespace S = OS::SkinBindPose;

static bool Near(float a_lhs, float a_rhs, float a_tol = 0.001f) {
    return std::fabs(a_lhs - a_rhs) <= a_tol;
}

constexpr float kMaleOffsetY = -1.547f;
constexpr float kMaleOffsetZ = 120.344f;
constexpr float kMaleSpread  = 0.0083f;

// practical_pirate_male_1.nif, shape `pirate_male`, as the card drew it.
constexpr float kRawMinZ = -86.7868f;
constexpr float kRawMaxZ = -3.8115f;

// The mannequin box and head box off the card's own preview.boxes line.
constexpr float kMannFloorZ = 11.32f;
constexpr float kHeadTopZ   = 131.85f;

static S::Transform Translated(float a_x, float a_y, float a_z) {
    S::Transform out{};
    out.translate = { a_x, a_y, a_z };
    return out;
}

int main() {
    // ---- Compose ---------------------------------------------------------
    {
        const S::Transform identity{};
        const auto         both = S::Compose(identity, identity);
        CHECK(S::IsIdentity(both));

        // The case the whole header exists for: a pure translation applied to
        // vertices that carry none of their own.
        const auto lift = S::Compose(Translated(0.0f, kMaleOffsetY, kMaleOffsetZ),
                                     identity);
        CHECK(Near(lift.translate[2], kMaleOffsetZ));
        CHECK(Near(lift.translate[1], kMaleOffsetY));

        S::Transform quarterTurn{};
        quarterTurn.rotate = { 0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
        const auto turned = S::Compose(quarterTurn, Translated(5.0f, 0.0f, 0.0f));
        CHECK(Near(turned.translate[0], 0.0f));
        CHECK(Near(turned.translate[1], 5.0f));

        S::Transform doubled{};
        doubled.scale      = 2.0f;
        const auto scaled  = S::Compose(doubled, Translated(0.0f, 0.0f, 10.0f));
        CHECK(Near(scaled.translate[2], 20.0f));
        CHECK(Near(scaled.scale, 2.0f));
    }

    // ---- IsIdentity ------------------------------------------------------
    {
        CHECK(S::IsIdentity(S::Transform{}));
        CHECK(S::IsIdentity(Translated(0.0f, 0.0f, 0.005f)));
        CHECK(!S::IsIdentity(Translated(0.0f, 0.0f, 0.02f)));
        CHECK(!S::IsIdentity(Translated(0.0f, kMaleOffsetY, kMaleOffsetZ)));

        S::Transform bigScale{};
        bigScale.scale = 1.5f;
        CHECK(!S::IsIdentity(bigScale));
    }

    // ---- the file that measures correct ----------------------------------
    {
        const std::vector<S::Transform> allIdentity(39, S::Transform{});
        const auto                      decision = S::Decide(allIdentity);
        CHECK(decision.verdict == S::Verdict::kAlready);
        CHECK(decision.bones == 39);
        CHECK(Near(decision.spread.translation, 0.0f));
    }

    // ---- the file that does not ------------------------------------------
    {
        std::vector<S::Transform> male(23,
                                       Translated(0.0f, kMaleOffsetY, kMaleOffsetZ));
        // The real spread, put on one bone so the tolerance is exercised rather
        // than assumed.
        male.back().translate[2] += kMaleSpread;

        const auto decision = S::Decide(male);
        CHECK(decision.verdict == S::Verdict::kApply);
        CHECK(decision.bones == 23);
        CHECK(decision.spread.translation <= S::kTranslationEpsilon);
        CHECK(Near(decision.correction.translate[2], kMaleOffsetZ));

        // And the point of all of it: the corrected mesh stands on the figure.
        const float lowZ  = S::Compose(decision.correction,
                                       Translated(0.0f, 0.0f, kRawMinZ))
                               .translate[2];
        const float highZ = S::Compose(decision.correction,
                                       Translated(0.0f, 0.0f, kRawMaxZ))
                                .translate[2];
        CHECK(Near(lowZ, 33.557f, 0.01f));
        CHECK(Near(highZ, 116.533f, 0.01f));
        CHECK(lowZ > kMannFloorZ);   // it was at -86.79, below the floor
        CHECK(highZ < kHeadTopZ);    // and it does not now tower over the head
    }

    // ---- the mannequin, which is the reason this declines at all ----------
    {
        std::vector<S::Transform> himbo(31, S::Transform{});
        himbo[7]  = Translated(0.001f, -2.159f, 0.0f);
        himbo[19] = Translated(0.0f, 0.003f, 3.539f);

        const auto decision = S::Decide(himbo);
        CHECK(decision.verdict == S::Verdict::kPosed);
        CHECK(decision.bones == 31);
        CHECK(decision.spread.translation > 3.5f);

        CHECK(kMaleSpread * 10.0f < S::kTranslationEpsilon);
        CHECK(decision.spread.translation > S::kTranslationEpsilon * 5.0f);
    }

    // ---- a file whose bones really are posed ------------------------------
    {
        // The decline is the feature. Bones that disagree mean no single
        // transform is right, and the first bone's product is not a safe guess.
        std::vector<S::Transform> posed{
            Translated(0.0f, 0.0f, 120.344f),
            Translated(0.0f, 0.0f, 44.0f),
            Translated(0.0f, 0.0f, 91.2f),
        };
        const auto decision = S::Decide(posed);
        CHECK(decision.verdict == S::Verdict::kPosed);
        CHECK(decision.spread.translation > S::kTranslationEpsilon);

        // A rotation disagreement alone is enough, with translations agreeing.
        std::vector<S::Transform> twisted(3, S::Transform{});
        twisted[1].rotate = { 0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
        const auto twistDecision = S::Decide(twisted);
        CHECK(twistDecision.verdict == S::Verdict::kPosed);
        CHECK(twistDecision.spread.rotation > S::kRotationEpsilon);
    }

    // ---- nothing to read --------------------------------------------------
    {
        const auto decision = S::Decide({});
        CHECK(decision.verdict == S::Verdict::kNoSkin);
        CHECK(decision.bones == 0);
    }

    // ---- one bone cannot disagree with itself -----------------------------
    {
        const std::vector<S::Transform> lone{
            Translated(0.0f, kMaleOffsetY, kMaleOffsetZ)
        };
        const auto decision = S::Decide(lone);
        CHECK(decision.verdict == S::Verdict::kApply);
        CHECK(Near(decision.spread.translation, 0.0f));
    }

    if (g_failures == 0) {
        std::printf("SkinBindPose: all checks passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
