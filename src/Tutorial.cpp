#include "Tutorial.h"

#include "EditorStyle.h"   // the cue when a step is satisfied
#include "FuckCompat.h"
#include "MenuStudioApi.h"
#include "Settings.h"
#include "TutorialPlan.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string>
#include <vector>

namespace OS::Tutorial {
    namespace {
        using TutorialPlan::Id;

        struct Step {
            const char* body;
            Anchor      at{ Anchor::kNone };
            Action      need{ Action::kNone };
            bool        asks{ false };
            Requires    wants{ Requires::kNone };
            Anchor      also{ Anchor::kNone };
        };

        constexpr ImVec4 kHighlight{ 1.0f, 0.82f, 0.2f, 1.0f };

        constexpr std::array kWelcomeSteps{
            Step{ "$MFR_Tut_Welcome1", Anchor::kNone, Action::kNone, /*asks*/ true },
            Step{ "$MFR_Tut_Welcome2Do", Anchor::kRail, Action::kOpenedPage },
        };

        constexpr std::array kOutfitsSteps{
            Step{ "$MFR_Tut_Outfits1", Anchor::kOutfitTabs, Action::kNone,
                  /*asks*/ false, Requires::kNone, Anchor::kAddOutfitTab },
            Step{ "$MFR_Tut_Outfits2Do", Anchor::kSlotRow, Action::kSelectedSlot },
            Step{ "$MFR_Tut_Outfits3Do", Anchor::kTargetName, Action::kOpenedRoster,
                  /*asks*/ false, Requires::kOtherTargets },
            Step{ "$MFR_Tut_Outfits4", Anchor::kApply },
        };

        constexpr std::array kDyeSteps{
            Step{ "$MFR_Tut_Dye1", Anchor::kDyeTiles },
            Step{ "$MFR_Tut_Dye2Do", Anchor::kDyeTiles, Action::kSelectedDyeStripe },
            Step{ "$MFR_Tut_Dye3Do", Anchor::kDyePalette, Action::kPickedDyeColour },
            Step{ "$MFR_Tut_Dye4" },
        };

        constexpr std::array kPresetsSteps{
            Step{ "$MFR_Tut_Presets1", Anchor::kPresetList },
            Step{ "$MFR_Tut_Presets2", Anchor::kPresetTabs },
            Step{ "$MFR_Tut_Presets3Do", Anchor::kPresetList, Action::kTriedPreset },
            Step{ "$MFR_Tut_Presets4" },
        };

        constexpr std::array kRulesSteps{
            Step{ "$MFR_Tut_Rules1" },
            Step{ "$MFR_Tut_Rules2Do", Anchor::kNewRuleButton, Action::kMadeRule,
                  /*asks*/ false, Requires::kNone, Anchor::kRuleStarters },
            Step{ "$MFR_Tut_Rules3Do", Anchor::kRuleAddCondition, Action::kAddedCondition },
            Step{ "$MFR_Tut_Rules4Do", Anchor::kRuleAddEffect, Action::kAddedEffect },
            Step{ "$MFR_Tut_Rules5", Anchor::kRuleList },
            Step{ "$MFR_Tut_Rules6", Anchor::kRuleList },
        };

        constexpr std::array kShapeSteps{
            Step{ "$MFR_Tut_Shape1" },
            Step{ "$MFR_Tut_Shape2", Anchor::kShapeSliders },
            Step{ "$MFR_Tut_Shape3Do", Anchor::kShapeSliders, Action::kMovedShapeSlider },
        };

        constexpr std::array kOverlaysSteps{
            Step{ "$MFR_Tut_Ovl1", Anchor::kOverlayLayers },
            Step{ "$MFR_Tut_Ovl2Do", Anchor::kOverlayLayers, Action::kSelectedOverlayLayer },
            Step{ "$MFR_Tut_Ovl3Do", Anchor::kOverlayTextures, Action::kPickedOverlayTexture },
            Step{ "$MFR_Tut_Ovl4", Anchor::kMakeupSections },
        };

