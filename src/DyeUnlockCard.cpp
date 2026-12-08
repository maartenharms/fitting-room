#include "DyeUnlockCard.h"

#include "DyePromotion.h"  // AnnouncesCards: the economy switch gates the cards

#include "DyeCardQueue.h"
#include "DyePalette.h"
#include "EditorStyle.h"  // PlayUISound, for the arrival cue
#include "EditorWindow.h"
#include "FuckCompat.h"
#include "Settings.h"

#include <algorithm>
#include <cmath>  // std::floor - the rules are a whole-number stroke
#include <atomic>
#include <mutex>

namespace OS::DyeUnlockCard {
    namespace {
        // ---- shared state ---------------------------------------------------
        std::mutex        g_lock;
        DyeCardQueue      g_queue;
        std::atomic<bool> g_armed{ false };
        std::atomic<bool> g_enabled{ true };
        std::atomic<bool> g_preview{ false };  // the settings' preview, shown even with the cards switched off

        constexpr float kCardWidth  = 330.0f;
        constexpr float kCardHeight = 66.0f;   // 62, plus room for real padding
        constexpr float kCardGap    = 8.0f;
        constexpr float kTopPad     = 24.0f;   // down from the top of the screen
        // Players asked twice for more padding, because the text sat very close
        // to the edges. It was 10, then 14.
        constexpr float kPad         = 16.0f;
        constexpr float kGapToRarity = 10.0f;  // between "Dye unlocked" and the rarity
        constexpr float kGapToSwatch = 12.0f;  // between the text's right edge and the swatch

        constexpr float kSwatch = 34.0f;

        constexpr float kTextSize = 20.0f;  // the cards' text, in pixels at 1080p

        constexpr float kSlack = 4.0f;

        constexpr float kFadeKnee = 0.25f;

        [[nodiscard]] float Scale() { return std::max(1.0f, FUCK::GetResolutionScale()); }

        // The theme's colours, so the cards look like the rest of FLICK's HUD
        [[nodiscard]] ImVec4 Theme(ImGuiCol a_col) { return OS::ui::StyleColor(a_col); }

        [[nodiscard]] ImVec4 Fade(ImVec4 a_col, float a_alpha) {
            a_col.w *= a_alpha;
            return a_col;
        }

        [[nodiscard]] ImVec4 Rgb(std::uint8_t a_r, std::uint8_t a_g, std::uint8_t a_b) {
            return ImVec4(a_r / 255.0f, a_g / 255.0f, a_b / 255.0f, 1.0f);
        }

        void DrawCard(const DyeCard& a_card, const ImVec2& a_min, float a_alpha,
                      float a_scale) {
            if (a_alpha <= 0.0f) {
                return;
            }
            const ImVec2 max(a_min.x + kCardWidth * a_scale,
                             a_min.y + kCardHeight * a_scale);

            OS::ui::FadeRectLeft(a_min, max,
                                 Fade(Theme(ImGuiCol_WindowBg), a_alpha),
                                 kFadeKnee);

            const bool   isMore = a_card.kind == DyeCardKind::kMore;
            const ImVec4 accent = isMore ? Theme(ImGuiCol_CheckMark)
                                         : Rgb(a_card.r, a_card.g, a_card.b);

            const float textRight = max.x - (kPad + kSwatch + kGapToSwatch) * a_scale;

            if (!isMore) {
                const ImVec2 swMax(max.x - kPad * a_scale,
                                   a_min.y + (kCardHeight + kSwatch) * 0.5f * a_scale);
                const ImVec2 swMin(swMax.x - kSwatch * a_scale, swMax.y - kSwatch * a_scale);
                OS::ui::RectFilled(swMin, swMax, OS::ui::Col(Fade(accent, a_alpha)));
                if (a_card.secondSet) {
                    FUCK::DrawTriangleFilled(
                        ImVec2(swMax.x, swMin.y), swMax, ImVec2(swMin.x, swMax.y),
                        Fade(Rgb(a_card.r2, a_card.g2, a_card.b2), a_alpha));
                }
                FUCK::DrawRect(swMin, swMax,
                               Fade(Theme(ImGuiCol_Border), a_alpha), 0.0f,
                               std::max(1.0f, a_scale));
            }

            const float stroke = std::max(2.0f, std::floor(a_scale * 1.5f));
            OS::ui::FadeRectLeft(a_min, ImVec2(max.x, a_min.y + stroke),
                                 Fade(Theme(ImGuiCol_Separator), a_alpha), kFadeKnee);
            OS::ui::FadeRectLeft(ImVec2(a_min.x, max.y - stroke), max,
                                 Fade(Theme(ImGuiCol_Separator), a_alpha), kFadeKnee);

            const float line = OS::ui::FontSize();

            if (isMore) {
                const std::string more =
                    OS::ui::FormatF("$MFR_DyeCard_More"_T, static_cast<int>(a_card.more));
                OS::ui::TextAt(ImVec2(textRight - OS::ui::CalcTextWidth(more.c_str()),
                                      a_min.y + (kCardHeight * a_scale - line) * 0.5f),
                               OS::ui::Col(Fade(Theme(ImGuiCol_Text), a_alpha)),
                               more.c_str());
                return;
            }

            const float block = line * 2.0f + line * 0.25f;
            const float topY  = a_min.y + (kCardHeight * a_scale - block) * 0.5f;

            OS::ui::TextAt(ImVec2(textRight - OS::ui::CalcTextWidth(a_card.name.c_str()), topY),
                           OS::ui::Col(Fade(Theme(ImGuiCol_Text), a_alpha)),
                           a_card.name.c_str());

            const char* const unlocked  = "$MFR_DyeCard_Unlocked"_T;
            const float       subY      = topY + line * 1.25f;
            const float       unlockedW = OS::ui::CalcTextWidth(unlocked);
            const float       pairW =
                unlockedW + (a_card.rarity.empty()
                                 ? 0.0f
                                 : kGapToRarity * a_scale +
                                       OS::ui::CalcTextWidth(a_card.rarity.c_str()));
            const float pairX = textRight - pairW;
            OS::ui::TextAt(ImVec2(pairX, subY),
                           OS::ui::Col(Fade(Theme(ImGuiCol_CheckMark), a_alpha)),
                           unlocked);
            if (!a_card.rarity.empty()) {
                OS::ui::TextAt(ImVec2(pairX + unlockedW + kGapToRarity * a_scale, subY),
                               OS::ui::Col(Fade(Theme(ImGuiCol_TextDisabled), a_alpha)),
                               a_card.rarity.c_str());
            }
        }

