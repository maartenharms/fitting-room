#include "SculptCheck.h"

#include <cstdio>
#include <string_view>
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
    using namespace OS::SculptCheck;

    constexpr std::uint32_t kVerts = 400;

    std::vector<float> Head() {
        std::vector<float> v(kVerts * 3);
        for (std::uint32_t i = 0; i < kVerts; ++i) {
            v[i * 3 + 0] = -8.0f + 0.04f * float(i);
            v[i * 3 + 1] = 3.0f - 0.01f * float(i);
            v[i * 3 + 2] = 118.0f + 0.02f * float(i);
        }
        return v;
    }

    // A sparse sculpt over every other vertex, signs mixed on purpose.
    std::vector<Delta> Sculpt() {
        std::vector<Delta> s;
        for (std::uint32_t i = 0; i < kVerts; i += 2) {
            const float sign = (i % 4 == 0) ? 1.0f : -1.0f;
            s.push_back({ i, 0.19f * sign, 0.06f - 0.0003f * float(i),
                          -0.2f * sign + 0.0001f * float(i) });
        }
        return s;
    }

    // What skee adds beside the sculpt: small, and on every vertex.
    void AddRemainder(std::vector<float>& a_head) {
        for (std::uint32_t i = 0; i < kVerts; ++i) {
            a_head[i * 3 + 0] += 0.007f;
            a_head[i * 3 + 1] += 0.010f;
            a_head[i * 3 + 2] -= 0.053f * ((i % 3 == 0) ? 1.0f : 0.2f);
        }
    }

    std::vector<float> With(const std::vector<float>& a_head,
                            const std::vector<Delta>& a_sculpt, float a_times) {
        std::vector<float> v = a_head;
        for (const auto& s : a_sculpt) {
            v[s.index * 3 + 0] += a_times * s.x;
            v[s.index * 3 + 1] += a_times * s.y;
            v[s.index * 3 + 2] += a_times * s.z;
        }
        return v;
    }
}  // namespace