        // The send-off. Two cards: what is left to discover, and a thank you.
        constexpr std::array kClosingSteps{
            Step{ "$MFR_Tut_Closing1", Anchor::kMenuStudioSettings },
            Step{ "$MFR_Tut_Closing2" },
        };

        // "Pick a preset on the left to begin" is what the empty page already
        // says, so the first step asks for it rather than repeating it.
        constexpr std::array kBodyStudioSteps{
            Step{ "$MFR_Tut_Body1Do", Anchor::kBodyLibrary, Action::kPickedBodyPreset },
            Step{ "$MFR_Tut_Body2" },
            Step{ "$MFR_Tut_Body3" },
        };

        constexpr std::array kLooksSteps{
            Step{ "$MFR_Tut_Looks1", Anchor::kLooksLibrary },
            Step{ "$MFR_Tut_Looks2Do", Anchor::kLooksLibrary, Action::kSelectedLook,
                  /*asks*/ false, Requires::kSavedLooks },
            Step{ "$MFR_Tut_Looks3", Anchor::kLooksParts, Action::kNone,
                  /*asks*/ false, Requires::kSavedLooks },
            Step{ "$MFR_Tut_Looks4", Anchor::kLooksSave },
        };

        static_assert(kWelcomeSteps.size() <= TutorialPlan::kMaxSteps);
        static_assert(kOutfitsSteps.size() <= TutorialPlan::kMaxSteps);
        static_assert(kDyeSteps.size() <= TutorialPlan::kMaxSteps);
        static_assert(kPresetsSteps.size() <= TutorialPlan::kMaxSteps);
        static_assert(kRulesSteps.size() <= TutorialPlan::kMaxSteps);
        static_assert(kShapeSteps.size() <= TutorialPlan::kMaxSteps);
        static_assert(kBodyStudioSteps.size() <= TutorialPlan::kMaxSteps);
        static_assert(kOverlaysSteps.size() <= TutorialPlan::kMaxSteps);
        static_assert(kLooksSteps.size() <= TutorialPlan::kMaxSteps);
        static_assert(kClosingSteps.size() <= TutorialPlan::kMaxSteps);

        template <std::size_t N>
        [[nodiscard]] constexpr std::size_t CountEligible(const std::array<Step, N>& a_steps,
                                                          Requires a_absent) {
            std::size_t n = 0;
            for (const Step& s : a_steps) {
                if (s.wants == Requires::kNone || s.wants != a_absent) {
                    ++n;
                }
            }
            return n;
        }

        static_assert(CountEligible(kOutfitsSteps, Requires::kNone) == 4,
                      "with a follower present the Outfits tutorial is four cards");
        static_assert(CountEligible(kOutfitsSteps, Requires::kOtherTargets) == 3,
                      "with nobody but the player it is three, and the roster step "
                      "is the one that goes: it waits on a control the editor does "
                      "not draw for a one-entry list");
        static_assert(CountEligible(kWelcomeSteps, Requires::kOtherTargets) ==
                          kWelcomeSteps.size(),
                      "no other tutorial depends on there being a follower");
        static_assert(CountEligible(kRulesSteps, Requires::kNone) == 6,
                      "the Rules tutorial is six cards, three of which build one "
                      "rule: make it, condition it, then give it something to do");
        static_assert(CountEligible(kRulesSteps, Requires::kOtherTargets) ==
                          kRulesSteps.size(),
                      "and none of them depends on the session, so a save with "
                      "rules already in it gets the same six");
        static_assert(CountEligible(kDyeSteps, Requires::kOtherTargets) == kDyeSteps.size());
        static_assert(CountEligible(kShapeSteps, Requires::kOtherTargets) ==
                      kShapeSteps.size());
        static_assert(CountEligible(kOverlaysSteps, Requires::kOtherTargets) ==
                      kOverlaysSteps.size());
        static_assert(CountEligible(kLooksSteps, Requires::kNone) == 4,
                      "with a look already saved the Looks tutorial is four cards");
        static_assert(CountEligible(kLooksSteps, Requires::kSavedLooks) == 2,
                      "on an empty library it is two: what a look is, and how to "
                      "save one. The pick step goes because there is nothing in the "
                      "list to click, and the parts step goes because its anchor is "
                      "only published beside a selected look");
        static_assert(CountEligible(kLooksSteps, Requires::kOtherTargets) ==
                          kLooksSteps.size(),
                      "and none of it depends on there being a follower, because "
                      "a look is the player's whoever is being edited");