        // ---- the window ----------------------------------------------------
        class CardWindow final : public FUCK::IWindow {
        public:
            const char* Id() const override { return "DyeUnlockCards"; }
            const char* Title() const override { return "$MFR_DyeCardsTitle"_T; }

            bool IsOpen() const override {
                if (!g_enabled.load(std::memory_order_relaxed) && !g_preview.load(std::memory_order_relaxed)) {
                    return false;
                }
                // Nor under FLICK's menu, as a card's time starts when it's first drawn and would run out behind it
                if (OS::EditorWindow::IsOpen() || FUCK::IsMenuOpen()) {
                    return false;
                }
                std::scoped_lock lk(g_lock);
                if (g_queue.Empty()) {
                    g_preview.store(false, std::memory_order_relaxed);
                    return false;
                }
                return true;
            }
            void SetOpen(bool) override {}

            FUCK::WindowFlags GetFlags() const override {
                using F = FUCK::WindowFlags;
                return static_cast<F>(static_cast<unsigned>(F::kNoDecoration) |
                                      static_cast<unsigned>(F::kNoBackground) |
                                      static_cast<unsigned>(F::kNoMove) |
                                      static_cast<unsigned>(F::kNoResize) |
                                      static_cast<unsigned>(F::kPassInputToGame) |
                                      static_cast<unsigned>(F::kRenderDuringTM) |
                                      static_cast<unsigned>(F::kCloseOnGameMenu) |
                                      static_cast<unsigned>(F::kIgnoreUserScale));
            }

            ImVec2 GetDefaultSize() const override {
                const float s    = Scale();
                std::size_t rows = 5;
                {
                    std::scoped_lock lk(g_lock);
                    rows = std::max<std::size_t>(1, g_queue.Timing().maxVisible);
                }
                return ImVec2(kCardWidth * s + kSlack,
                              (kCardHeight + kCardGap) * static_cast<float>(rows) * s +
                                  kSlack * 2.0f);
            }

            ImVec2 GetDefaultPos() const override {
                const ImVec2 d = FUCK::GetDisplaySize();
                const float  s = Scale();
                return ImVec2(std::max(0.0f, d.x - kCardWidth * s - kSlack),
                              kTopPad * s - kSlack);
            }

            void Draw() override {
                const double now = FUCK::GetTime();
                const float  s   = Scale();

                std::vector<DyeCard> snapshot;
                std::vector<float>   alphas;
                std::vector<float>   slides;
                bool                 woke = false;
                {
                    std::scoped_lock lk(g_lock);
                    g_queue.Tick(now);
                    woke     = g_queue.WokeFromEmpty();
                    snapshot = g_queue.Visible();
                    alphas.reserve(snapshot.size());
                    slides.reserve(snapshot.size());
                    for (const auto& c : snapshot) {
                        alphas.push_back(g_queue.AlphaOf(c, now));
                        slides.push_back(g_queue.SlideOf(c, now));
                    }
                }

                if (woke) {
                    const auto& snd = OS::Settings::GetSingleton().dyeCardSound;
                    if (!snd.empty()) {
                        EditorStyle::PlayUISound(snd.c_str());
                    }
                }

                // Text sized to the card, as the framework's own size is a menu's and crowded it
                FUCK::PushFont(FUCK::GetFont(FUCK::Font::kRegular), kTextSize * s);
                const ImVec2 origin = FUCK::GetCursorScreenPos();
                const ImVec2 disp   = FUCK::GetDisplaySize();
                const float  right  =
                    std::min(origin.x + FUCK::GetContentRegionAvail().x, disp.x);
                const float  left   = right - kCardWidth * s;

                for (std::size_t i = 0; i < snapshot.size(); ++i) {
                    const ImVec2 at(left + slides[i] * kCardWidth * s,
                                    origin.y + kSlack +
                                        static_cast<float>(i) * (kCardHeight + kCardGap) * s);
                    DrawCard(snapshot[i], at, alphas[i], s);
                }
                FUCK::PopFont();
            }
        };