int main() {
    const auto head   = Head();
    const auto sculpt = Sculpt();

    {  // The sculpt went on once and nothing else moved.
        const auto after = With(head, sculpt, 1.0f);
        const auto r     = Classify(head.data(), after.data(), kVerts, sculpt);
        CHECK(r.verdict == Verdict::kOnce);
        CHECK(r.k > 0.99 && r.k < 1.01);
        CHECK(r.residual < 0.01);
        CHECK(r.used == sculpt.size());
    }

    {
       // absolute sum read this as a bigger head and it was called doubled.
        auto after = head;
        AddRemainder(after);
        const auto r = Classify(head.data(), after.data(), kVerts, sculpt);
        CHECK(r.verdict == Verdict::kZero);
    }

    {  // The good head: the sculpt once, the remainder beside it.
        auto after = With(head, sculpt, 1.0f);
        AddRemainder(after);
        const auto r = Classify(head.data(), after.data(), kVerts, sculpt);
        CHECK(r.verdict == Verdict::kOnce);
        CHECK(r.residual > 0.0);
    }

    {  // The head from eight rounds: the sculpt twice, the remainder beside it.
        auto after = With(head, sculpt, 2.0f);
        AddRemainder(after);
        const auto r = Classify(head.data(), after.data(), kVerts, sculpt);
        CHECK(r.verdict == Verdict::kTwice);
        CHECK(r.k > 1.9 && r.k < 2.1);
    }

    {  // Neither: a half sculpt, three of them, one taken back off.
        CHECK(Classify(head.data(), With(head, sculpt, 0.5f).data(), kVerts, sculpt)
                  .verdict == Verdict::kOther);
        CHECK(Classify(head.data(), With(head, sculpt, 3.0f).data(), kVerts, sculpt)
                  .verdict == Verdict::kOther);
        CHECK(Classify(head.data(), With(head, sculpt, -1.0f).data(), kVerts, sculpt)
                  .verdict == Verdict::kOther);
    }

    {  // Nothing to judge by: no buffers, no entries, too few, all zero.
        const auto after = With(head, sculpt, 1.0f);
        CHECK(Classify(nullptr, after.data(), kVerts, sculpt).verdict ==
              Verdict::kNoData);
        CHECK(Classify(head.data(), nullptr, kVerts, sculpt).verdict ==
              Verdict::kNoData);
        CHECK(Classify(head.data(), after.data(), 0, sculpt).verdict ==
              Verdict::kNoData);
        CHECK(Classify(head.data(), after.data(), kVerts, {}).verdict ==
              Verdict::kNoData);
        const std::vector<Delta> few(sculpt.begin(), sculpt.begin() + 7);
        CHECK(Classify(head.data(), after.data(), kVerts, few).verdict ==
              Verdict::kNoData);
        const std::vector<Delta> flat(50, Delta{ 1, 0.0f, 0.0f, 0.0f });
        CHECK(Classify(head.data(), after.data(), kVerts, flat).verdict ==
              Verdict::kNoData);
    }

    {  // An entry past the end of the head is skipped, never read. The look
        auto wide = sculpt;
        wide.push_back({ kVerts, 9.0f, 9.0f, 9.0f });
        wide.push_back({ 0xFFFFFFFFu, 9.0f, 9.0f, 9.0f });
        const auto after = With(head, sculpt, 1.0f);
        const auto r     = Classify(head.data(), after.data(), kVerts, wide);
        CHECK(r.verdict == Verdict::kOnce);
        CHECK(r.used == sculpt.size());
    }

    {  // A faint sculpt still reads, because Almalexia's is thousands of times
       // smaller than Umbrael's and it is half of the route.
        std::vector<Delta> faint;
        for (std::uint32_t i = 0; i < kVerts; ++i) {
            faint.push_back({ i, -0.0006f, -0.0001f, 0.0007f });
        }
        const auto r =
            Classify(head.data(), With(head, faint, 1.0f).data(), kVerts, faint);
        CHECK(r.verdict == Verdict::kOnce);
        CHECK(Classify(head.data(), head.data(), kVerts, faint).verdict ==
              Verdict::kZero);
    }

    {
        const auto R = [](Verdict a_v, double a_k, double a_left,
                          double a_energy = 5.0) {
            Reading r{ a_v, a_k, a_left, 500 };
            r.energy = a_energy;
            return r;
        };
        const Reading good[] = { R(Verdict::kOther, 0.385, 1.752),
                                 R(Verdict::kOnce, 0.994, 0.110),
                                 R(Verdict::kOnce, 1.069, 0.316),
                                 R(Verdict::kOnce, 0.881, 0.529) };
        const Reading bad[]  = { R(Verdict::kOther, -0.615, 1.752),
                                 R(Verdict::kZero, -0.006, 0.110),
                                 R(Verdict::kZero, 0.069, 0.316),
                                 R(Verdict::kZero, -0.119, 0.529) };
        CHECK(Decide(good) == Decision::kPresent);
        CHECK(Decide(bad) == Decision::kAbsent);

        // Almalexia: not one clean part, so nobody votes and FR stands aside.
        const Reading faint[] = { R(Verdict::kOther, -1.304, 25.187),
                                  R(Verdict::kOther, -22.837, 299.655),
                                  R(Verdict::kOther, 7.693, 24.640) };
        CHECK(Decide(faint) == Decision::kNoVerdict);
        CHECK(Decide({}) == Decision::kNoVerdict);

        // A zero on a NOISY part is not a vote: that fit is somebody else's
        // morphs talking, and acting on it would double a good head.
        const Reading noisyZero[] = { R(Verdict::kZero, 0.01, 1.9) };
        CHECK(Decide(noisyZero) == Decision::kNoVerdict);

        const Reading whisperOn[]  = { R(Verdict::kOther, -0.615, 1.752, 300.0),
                                       R(Verdict::kZero, -0.006, 0.110),
                                       R(Verdict::kZero, 0.069, 0.316),
                                       R(Verdict::kOnce, 1.000, 0.005, 1.0e-6) };
        const Reading whisperOff[] = { R(Verdict::kOnce, 0.994, 0.110),
                                       R(Verdict::kZero, 0.000, 0.005, 1.0e-6) };
        CHECK(Decide(whisperOn) == Decision::kAbsent);
        CHECK(Decide(whisperOff) == Decision::kPresent);
        const Reading realSplit[] = { R(Verdict::kZero, 0.0, 0.1, 5.0),
                                      R(Verdict::kOnce, 1.0, 0.1, 0.5) };
        CHECK(Decide(realSplit) == Decision::kNoVerdict);

        // Split, doubled or odd clean parts: stand aside, every time.
        const Reading split[]   = { R(Verdict::kOnce, 1.0, 0.1), R(Verdict::kZero, 0.0, 0.1) };
        const Reading doubled[] = { R(Verdict::kZero, 0.0, 0.1), R(Verdict::kTwice, 2.0, 0.1) };
        const Reading odd[]     = { R(Verdict::kZero, 0.0, 0.1), R(Verdict::kOther, 0.5, 0.1) };
        const Reading empty[]   = { R(Verdict::kNoData, 0.0, 0.0) };
        CHECK(Decide(split) == Decision::kNoVerdict);
        CHECK(Decide(doubled) == Decision::kNoVerdict);
        CHECK(Decide(odd) == Decision::kNoVerdict);
        CHECK(Decide(empty) == Decision::kNoVerdict);
    }

    {  // After a load the head is judged only once skee's pass has moved it.
        // Untouched: every part fits 0x and nothing moved. That is not a lost
        // sculpt, it is a sculpt that has not arrived, and adding here doubles.
        const auto untouched = Classify(head.data(), head.data(), kVerts, sculpt);
        CHECK(untouched.verdict == Verdict::kZero);
        CHECK(untouched.moved == 0.0);
        const Reading waiting[] = { untouched };
        CHECK(Decide(waiting, true) == Decision::kNoVerdict);
        CHECK(Decide(waiting, false) == Decision::kAbsent);  // an apply's rule

        // skee ran and brought no sculpt: the remainder moved it, the fit is 0x.
        auto lostAfterLoad = head;
        AddRemainder(lostAfterLoad);
        auto ran = Classify(head.data(), lostAfterLoad.data(), kVerts, sculpt);
        CHECK(ran.moved > 0.0);
        ran.residual = 0.1;  // a clean part, as the brows are
        const Reading arrived[] = { ran };
        CHECK(Decide(arrived, true) == Decision::kAbsent);

        // skee ran and brought the sculpt: present, hands off.
        auto kept = Classify(head.data(), With(head, sculpt, 1.0f).data(), kVerts,
                             sculpt);
        const Reading fine[] = { kept };
        CHECK(Decide(fine, true) == Decision::kPresent);

        Reading still = untouched;
        Reading noisy = ran;
        noisy.residual = 5.0;
        const Reading mixed[] = { still, noisy };
        CHECK(Decide(mixed, true) == Decision::kAbsent);
    }

    {  // The cure is the measurement run backwards: a head that reads 0x reads
       // 1x after one Add, on both strides the engine keeps (3 and 4 floats).
        auto lost = head;
        AddRemainder(lost);
        CHECK(Classify(head.data(), lost.data(), kVerts, sculpt).verdict ==
              Verdict::kZero);
        CHECK(Add(lost.data(), kVerts, 3, sculpt) == sculpt.size());
        CHECK(Classify(head.data(), lost.data(), kVerts, sculpt).verdict ==
              Verdict::kOnce);

        std::vector<float> wide(kVerts * 4, 1.0f);
        auto               tall = sculpt;
        tall.push_back({ kVerts, 9.0f, 9.0f, 9.0f });
        CHECK(Add(wide.data(), kVerts, 4, tall) == sculpt.size());
        CHECK(wide[sculpt[1].index * 4 + 0] == 1.0f + sculpt[1].x);
        CHECK(wide[sculpt[1].index * 4 + 3] == 1.0f);  // w is never touched
        CHECK(wide[1 * 4 + 0] == 1.0f);                // nor an unsculpted vertex
        CHECK(Add(nullptr, kVerts, 3, sculpt) == 0);
        CHECK(Add(wide.data(), kVerts, 2, sculpt) == 0);
    }

    CHECK(std::string_view(Label(Verdict::kZero)) == "0x");
    CHECK(std::string_view(Label(Verdict::kOnce)) == "1x");
    CHECK(std::string_view(Label(Verdict::kTwice)) == "2x");

    if (g_failures == 0) {
        std::printf("SculptCheckTests: all passed\n");
        return 0;
    }
    std::printf("SculptCheckTests: %d failure(s)\n", g_failures);
    return 1;
}