        [[nodiscard]] std::span<const Step> StepsFor(Id a_id) {
            switch (a_id) {
                case Id::kWelcome:
                    return kWelcomeSteps;
                case Id::kOutfits:
                    return kOutfitsSteps;
                case Id::kDye:
                    return kDyeSteps;
                case Id::kPresets:
                    return kPresetsSteps;
                case Id::kRules:
                    return kRulesSteps;
                case Id::kShape:
                    return kShapeSteps;
                case Id::kBodyStudio:
                    return kBodyStudioSteps;
                case Id::kOverlays:
                    return kOverlaysSteps;
                case Id::kLooks:
                    return kLooksSteps;
                case Id::kClosing:
                    return kClosingSteps;
                case Id::kCount:
                    break;
            }
            return {};
        }

        [[nodiscard]] Id ForPane(EditorGate::PaneMode a_mode) {
            switch (a_mode) {
                case EditorGate::PaneMode::kStyles:
                    return Id::kOutfits;
                case EditorGate::PaneMode::kDye:
                    return Id::kDye;
                case EditorGate::PaneMode::kPresets:
                    return Id::kPresets;
                case EditorGate::PaneMode::kRules:
                    return Id::kRules;
                case EditorGate::PaneMode::kShape:
                    return Id::kShape;
                case EditorGate::PaneMode::kBodyStudio:
                    return Id::kBodyStudio;
                case EditorGate::PaneMode::kOverlays:
                    return Id::kOverlays;
                case EditorGate::PaneMode::kProfiles:
                    return Id::kLooks;
            }
            return Id::kCount;
        }

        [[nodiscard]] bool* FlagPtr(Settings& a_cfg, Id a_id) {
            bool* p = nullptr;
            switch (a_id) {
                case Id::kWelcome:
                    p = &a_cfg.tutorialWelcome;
                    break;
                case Id::kOutfits:
                    p = &a_cfg.tutorialOutfits;
                    break;
                case Id::kDye:
                    p = &a_cfg.tutorialDye;
                    break;
                case Id::kPresets:
                    p = &a_cfg.tutorialPresets;
                    break;
                case Id::kRules:
                    p = &a_cfg.tutorialRules;
                    break;
                case Id::kShape:
                    p = &a_cfg.tutorialShape;
                    break;
                case Id::kBodyStudio:
                    p = &a_cfg.tutorialBodyStudio;
                    break;
                case Id::kOverlays:
                    p = &a_cfg.tutorialOverlays;
                    break;
                case Id::kLooks:
                    p = &a_cfg.tutorialLooks;
                    break;
                case Id::kClosing:
                    p = &a_cfg.tutorialClosing;
                    break;
                case Id::kCount:
                    break;
            }
            return p;
        }

        [[nodiscard]] std::uint32_t SeenMask() {
            auto&         cfg  = Settings::GetSingleton();
            std::uint32_t seen = TutorialPlan::kNothingSeen;
            for (auto raw = static_cast<std::uint8_t>(Id::kWelcome);
                 raw < static_cast<std::uint8_t>(Id::kCount); ++raw) {
                const auto id = static_cast<Id>(raw);
                if (const bool* p = FlagPtr(cfg, id); p && *p) {
                    seen = TutorialPlan::MarkSeen(seen, id);
                }
            }
            return seen;
        }

        void MarkDone(Id a_id) {
            auto& cfg = Settings::GetSingleton();
            if (bool* p = FlagPtr(cfg, a_id)) {
                *p = true;
                cfg.Save();
            }
        }