        CardWindow g_window;
    }  // namespace

    void Register() {
        ApplySettings();
        FUCK::RegisterWindow(&g_window);
        spdlog::info("Dye unlock cards: registered as a FUCK IWindow, so an earned "
                     "colour can be announced during gameplay.");
    }

    void ApplySettings() {
        const auto&   cfg = OS::Settings::GetSingleton();
        DyeCardTiming t;
        t.maxVisible = static_cast<std::size_t>(std::clamp(cfg.dyeCardMax, 1, 8));
        t.dwellSec   = std::clamp(cfg.dyeCardDwell, 2.0f, 20.0f);
        t.burstCap   = static_cast<std::size_t>(std::clamp(cfg.dyeCardBurst, 2, 12));
        {
            std::scoped_lock lk(g_lock);
            g_queue.SetTiming(t);
        }
        const bool on = OS::AnnouncesCards(cfg.dyeUnlocks, cfg.dyeUnlockCards);
        g_enabled.store(on, std::memory_order_relaxed);
        if (!on) {
            // Switched off mid-session: what is already on screen goes too,
            // rather than finishing its dwell after the player said stop.
            std::scoped_lock lk(g_lock);
            g_queue.Clear();
        }
    }

    void Preview() {
        const auto palette = OS::DyePalette::Snapshot();
        if (palette.empty()) {
            spdlog::warn("Dye unlock cards: preview asked for, but the palette is "
                         "empty. Check that a Dyes directory is reachable.");
            return;
        }
        std::size_t want = 3;
        {
            std::scoped_lock lk(g_lock);
            want = std::min<std::size_t>(g_queue.Timing().maxVisible, 3);
        }
        want = std::max<std::size_t>(1, std::min(want, palette.size()));

        std::vector<DyeCard> cards;
        cards.reserve(want);
        const std::size_t step = std::max<std::size_t>(1, palette.size() / want);
        for (std::size_t i = 0; i < want; ++i) {
            const auto& dye = palette[std::min(i * step, palette.size() - 1)];
            DyeCard     c;
            c.kind      = DyeCardKind::kColour;
            c.id        = dye.id;
            c.name      = dye.name;
            c.rarity    = dye.rarity;
            c.r         = dye.colour.r;
            c.g         = dye.colour.g;
            c.b         = dye.colour.b;
            c.secondSet = dye.colour.secondSet;
            c.r2        = dye.colour.r2;
            c.g2        = dye.colour.g2;
            c.b2        = dye.colour.b2;
            cards.push_back(std::move(c));
        }
        {
            std::scoped_lock lk(g_lock);
            g_queue.Push(std::move(cards), 0.0);
        }
        g_preview.store(true, std::memory_order_relaxed);
        spdlog::info("Dye unlock cards: preview queued with {} sample colour(s).",
                     want);
    }

    void Arm() { g_armed.store(true, std::memory_order_release); }
    bool Armed() { return g_armed.load(std::memory_order_acquire); }

    void Forget() {
        g_armed.store(false, std::memory_order_release);
        std::scoped_lock lk(g_lock);
        g_queue.Clear();
    }

    void Announce(const std::vector<std::string>& a_ids) {
        if (a_ids.empty()) {
            return;
        }
        if (!g_armed.load(std::memory_order_acquire)) {
            spdlog::info("Dye unlock cards: {} colour(s) taken as the baseline, as the announcer isn't armed yet",
                         a_ids.size());
            return;
        }
        if (!g_enabled.load(std::memory_order_relaxed)) {
            return;
        }

        std::vector<DyeCard> cards;
        cards.reserve(a_ids.size());
        for (const auto& id : a_ids) {
            const auto dye = OS::DyePalette::Find(id);
            if (!dye) {
                spdlog::warn("Dye unlock cards: earned id \"{}\" is not in the "
                             "palette, so it gets no card. It is still earned.",
                             id);
                continue;
            }
            DyeCard c;
            c.kind      = DyeCardKind::kColour;
            c.id        = id;
            c.name      = dye->name;
            c.rarity    = dye->rarity;
            c.r         = dye->colour.r;
            c.g         = dye->colour.g;
            c.b         = dye->colour.b;
            c.secondSet = dye->colour.secondSet;
            c.r2        = dye->colour.r2;
            c.g2        = dye->colour.g2;
            c.b2        = dye->colour.b2;
            cards.push_back(std::move(c));
        }
        if (cards.empty()) {
            return;
        }
        const std::size_t n = cards.size();
        {
            std::scoped_lock lk(g_lock);
            g_queue.Push(std::move(cards), 0.0);
        }
        spdlog::info("Dye unlock cards: announcing {} newly earned colour(s).", n);
    }
}  // namespace OS::DyeUnlockCard