        Id          g_active{ Id::kCount };   // kCount means nothing is up
        Id          g_pending{ Id::kCount };  // asked for, not yet opened
        std::size_t g_step{ 0 };
        bool                 g_firedThisVisit{ false };
        EditorGate::PaneMode g_lastPane{ EditorGate::PaneMode::kStyles };
        bool                 g_paneKnown{ false };
        // A read card is owed its modal, and only window scope may open one.
        bool g_wantCard{ false };
        bool g_cardSeen{ false };

        constexpr const char* kPopupId = "tutorial";

        struct AnchorRect {
            ImVec2        min{};
            ImVec2        max{};
            std::uint64_t frame{ 0 };
        };
        std::array<AnchorRect, static_cast<std::size_t>(Anchor::kCount)> g_anchors{};
        std::uint64_t                                                    g_frame{ 1 };

        std::array<bool, static_cast<std::size_t>(Requires::kCount)> g_facts{ true, true };

        std::array<std::uint8_t, TutorialPlan::kMaxSteps> g_plan{};
        std::size_t                                      g_planCount{ 0 };

        struct Excluded {
            bool   on{ false };
            ImVec2 lo{};
            ImVec2 hi{};
        };

        [[nodiscard]] bool Overlaps(const ImVec2& a_lo, const ImVec2& a_hi,
                                    const Excluded& a_ex) {
            return a_ex.on && a_ex.hi.x > a_lo.x && a_ex.lo.x < a_hi.x &&
                   a_ex.hi.y > a_lo.y && a_ex.lo.y < a_hi.y;
        }

        void FillMinus(const ImVec2& a_lo, const ImVec2& a_hi, const Excluded& a_ex,
                       ImU32 a_col, float a_rounding) {
            if (a_hi.x <= a_lo.x || a_hi.y <= a_lo.y) {
                return;
            }
            if (!Overlaps(a_lo, a_hi, a_ex)) {
                FUCK::DrawScreenRectFilled(a_lo, a_hi, a_col, a_rounding);
                return;
            }
            const float x0 = std::max(a_lo.x, a_ex.lo.x);
            const float x1 = std::min(a_hi.x, a_ex.hi.x);
            const float y0 = std::max(a_lo.y, a_ex.lo.y);
            const float y1 = std::min(a_hi.y, a_ex.hi.y);
            if (y0 > a_lo.y) {
                FUCK::DrawScreenRectFilled(a_lo, ImVec2(a_hi.x, y0), a_col, 0.0f);
            }
            if (y1 < a_hi.y) {
                FUCK::DrawScreenRectFilled(ImVec2(a_lo.x, y1), a_hi, a_col, 0.0f);
            }
            if (x0 > a_lo.x) {
                FUCK::DrawScreenRectFilled(ImVec2(a_lo.x, y0), ImVec2(x0, y1), a_col, 0.0f);
            }
            if (x1 < a_hi.x) {
                FUCK::DrawScreenRectFilled(ImVec2(x1, y0), ImVec2(a_hi.x, y1), a_col, 0.0f);
            }
        }

        void DrawRing(Anchor a_anchor, const Excluded& a_ex) {
            if (a_anchor == Anchor::kNone || a_anchor == Anchor::kCount) {
                return;
            }
            const auto& rect = g_anchors[static_cast<std::size_t>(a_anchor)];
            if (rect.frame != g_frame) {
                return;  // not drawn this frame, so there is nothing to point at
            }
            const float scale = std::max(1.0f, FUCK::GetResolutionScale());
            const float pad = 6.0f * scale;
            const float wave =
                0.5f + 0.5f * std::sin(static_cast<float>(FUCK::GetTime()) * 3.4f);
            const ImVec2 lo(rect.min.x - pad, rect.min.y - pad);
            const ImVec2 hi(rect.max.x + pad, rect.max.y + pad);
            const float  rounding = OS::ui::FrameRounding();

            ImVec4 fill = kHighlight;
            fill.w      = 0.10f + 0.10f * wave;
            FillMinus(lo, hi, a_ex, OS::ui::Col(fill), rounding);

            const float  t    = 3.0f * scale;
            const ImU32  line = OS::ui::Col(ImVec4{ kHighlight.x, kHighlight.y, kHighlight.z,
                                                   0.65f + 0.35f * wave });
            FillMinus(lo, ImVec2(hi.x, lo.y + t), a_ex, line, 0.0f);
            FillMinus(ImVec2(lo.x, hi.y - t), hi, a_ex, line, 0.0f);
            FillMinus(ImVec2(lo.x, lo.y + t), ImVec2(lo.x + t, hi.y - t), a_ex, line, 0.0f);
            FillMinus(ImVec2(hi.x - t, lo.y + t), ImVec2(hi.x, hi.y - t), a_ex, line, 0.0f);
        }

        std::vector<std::string> WrapToWidth(const char* a_text, float a_maxW) {
            std::vector<std::string> lines;
            if (!a_text || !*a_text) {
                return lines;
            }
            const std::string text{ a_text };
            std::string       line;
            std::size_t       i = 0;
            while (i < text.size()) {
                const std::size_t space = text.find(' ', i);
                const std::string word =
                    text.substr(i, space == std::string::npos ? std::string::npos : space - i);
                const std::string candidate = line.empty() ? word : line + " " + word;
                if (!line.empty() && OS::ui::CalcTextWidth(candidate.c_str()) > a_maxW) {
                    lines.push_back(line);
                    line = word;
                } else {
                    line = candidate;
                }
                if (space == std::string::npos) {
                    break;
                }
                i = space + 1;
            }
            if (!line.empty()) {
                lines.push_back(line);
            }
            return lines;
        }

        // Without Menu Studio's strip, FR draws its own gear on the rail
        [[nodiscard]] bool MenuStudioStripShown() {
            return FUCK::IsPluginWindowOpen("Menu Studio", "MS_ActionBar");
        }

        [[nodiscard]] Anchor Placed(Anchor a_anchor) {
            return a_anchor == Anchor::kMenuStudioSettings && !MenuStudioStripShown() ? Anchor::kRailSettings : a_anchor;
        }

        [[nodiscard]] const char* Body(const Step& a_step) {
            return Placed(a_step.at) == Anchor::kRailSettings ? "$MFR_Tut_Closing1Solo" : a_step.body;
        }

        void DrawRings(const Step& a_step, const Excluded& a_ex) {
            if (a_step.at == Anchor::kMenuStudioSettings || a_step.also == Anchor::kMenuStudioSettings) {
                float r[4]{};
                if (MenuStudioApi::ActionRect("MenuStudio.Settings", r)) {
                    PublishAnchor(Anchor::kMenuStudioSettings, ImVec2(r[0], r[1]), ImVec2(r[2], r[3]));
                }
            }
            DrawRing(Placed(a_step.at), a_ex);
            DrawRing(Placed(a_step.also), a_ex);
        }

        [[nodiscard]] constexpr bool Retryable(Requires a_wants) {
            return a_wants == Requires::kSavedLooks;
        }

        [[nodiscard]] bool Holds(const Step& a_step) {
            return a_step.wants == Requires::kNone ||
                   g_facts[static_cast<std::size_t>(a_step.wants)];
        }

        [[nodiscard]] std::size_t EligibleCount(Id a_id) {
            std::size_t n = 0;
            for (const Step& s : StepsFor(a_id)) {
                if (Holds(s)) {
                    ++n;
                }
            }
            return n;
        }

        [[nodiscard]] std::size_t RetryableTotal(Id a_id) {
            std::size_t n = 0;
            for (const Step& s : StepsFor(a_id)) {
                if (Holds(s) || Retryable(s.wants)) {
                    ++n;
                }
            }
            return n;
        }

        void BuildPlan(Id a_id) {
            g_planCount      = 0;
            const auto steps = StepsFor(a_id);
            for (std::size_t i = 0; i < steps.size() && g_planCount < g_plan.size(); ++i) {
                if (Holds(steps[i])) {
                    g_plan[g_planCount++] = static_cast<std::uint8_t>(i);
                }
            }
        }

        // The step the player is on, resolved through the plan.
        [[nodiscard]] const Step& CurStep(std::span<const Step> a_steps) {
            return a_steps[g_plan[g_step]];
        }

        void Finish(bool a_skipped) {
            if (g_active != Id::kCount &&
                TutorialPlan::ShouldMarkSeen(g_planCount, RetryableTotal(g_active),
                                             a_skipped)) {
                MarkDone(g_active);
            }
            g_active    = Id::kCount;
            g_step      = 0;
            g_planCount = 0;
        }

        void Decline() {
            auto& cfg      = Settings::GetSingleton();
            cfg.tutorialsOn = false;
            cfg.Save();
            g_active = Id::kCount;
            g_step   = 0;
        }

        [[nodiscard]] bool OnActionStep() {
            if (g_active == Id::kCount) {
                return false;
            }
            return g_step < g_planCount && CurStep(StepsFor(g_active)).need != Action::kNone;
        }

        void WantCardIfReading() {
            if (!OnActionStep() && g_active != Id::kCount) {
                g_wantCard = true;
            }
        }

        void Advance() {
            if (g_step + 1 >= g_planCount) {
                Finish(false);
                return;
            }
            ++g_step;
            WantCardIfReading();
        }
    }  // namespace

    void PublishAnchor(Anchor a_anchor, const ImVec2& a_min, const ImVec2& a_max) {
        if (a_anchor == Anchor::kNone || a_anchor == Anchor::kCount) {
            return;
        }
        auto& slot = g_anchors[static_cast<std::size_t>(a_anchor)];
        slot.min   = a_min;
        slot.max   = a_max;
        slot.frame = g_frame;
    }

    void SetRequirement(Requires a_requirement, bool a_met) {
        if (a_requirement == Requires::kNone || a_requirement == Requires::kCount) {
            return;
        }
        g_facts[static_cast<std::size_t>(a_requirement)] = a_met;
    }

    void NotifyAction(Action a_action) {
        if (a_action == Action::kNone || !OnActionStep()) {
            return;
        }
        if (CurStep(StepsFor(g_active)).need != a_action) {
            return;  // the player did something else, which is allowed
        }
        const Id was = g_active;
        EditorStyle::PlayUISound("UIMenuOK");
        Advance();
        if (was == Id::kWelcome && g_active == Id::kCount) {
            g_firedThisVisit = false;
        }
    }

    void DrawBanner() {
        if (!OnActionStep()) {
            return;
        }
        const auto steps = StepsFor(g_active);
        const char*  skipLabel = "$MFR_Tut_Skip"_T;
        const ImVec2 rowP0     = FUCK::GetCursorScreenPos();
        const float  avail     = FUCK::GetContentRegionAvail().x;
        const float  gap       = OS::ui::ItemSpacing().x;
        // Skip's width as last drawn, or an estimate before it has been
        static float s_skipW = 0.0f;
        const float  skipW =
            s_skipW > 0.0f ? s_skipW : OS::ui::CalcTextWidth(skipLabel) + OS::ui::FramePadding().x * 2.0f;
        const float textW  = std::max(1.0f, avail - skipW - gap);
        const float frameH = OS::ui::ButtonHeight();

        // Nudged down by half the difference so a one-line instruction sits
        // level with the button beside it rather than riding its top edge.
        const float lineTop =
            rowP0.y + std::max(0.0f, (frameH - OS::ui::FontSize()) * 0.5f);
        FUCK::SetCursorScreenPos(ImVec2(rowP0.x, lineTop));
        OS::ui::PushStyleColor(ImGuiCol_Text, kHighlight);
        const std::vector<std::string> lines =
            WrapToWidth(FUCK::Translate(Body(CurStep(steps))), textW);
        float lastLineW = 0.0f;
        float y         = lineTop;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            FUCK::SetCursorScreenPos(ImVec2(rowP0.x, y));
            FUCK::TextUnformatted(lines[i].c_str());
            if (i + 1 == lines.size()) {
                lastLineW = OS::ui::CalcTextWidth(lines[i].c_str());
            }
            y += OS::ui::FontSize();
        }
        FUCK::PopStyleColor();
        // The ink of the last line, which is what Skip has to sit beside, and
        // the bottom of the block, which is what the separator has to clear.
        const ImVec2 textMax(rowP0.x + lastLineW, y);

        const float skipX = lines.size() > 1
                                ? rowP0.x + avail - skipW
                                : std::min(textMax.x + gap, rowP0.x + avail - skipW);
        FUCK::SetCursorScreenPos(ImVec2(skipX, rowP0.y));
        const auto   skip    = OS::ui::Button(skipLabel);
        s_skipW              = skip.max.x - skip.min.x;
        const bool   skipped = skip.clicked;
        const ImVec2 skipMax = skip.max;

        FUCK::SetCursorScreenPos(ImVec2(rowP0.x, std::max(textMax.y, skipMax.y)));
        FUCK::Spacing();
        FUCK::Separator();
        if (skipped) {
            Finish(true);
        }
    }

    bool ShowRailOnly() { return g_active == Id::kWelcome; }

    void OnEditorOpened() {
        g_active        = Id::kCount;
        g_pending       = Id::kCount;
        g_step          = 0;
        g_planCount     = 0;
        g_wantCard       = false;
        g_cardSeen       = false;
        g_firedThisVisit = false;
        g_paneKnown      = false;
    }

    void ResetAll() {
        auto& cfg = Settings::GetSingleton();
        cfg.tutorialsOn = true;
        for (auto raw = static_cast<std::uint8_t>(Id::kWelcome);
             raw < static_cast<std::uint8_t>(Id::kCount); ++raw) {
            if (bool* p = FlagPtr(cfg, static_cast<Id>(raw))) {
                *p = false;
            }
        }
        cfg.Save();
        OnEditorOpened();
    }

    void Draw(EditorGate::PaneMode a_mode, bool a_pageReady) {
        const bool otherPopup =
            g_active == Id::kCount && FUCK::IsPopupOpen(nullptr, FUCK::PopupFlags::kAnyPopup);

        if (!g_paneKnown || a_mode != g_lastPane) {
            // Ended unseen, so it runs again on return. Read cards are modal, so only an action step can be up here
            if (g_paneKnown && g_active != Id::kCount && g_active == ForPane(g_lastPane) &&
                OnActionStep()) {
                g_active    = Id::kCount;
                g_step      = 0;
                g_planCount = 0;
                g_cardSeen  = false;
            }
            g_paneKnown      = true;
            g_lastPane       = a_mode;
            g_firedThisVisit = false;
        }

        if (g_active == Id::kCount && g_pending == Id::kCount && !g_firedThisVisit) {
            const auto seen = SeenMask();
            const Id want =
                !TutorialPlan::Seen(seen, Id::kWelcome) ? Id::kWelcome
                : (TutorialPlan::ReadyForClosing(seen) &&
                   !TutorialPlan::Seen(seen, Id::kClosing))
                    ? Id::kClosing
                    : ForPane(a_mode);
            const bool ready =
                (want == Id::kWelcome || want == Id::kClosing) ? true : a_pageReady;
            if (want != Id::kCount &&
                TutorialPlan::ShouldFire(seen, want, EligibleCount(want), ready,
                                         otherPopup,
                                         Settings::GetSingleton().tutorialsOn)) {
                g_pending = want;
            }
        }

        if (g_pending != Id::kCount) {
            g_active        = g_pending;
            g_pending       = Id::kCount;
            g_step          = 0;
            g_firedThisVisit = true;
            g_cardSeen      = false;
            BuildPlan(g_active);
            WantCardIfReading();
        }

        // The only place a card is opened, for the id-stack reason
        // WantCardIfReading records.
        if (g_wantCard) {
            g_wantCard = false;
            OS::ui::OpenModal(kPopupId);
        }

        if (g_active == Id::kCount) {
            ++g_frame;
            return;
        }

        const auto steps = StepsFor(g_active);
        if (steps.empty() || g_planCount == 0) {
            g_active = Id::kCount;
            ++g_frame;
            return;
        }
        if (g_step >= g_planCount) {
            g_step = g_planCount - 1;
        }

        if (CurStep(steps).need != Action::kNone) {
            DrawRings(CurStep(steps), Excluded{});
            ++g_frame;
            return;
        }

        const float display = FUCK::GetDisplaySize().x;
        OS::ui::NextModalWidth(
            std::min(display > 0.0f ? display * 0.40f : OS::ui::FontSize() * 22.0f,
                     OS::ui::FontSize() * 22.0f));

        ImVec4 cardBg = OS::ui::StyleColor(ImGuiCol_WindowBg);
        cardBg.w      = 1.0f;
        OS::ui::PushStyleColor(ImGuiCol_PopupBg, cardBg);

        Excluded cardRect{};
        if (OS::ui::BeginModal(kPopupId)) {
            const ImVec2 wp = FUCK::GetWindowPos();
            const ImVec2 ws = FUCK::GetWindowSize();
            cardRect.on     = true;
            cardRect.lo     = wp;
            cardRect.hi     = ImVec2(wp.x + ws.x, wp.y + ws.y);
            g_cardSeen      = true;
            FUCK::TextWrapped("%s", FUCK::Translate(Body(CurStep(steps))));
            FUCK::Spacing();
            FUCK::TextDisabled("%s", OS::ui::FormatF("$MFR_Tut_Step"_T,
                                                     static_cast<int>(g_step) + 1,
                                                     static_cast<int>(g_planCount))
                                         .c_str());
            FUCK::Spacing();

            const bool  last      = g_step + 1 >= g_planCount;
            const char* backLabel = "$MFR_Tut_Back"_T;
            const char* nextLabel = last ? "$MFR_Tut_Done"_T : "$MFR_Tut_Next"_T;
            const char* skipLabel = "$MFR_Tut_Skip"_T;

            if (CurStep(steps).asks) {
                const char* yesLabel = "$MFR_Tut_Yes"_T;
                const char* noLabel  = "$MFR_Tut_No"_T;
                OS::ui::CentreTwoButtons(yesLabel, noLabel);
                if (OS::ui::Button(yesLabel).clicked) {
                    Advance();
                    if (g_active == Id::kCount || OnActionStep()) {
                        FUCK::CloseCurrentPopup();
                    }
                }
                FUCK::SameLine();
                if (OS::ui::Button(noLabel).clicked) {
                    Decline();
                    FUCK::CloseCurrentPopup();
                }
                FUCK::EndPopup();
                FUCK::PopStyleColor();
                DrawRings(CurStep(steps), cardRect);
                ++g_frame;
                return;
            }

            OS::ui::CentreThreeButtons(backLabel, nextLabel, skipLabel);
            const bool backDisabled = g_step == 0;
            FUCK::BeginDisabled(backDisabled);
            const auto back = OS::ui::Button(backLabel, backDisabled);
            FUCK::EndDisabled();
            if (back.clicked) {
                --g_step;
            }
            FUCK::SameLine();
            if (OS::ui::Button(nextLabel).clicked) {
                Advance();
                if (g_active == Id::kCount || OnActionStep()) {
                    FUCK::CloseCurrentPopup();
                }
            }
            FUCK::SameLine();
            if (OS::ui::Button(skipLabel).clicked) {
                Finish(true);
                FUCK::CloseCurrentPopup();
            }
            FUCK::EndPopup();
        } else if (g_cardSeen) {
            g_active  = Id::kCount;
            g_step    = 0;
            g_cardSeen = false;
        }
        FUCK::PopStyleColor();

        DrawRings(CurStep(steps), cardRect);

        ++g_frame;
    }
}  // namespace OS::Tutorial
