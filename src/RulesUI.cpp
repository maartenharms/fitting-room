#include "ScrollReset.h"
#include "RulesUI.h"

#include "EditorUI.h"      // DrawHideOutfitButton: the one Hide outfit control
#include "FuckCompat.h"
#include "FUCK/IconsFontAwesome6.h"
#include "RuleEngine.h"  // AnyRuleCanApply - whether a pin has anything to hold off
#include "RuleModel.h"
#include "Settings.h"  // castHoldSeconds, so the Casting help says the real number
#include "RuleStore.h"
#include "SlotMask.h"
#include "StyleRef.h"
#include "Tutorial.h"  // the page's anchors and its one action
#include "WorldWatch.h"

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Thread contract: Draw runs on the render thread (FUCK's present hook, same host as EditorUI::Draw)

namespace OS::RulesUI {
    using namespace OS::Rules;

    namespace {
        constexpr ImVec4 kBadColor  { 0.80f, 0.34f, 0.27f, 1.0f };  // invalid rule / error glyph
        constexpr ImVec4 kLiveColor { 1.0f, 0.82f, 0.2f, 1.0f };    // condition currently true; pin banner

        struct SlotInfo {
            std::uint32_t bit;
            const char* icon;
            const char*   label;
        };
        constexpr SlotInfo kSlotInfo[] = {
            { 0, ICON_FA_MASK, "$MFR_Slot_Head" },
            { 1, ICON_FA_HELMET_SAFETY, "$MFR_Slot_Hair" },
            { 2, ICON_FA_SHIRT, "$MFR_Slot_Body" },
            { 3, ICON_FA_MITTEN, "$MFR_Slot_Hands" },
            { 4, ICON_FA_HAND_BACK_FIST, "$MFR_Slot_Forearms" },
            { 5, ICON_FA_GEM, "$MFR_Slot_Amulet" },
            { 6, ICON_FA_RING, "$MFR_Slot_Ring" },
            { 7, ICON_FA_SHOE_PRINTS, "$MFR_Slot_Feet" },
            { 8, ICON_FA_SOCKS, "$MFR_Slot_Calves" },
            { 9, ICON_FA_SHIELD_HALVED, "$MFR_Slot_Shield" },
            { 10, ICON_FA_FEATHER_POINTED, "$MFR_Slot_Tail" },
            { 11, ICON_FA_USER, "$MFR_Slot_LongHair" },
            { 12, ICON_FA_CROWN, "$MFR_Slot_Circlet" },
            { 13, ICON_FA_EAR_LISTEN, "$MFR_Slot_Ears" },
            { 14, ICON_FA_FACE_SMILE, "$MFR_Slot_Face" },
            { 15, ICON_FA_CUBE, "$MFR_Slot_Neck" },
            { 16, ICON_FA_VEST, "$MFR_Slot_ChestOuter" },
            { 17, ICON_FA_PERSON_HIKING, "$MFR_Slot_Back" },
            { 18, ICON_FA_CUBE, "$MFR_Slot_Misc" },
            { 19, ICON_FA_CUBE, "$MFR_Slot_PelvisOuter" },
            { 20, ICON_FA_SKULL, "$MFR_Slot_DecapHead" },
            { 21, ICON_FA_SKULL_CROSSBONES, "$MFR_Slot_Decapitate" },
            { 22, ICON_FA_CUBE, "$MFR_Slot_PelvisUnder" },
            { 23, ICON_FA_CUBE, "$MFR_Slot_LegR" },
            { 24, ICON_FA_CUBE, "$MFR_Slot_LegL" },
            { 25, ICON_FA_FACE_SMILE, "$MFR_Slot_FaceAlt" },
            { 26, ICON_FA_SHIRT, "$MFR_Slot_ChestUnder" },
            { 27, ICON_FA_CUBE, "$MFR_Slot_Shoulder" },
            { 28, ICON_FA_HAND_BACK_FIST, "$MFR_Slot_ArmL" },
            { 29, ICON_FA_HAND_BACK_FIST, "$MFR_Slot_ArmR" },
            { 30, ICON_FA_CUBE, "$MFR_Slot_Misc2" },
            { 31, ICON_FA_WAND_MAGIC, "$MFR_Slot_FX" },
        };

        [[nodiscard]] const SlotInfo* FindSlot(std::uint32_t a_bit) {
            for (const auto& s : kSlotInfo) {
                if (s.bit == a_bit) {
                    return &s;
                }
            }
            return nullptr;
        }

        [[nodiscard]] std::string SlotLabel(std::uint32_t a_bit) {
            const auto* s = FindSlot(a_bit);
            return s ? std::string{ FUCK::Translate(s->label) } : (std::string{ (std::string("$MFR_Rule_SlotN"_T) + " ") } + std::to_string(a_bit));
        }

        // ---- condition kind labels (add-condition popup + chip text) -----
        constexpr std::pair<ConditionKind, const char*> kConditionKindLabels[] = {
            { ConditionKind::kLocation, "$MFR_Rule_KindLocation" },
            { ConditionKind::kRegion, "$MFR_Rule_KindRegion" },
            { ConditionKind::kCell, "$MFR_Rule_KindCell" },
            { ConditionKind::kInterior, "$MFR_Rule_KindInterior" },
            { ConditionKind::kWeather, "$MFR_Rule_KindWeather" },
            { ConditionKind::kTimeOfDay, "$MFR_Rule_KindTimeOfDay" },
            { ConditionKind::kCombat, "$MFR_Rule_KindCombat" },
            { ConditionKind::kCasting, "$MFR_Rule_KindCasting" },
            { ConditionKind::kSneaking, "$MFR_Rule_KindSneaking" },
            { ConditionKind::kSwimming, "$MFR_Rule_KindSwimming" },
            { ConditionKind::kMounted, "$MFR_Rule_KindMounted" },
            { ConditionKind::kDialogue, "$MFR_Rule_KindTalking" },
            { ConditionKind::kVampire, "$MFR_Rule_KindVampire" },
            { ConditionKind::kWornSlot, "$MFR_Rule_KindWornSlot" },
            { ConditionKind::kAdvanced, "$MFR_Rule_KindAdvanced" },
        };

        struct AddConditionEntry {
            ConditionKind kind;
            bool          negate;
            const char*   label;
        };
        constexpr AddConditionEntry kAddConditionEntries[] = {
            { ConditionKind::kLocation, false, "$MFR_Rule_KindLocation" },
            { ConditionKind::kRegion, false, "$MFR_Rule_KindRegion" },
            { ConditionKind::kCell, false, "$MFR_Rule_KindCell" },
            { ConditionKind::kInterior, false, "$MFR_Rule_KindInterior" },
            { ConditionKind::kInterior, true, "$MFR_Rule_KindExterior" },
            { ConditionKind::kWeather, false, "$MFR_Rule_KindWeather" },
            { ConditionKind::kTimeOfDay, false, "$MFR_Rule_KindTimeOfDay" },
            { ConditionKind::kCombat, false, "$MFR_Rule_KindCombat" },
            { ConditionKind::kCasting, false, "$MFR_Rule_KindCasting" },
            { ConditionKind::kSneaking, false, "$MFR_Rule_KindSneaking" },
            { ConditionKind::kSwimming, false, "$MFR_Rule_KindSwimming" },
            { ConditionKind::kMounted, false, "$MFR_Rule_KindMounted" },
            { ConditionKind::kDialogue, false, "$MFR_Rule_KindTalking" },
            { ConditionKind::kVampire, false, "$MFR_Rule_KindVampire" },
            { ConditionKind::kWornSlot, false, "$MFR_Rule_KindWornSlot" },
            { ConditionKind::kAdvanced, false, "$MFR_Rule_KindAdvanced" },
        };
        // One row per kind plus Exterior, so a kind added to the label table
        // and forgotten here fails the build instead of vanishing from the popup.
        static_assert(std::size(kAddConditionEntries) == std::size(kConditionKindLabels) + 1);

        [[nodiscard]] const char* KindLabel(ConditionKind a_kind) {
            for (const auto& [k, label] : kConditionKindLabels) {
                if (k == a_kind) {
                    return FUCK::Translate(label);
                }
            }
            return "?";
        }

        [[nodiscard]] bool MakeFormKey(RE::TESForm* a_form, Rules::FormKey& a_out) {
            if (!a_form) {
                return false;
            }
            auto* file = a_form->GetFile(0);
            if (!file) {
                return false;
            }
            a_out.modName     = std::string{ file->GetFilename() };
            a_out.localFormID = a_form->GetLocalFormID();
            return true;
        }

        [[nodiscard]] std::string FriendlyLocType(std::string a_editorId) {
            constexpr std::string_view kPrefix = "LocType";
            if (a_editorId.starts_with(kPrefix)) {
                a_editorId.erase(0, kPrefix.size());
            }
            std::string out;
            out.reserve(a_editorId.size() + 4);
            for (std::size_t i = 0; i < a_editorId.size(); ++i) {
                const unsigned char ch = static_cast<unsigned char>(a_editorId[i]);
                if (i > 0 && std::isupper(ch)) {
                    out += ' ';
                }
                out += static_cast<char>(std::tolower(ch));
            }
            return out.empty() ? "unnamed" : out;
        }

        [[nodiscard]] std::string LocationDisplayName(const Rules::FormKey& a_key) {
            if (a_key.Empty()) {
                return "$MFR_Rule_NotSet"_T;
            }
            auto* dh = RE::TESDataHandler::GetSingleton();
            auto* kw = dh ? dh->LookupForm<RE::BGSKeyword>(a_key.localFormID, a_key.modName) : nullptr;
            if (!kw) {
                return "$MFR_Rule_Missing"_T;
            }
            const char* edid = kw->GetFormEditorID();
            return FriendlyLocType(edid ? edid : "");
        }

        [[nodiscard]] std::string CellDisplayName(const Rules::FormKey& a_key) {
            if (a_key.Empty()) {
                return "$MFR_Rule_NotSet"_T;
            }
            auto* dh   = RE::TESDataHandler::GetSingleton();
            auto* cell = dh ? dh->LookupForm<RE::TESObjectCELL>(a_key.localFormID, a_key.modName) : nullptr;
            if (!cell) {
                return "$MFR_Rule_Missing"_T;
            }
            if (const char* full = cell->GetFullName(); full && *full) {
                return full;
            }
            if (const char* ed = cell->GetFormEditorID(); ed && *ed) {
                return ed;
            }
            return "$MFR_Rule_UnnamedCell"_T;
        }

        [[nodiscard]] std::string RegionDisplayName(const Rules::FormKey& a_key) {
            if (a_key.Empty()) {
                return "$MFR_Rule_NotSet"_T;
            }
            auto* dh  = RE::TESDataHandler::GetSingleton();
            auto* reg = dh ? dh->LookupForm<RE::TESRegion>(a_key.localFormID, a_key.modName)
                           : nullptr;
            if (!reg) {
                return "$MFR_Rule_Missing"_T;
            }
            const char* edid = reg->GetFormEditorID();
            return (edid && *edid) ? edid : "$MFR_Rule_UnnamedRegion"_T;
        }

        // "22:00 to 6:00", the design doc's own example formatting (no leading
        // zero on a single-digit hour, always ":00"/":MM").
        [[nodiscard]] std::string FormatHour(float a_hour) {
            int hh = static_cast<int>(std::floor(a_hour));
            int mm = static_cast<int>(std::lround((a_hour - static_cast<float>(hh)) * 60.0f));
            if (mm >= 60) {
                mm = 0;
                ++hh;
            }
            hh = ((hh % 24) + 24) % 24;
            return mm == 0 ? fmt::format("{}:00", hh) : fmt::format("{}:{:02d}", hh, mm);
        }

        [[nodiscard]] std::string Capitalize(std::string a_s) {
            if (!a_s.empty()) {
                a_s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(a_s[0])));
            }
            return a_s;
        }

        [[nodiscard]] std::string ChipPhrase(const Condition& a_c) {
            switch (a_c.kind) {
                case ConditionKind::kLocation:
                    return (std::string("$MFR_Rule_PhraseIn"_T) + " ") + LocationDisplayName(a_c.form);
                case ConditionKind::kCell:
                    return (std::string("$MFR_Rule_PhraseInCell"_T) + " ") + CellDisplayName(a_c.form);
                case ConditionKind::kRegion:
                    return (std::string("$MFR_Rule_PhraseInRegion"_T) + " ") + RegionDisplayName(a_c.form);
                case ConditionKind::kInterior:
                    return "$MFR_Rule_PhraseIndoors"_T;
                case ConditionKind::kWeather:
                    return a_c.weather == WeatherFlag::kRaining ? "$MFR_Rule_PhraseRaining"_T : "$MFR_Rule_PhraseSnowing"_T;
                case ConditionKind::kTimeOfDay:
                    return FormatHour(a_c.startHour) + (" " + std::string("$MFR_Rule_PhraseTo"_T) + " ") + FormatHour(a_c.endHour);
                case ConditionKind::kCombat:
                    return "$MFR_Rule_PhraseCombat"_T;
                case ConditionKind::kSneaking:
                    return "$MFR_Rule_PhraseSneaking"_T;
                case ConditionKind::kSwimming:
                    return "$MFR_Rule_PhraseSwimming"_T;
                case ConditionKind::kMounted:
                    return "$MFR_Rule_PhraseMounted"_T;
                case ConditionKind::kDialogue:
                    return "$MFR_Rule_PhraseDialogue"_T;
                case ConditionKind::kVampire:
                    return "$MFR_Rule_PhraseVampire"_T;
                case ConditionKind::kCasting:
                    return "$MFR_Rule_PhraseCasting"_T;
                case ConditionKind::kWornSlot:
                    return (std::string("$MFR_Rule_PhraseWearing"_T) + " ") + SlotLabel(a_c.slotBit);
                case ConditionKind::kAdvanced:
                    return (std::string("$MFR_Rule_PhraseAdvanced"_T) + " ") +
                           (a_c.advancedText.empty() ? std::string("$MFR_Rule_Empty"_T) : a_c.advancedText);
            }
            return "?";
        }

        // Each word capitalised but the little ones, as the chips are labels like the buttons beside them. An advanced
        // condition is left as written, as it's the player's own text
        [[nodiscard]] std::string TitleCase(std::string a_s) {
            static constexpr std::string_view kSmall[] = { "a", "an", "and", "at", "by", "in", "of", "on", "or", "the", "to" };
            bool        first = true;
            std::size_t i     = 0;
            while (i < a_s.size()) {
                while (i < a_s.size() && a_s[i] == ' ') {
                    ++i;
                }
                std::size_t end = a_s.find(' ', i);
                if (end == std::string::npos) {
                    end = a_s.size();
                }
                const std::string_view word{ a_s.data() + i, end - i };
                const bool small = !first && std::ranges::find(kSmall, word) != std::end(kSmall);
                if (!word.empty() && !small) {
                    a_s[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(a_s[i])));
                }
                first = false;
                i     = end;
            }
            return a_s;
        }

        [[nodiscard]] std::string ChipText(const Condition& a_c) {
            if (a_c.kind == ConditionKind::kInterior && a_c.negate) {
                return "$MFR_Rule_Outdoors"_T;  // "Not indoors" is the same clause said backwards
            }
            const std::string phrase = std::string(a_c.negate ? (std::string("$MFR_Rule_PhraseNot"_T) + " ") : "") + ChipPhrase(a_c);
            return a_c.kind == ConditionKind::kAdvanced ? Capitalize(phrase) : TitleCase(phrase);
        }

        [[nodiscard]] std::string ChipText(const Condition& a_c, bool a_isLast) {
            std::string text = ChipText(a_c);
            if (a_c.orNext && !a_isLast) {
                text += " or";
            }
            return text;
        }

        [[nodiscard]] std::string GenerateRuleId(const RuleSet& a_existing) {
            static std::atomic<std::uint32_t> counter{ 0 };
            for (;;) {
                const auto  now = std::chrono::steady_clock::now().time_since_epoch().count();
                std::string candidate =
                    fmt::format("rule-{:x}-{:x}", static_cast<std::uint64_t>(now),
                                counter.fetch_add(1, std::memory_order_relaxed));
                const bool collides =
                    std::ranges::any_of(a_existing, [&](const Rule& r) { return r.id == candidate; });
                if (!collides) {
                    return candidate;
                }
            }
        }

        [[nodiscard]] const Rule* FindRuleById(const RuleSet& a_rules, const std::string& a_id) {
            if (a_id.empty()) {
                return nullptr;
            }
            for (const auto& r : a_rules) {
                if (r.id == a_id) {
                    return &r;
                }
            }
            return nullptr;
        }

        struct InvalidInfo {
            bool        invalid = false;
            std::string reason;
        };

        [[nodiscard]] InvalidInfo ResolveInvalid(const Rule& a_rule,
                                                 const std::map<std::string, std::string>& a_advancedInvalid) {
            if (a_rule.invalid) {
                return { true, a_rule.invalidReason };
            }
            if (const auto it = a_advancedInvalid.find(a_rule.id); it != a_advancedInvalid.end()) {
                return { true, it->second };
            }
            return {};
        }

        float SlotIconWidth() { return OS::ui::FontSize() * 1.6f; }

        void DrawCenteredGlyph(const ImVec2& a_p0, float a_boxW, float a_boxH, const char* a_glyph,
                               const ImVec4& a_col) {
            const std::string g   = a_glyph;
            const ImVec2      gsz = FUCK::CalcTextSize(g.c_str());
            OS::ui::TextAt(ImVec2(a_p0.x + (a_boxW - gsz.x) * 0.5f, a_p0.y + (a_boxH - OS::ui::FontSize()) * 0.5f),
                           OS::ui::Col(a_col), g.c_str(), g.c_str() + g.size());
        }

        bool GlyphButton(const char* a_id, const char* a_glyph, const ImVec4& a_col, const char* a_tip,
                         bool a_ownHoverFill = true, bool* a_hovered = nullptr) {
            const float  boxW = SlotIconWidth();
            const float  boxH = FUCK::GetFrameHeight();
            const ImVec2 p0   = FUCK::GetCursorScreenPos();
            FUCK::PushItemFlag(FUCK::ItemFlags::kNoNav, true);
            const bool clicked = FUCK::InvisibleButton(a_id, ImVec2(boxW, boxH));
            FUCK::PopItemFlag();
            const bool hovered = FUCK::IsItemHovered();
            if (a_hovered) {
                *a_hovered = hovered;
            }
            if (hovered) {
                FUCK::SetTooltip(a_tip);
                if (a_ownHoverFill) {
                    OS::ui::FrameFilled(p0, ImVec2(p0.x + boxW, p0.y + boxH),
                                       OS::ui::Col(ImGuiCol_ButtonHovered));
                }
            }
            DrawCenteredGlyph(p0, boxW, boxH, a_glyph, a_col);
            return clicked;
        }

        [[nodiscard]] float TextYCenteredOnLastItem() {
            const ImVec2 mn = FUCK::GetItemRectMin();
            const ImVec2 mx = FUCK::GetItemRectMax();
            return mn.y + ((mx.y - mn.y) - OS::ui::FontSize()) * 0.5f;
        }

        void SameLineAtY(float a_y) {
            FUCK::SameLine();
            const ImVec2 p = FUCK::GetCursorScreenPos();
            FUCK::SetCursorScreenPos(ImVec2(p.x, a_y));
        }

        void MutateRule(const std::string& a_ruleId, const std::function<void(Rule&)>& a_fn) {
            bool found = false;
            RuleStore::WithRules([&](RuleSet& a_rules) {
                for (auto& r : a_rules) {
                    if (r.id == a_ruleId) {
                        a_fn(r);
                        found = true;
                        return;
                    }
                }
            });
            if (!found) {
                spdlog::debug(
                    "RulesUI: MutateRule('{}') found no save-owned rule with that id",
                    a_ruleId);
                return;
            }
            WorldWatch::RequestEvaluationForUserEdit();
        }

        std::string g_scrollToRuleId;

        constexpr const char* kRuleDragType = "FR_RULE";

        void RenumberByPositionLocked(RuleSet& a_rules) {
            const int n = static_cast<int>(a_rules.size());
            for (int i = 0; i < n; ++i) {
                a_rules[static_cast<std::size_t>(i)].priority = n - 1 - i;
            }
        }

        void CopyPackRuleToOwn(const Rule& a_packRule) {
            const std::string newId = GenerateRuleId(RuleStore::Merged());
            Rule              copy  = a_packRule;
            copy.id = newId;
            copy.enabled = true;
            copy.packName.clear();
            copy.invalid = false;
            copy.invalidReason.clear();
            RuleStore::WithRules([c = std::move(copy)](RuleSet& rules) mutable {
                rules.insert(rules.begin(), std::move(c));
                RenumberByPositionLocked(rules);
            });
            WorldWatch::RequestEvaluationForUserEdit();
            g_scrollToRuleId = newId;
        }

        std::optional<std::size_t> IndexOfLocked(const RuleSet& a_rules, const std::string& a_id) {
            for (std::size_t i = 0; i < a_rules.size(); ++i) {
                if (a_rules[i].id == a_id) {
                    return i;
                }
            }
            return std::nullopt;
        }

        // Move a_draggedId into the slot a_targetId currently occupies.
        void ReorderRule(const std::string& a_draggedId, const std::string& a_targetId) {
            if (a_draggedId == a_targetId) {
                return;
            }
            bool moved = false;
            RuleStore::WithRules([&](RuleSet& a_rules) {
                const auto from = IndexOfLocked(a_rules, a_draggedId);
                const auto to   = IndexOfLocked(a_rules, a_targetId);
                if (!from || !to) {
                    return;  // a pack row, or deleted by a concurrent edit this frame
                }
                Rule carried = std::move(a_rules[*from]);
                a_rules.erase(a_rules.begin() + static_cast<std::ptrdiff_t>(*from));
                // Removing an element ahead of the target shifts the target down one.
                std::size_t dest = *to;
                if (*to > *from) {
                    --dest;
                }
                a_rules.insert(a_rules.begin() + static_cast<std::ptrdiff_t>(dest),
                               std::move(carried));
                RenumberByPositionLocked(a_rules);
                moved = true;
            });
            if (moved) {
                WorldWatch::RequestEvaluationForUserEdit();
            }
        }

        void MoveRuleToEnd(const std::string& a_ruleId) {
            bool moved = false;
            RuleStore::WithRules([&](RuleSet& a_rules) {
                const auto from = IndexOfLocked(a_rules, a_ruleId);
                if (!from || *from + 1 == a_rules.size()) {
                    return;  // a pack row, deleted this frame, or already last
                }
                Rule carried = std::move(a_rules[*from]);
                a_rules.erase(a_rules.begin() + static_cast<std::ptrdiff_t>(*from));
                a_rules.push_back(std::move(carried));
                RenumberByPositionLocked(a_rules);
                moved = true;
            });
            if (moved) {
                WorldWatch::RequestEvaluationForUserEdit();
            }
        }

        void DrawDropIndicator(const ImVec2& a_min, const ImVec2& a_max) {
            const float thickness = std::max(2.0f, OS::ui::FontSize() * 0.14f);
            const float y         = a_min.y - OS::ui::ItemSpacing().y * 0.5f;
            FUCK::DrawScreenRectFilled(ImVec2(a_min.x, y - thickness * 0.5f),
                                       ImVec2(a_max.x, y + thickness * 0.5f),
                                       OS::ui::Col(kLiveColor), thickness * 0.5f);
        }

        // Reads a rule id back out of a drag payload. Trusts the declared size
        // over the terminator, so a malformed payload cannot walk off the end.
        [[nodiscard]] std::string PayloadRuleId(const ImGuiPayload& a_payload) {
            if (!a_payload.Data || a_payload.DataSize <= 0) {
                return {};
            }
            const auto*       raw = static_cast<const char*>(a_payload.Data);
            const std::size_t len = strnlen(raw, static_cast<std::size_t>(a_payload.DataSize));
            return std::string(raw, len);
        }

        void AcceptRuleDropOnLastItem(const std::string& a_targetRuleId) {
            const ImVec2 itemMin = FUCK::GetItemRectMin();
            const ImVec2 itemMax = FUCK::GetItemRectMax();
            if (!FUCK::BeginDragDropTarget()) {
                return;
            }
            if (const ImGuiPayload* payload =
                    FUCK::AcceptDragDropPayload(kRuleDragType, FUCK::DragDropFlags::kAcceptPeekOnly)) {
                const std::string draggedId = PayloadRuleId(*payload);
                if (!draggedId.empty() && draggedId != a_targetRuleId) {
                    if (payload->IsDelivery()) {
                        ReorderRule(draggedId, a_targetRuleId);
                    } else {
                        DrawDropIndicator(itemMin, itemMax);
                    }
                }
            }
            FUCK::EndDragDropTarget();
        }

        void AcceptRuleDropAtEndOnLastItem() {
            const ImVec2 itemMin = FUCK::GetItemRectMin();
            const ImVec2 itemMax = FUCK::GetItemRectMax();
            if (!FUCK::BeginDragDropTarget()) {
                return;
            }
            if (const ImGuiPayload* payload =
                    FUCK::AcceptDragDropPayload(kRuleDragType, FUCK::DragDropFlags::kAcceptPeekOnly)) {
                const std::string draggedId = PayloadRuleId(*payload);
                if (!draggedId.empty()) {
                    if (payload->IsDelivery()) {
                        MoveRuleToEnd(draggedId);
                    } else {
                        DrawDropIndicator(itemMin, itemMax);
                    }
                }
            }
            FUCK::EndDragDropTarget();
        }

        struct NameEditState {
            std::string ruleId;  // owner of `buffer`; empty = nothing being edited
            std::string buffer;
        };
        NameEditState g_nameEdit;

        struct ConditionEditState {
            std::string key;  // "ruleId#index" owning the fields below; empty = none
            float       hours[2] = { 0.0f, 0.0f };
            std::string advancedText;
        };
        ConditionEditState g_conditionEdit;

        [[nodiscard]] std::string ConditionKey(const std::string& a_ruleId, std::size_t a_index) {
            return a_ruleId + "#" + std::to_string(a_index);
        }

        struct LocTypeCache {
            bool                        built = false;
            std::vector<std::string>    labels;
            std::vector<Rules::FormKey> keys;
        };
        LocTypeCache g_locTypeCache;

        void BuildLocTypeCacheOnce() {
            if (g_locTypeCache.built) {
                return;
            }
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) {
                return;
            }
            for (auto* kw : dh->GetFormArray<RE::BGSKeyword>()) {
                if (!kw) {
                    continue;
                }
                const char* edid = kw->GetFormEditorID();
                if (!edid || !std::string_view(edid).starts_with("LocType")) {
                    continue;
                }
                Rules::FormKey key;
                if (!MakeFormKey(kw, key)) {
                    continue;
                }
                g_locTypeCache.labels.push_back(FriendlyLocType(edid));
                g_locTypeCache.keys.push_back(key);
            }
            g_locTypeCache.built = true;
        }

        struct RegionCache {
            bool                        built = false;
            std::vector<std::string>    labels;
            std::vector<Rules::FormKey> keys;
        };
        RegionCache g_regionCache;

        void BuildRegionCacheOnce() {
            if (g_regionCache.built) {
                return;
            }
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) {
                return;
            }
            std::vector<std::pair<std::string, Rules::FormKey>> rows;
            for (auto* reg : dh->GetFormArray<RE::TESRegion>()) {
                if (!reg) {
                    continue;
                }
                Rules::FormKey key;
                if (!MakeFormKey(reg, key)) {
                    continue;
                }
                const char* edid = reg->GetFormEditorID();
                rows.emplace_back((edid && *edid) ? edid : "(unnamed region)", key);
            }
            std::ranges::sort(rows, [](const auto& a, const auto& b) { return a.first < b.first; });
            g_regionCache.labels.reserve(rows.size());
            g_regionCache.keys.reserve(rows.size());
            for (auto& [label, key] : rows) {
                g_regionCache.labels.push_back(std::move(label));
                g_regionCache.keys.push_back(std::move(key));
            }
            g_regionCache.built = true;
        }

        std::string g_openOverlayForRule;

        void DrawOverlayPopup(const std::string& a_ruleId, const Overlay& a_overlay) {
            const std::string popupId = "rules_overlay_" + a_ruleId;
            if (!FUCK::BeginPopup(popupId.c_str())) {
                return;
            }
            FUCK::TextDisabled("%s", "$MFR_Rule_OverlayHint"_T);
            FUCK::Separator();
            FUCK::BeginChild("overlay_rows", ImVec2(OS::ui::FontSize() * 20.0f, OS::ui::FontSize() * 18.0f),
                             false);
            for (const auto& slot : kSlotInfo) {
                const auto it       = a_overlay.find(slot.bit);
                const bool hasEntry = it != a_overlay.end();
                const bool hidden   = hasEntry && it->second.kind == SlotEntry::Kind::kHide;
                const bool isStyle  = hasEntry && it->second.kind == SlotEntry::Kind::kStyle;
                const bool shown     = hasEntry && it->second.kind == SlotEntry::Kind::kPassthrough;
                const bool neverHide = ((kNeverHideMask >> slot.bit) & 1u) != 0;

                FUCK::PushID(static_cast<int>(slot.bit));

                std::string state = "$MFR_Rule_NoOverride"_T;
                if (hidden) {
                    state = "$MFR_Rule_Hidden"_T;
                } else if (shown) {
                    state = "$MFR_Rule_Shown"_T;
                } else if (isStyle) {
                    if (auto* armo = StyleRef::Resolve(it->second.style)) {
                        const char* nm = armo->GetName();
                        state          = std::string((std::string("$MFR_Rule_StylePrefix"_T) + " ")) + (nm ? nm : "");
                    } else {
                        state = "$MFR_Rule_StyleMissing"_T;
                    }
                }
                const std::string caption = std::string(FUCK::Translate(slot.label)) + ": " + state;

                std::string tip = std::string(FUCK::Translate(slot.label)) + (" " + std::string("$MFR_Rule_SlotParen"_T) + " ") +
                                  std::to_string(slot.bit + 30u) + ")";
                if (neverHide) {
                    tip += "$MFR_Rule_CannotHide"_T;
                } else {
                    tip += hidden ? "$MFR_Rule_ClickShow"_T
                                  : "$MFR_Rule_ClickHide"_T;
                }
                if (hasEntry) {
                    tip += "$MFR_Rule_RightClear"_T;
                }

                const ImVec2 bandP0 = FUCK::GetCursorScreenPos();
                const float  bandW  = FUCK::GetContentRegionAvail().x;
                const float  rowH   = FUCK::GetFrameHeight();
                const ImVec2 bandP1(bandP0.x + bandW, bandP0.y + rowH);
                const ImVec2 mouse = FUCK::GetMousePos();
                if (!(mouse.x < bandP0.x || mouse.x > bandP1.x || mouse.y < bandP0.y ||
                      mouse.y > bandP1.y)) {
                    OS::ui::FrameFilled(bandP0, bandP1, OS::ui::Col(ImGuiCol_HeaderHovered));
                }

                const ImVec4 iconCol = hidden ? kBadColor : FUCK::GetStyleColorVec4(ImGuiCol_Text);
                bool         iconHovered = false;
                const bool   iconClicked =
                    GlyphButton("##vis", slot.icon, iconCol, tip.c_str(),
                                /*ownHoverFill*/ false, &iconHovered);
                FUCK::SameLine(0, OS::ui::ItemSpacing().x);

                const ImVec2 labelP0(FUCK::GetCursorScreenPos().x, bandP0.y);
                FUCK::SetCursorScreenPos(labelP0);
                const float labelW = bandP1.x - labelP0.x;
                FUCK::PushItemFlag(FUCK::ItemFlags::kNoNav, true);
                const bool rowClicked =
                    FUCK::InvisibleButton("##row", ImVec2(labelW > 1.0f ? labelW : 1.0f, rowH));
                FUCK::PopItemFlag();
                const bool rowHovered = FUCK::IsItemHovered();
                if (rowHovered) {
                    FUCK::SetTooltip(tip.c_str());
                }
                OS::ui::TextAt(ImVec2(labelP0.x, bandP0.y + (rowH - OS::ui::FontSize()) * 0.5f),
                               OS::ui::Col(FUCK::GetStyleColorVec4(ImGuiCol_Text)), caption.c_str(),
                               caption.c_str() + caption.size());

                if ((rowClicked || iconClicked) && !neverHide) {
                    MutateRule(a_ruleId,
                               [&](Rule& r) { ToggleOverlayHide(r.overlay, slot.bit); });
                }
                if ((rowHovered || iconHovered) && hasEntry && FUCK::IsMouseClicked(1)) {
                    MutateRule(a_ruleId, [&](Rule& r) { r.overlay.erase(slot.bit); });
                }
                FUCK::PopID();
            }
            FUCK::Dummy(ImVec2(0.0f, 0.0f));
            FUCK::EndChild();
            FUCK::EndPopup();
        }

        // ---- one condition's edit popup -------------------------------------
        void DrawConditionEditorPopup(const std::string& a_ruleId, std::size_t a_index, const Condition& a_c,
                                      bool a_isLast) {
            const std::string popupId = fmt::format("rules_cond_{}_{}", a_ruleId, a_index);
            if (!FUCK::BeginPopup(popupId.c_str())) {
                return;
            }
            FUCK::TextDisabled("%s", a_c.kind == ConditionKind::kInterior && a_c.negate
                                         ? FUCK::Translate("$MFR_Rule_KindExterior")
                                         : KindLabel(a_c.kind));
            FUCK::Separator();

            bool negate = a_c.negate;
            if (FUCK::Checkbox("$MFR_Rule_Invert"_T, &negate, false, false)) {
                MutateRule(a_ruleId, [&](Rule& r) {
                    if (a_index < r.conditions.size()) {
                        r.conditions[a_index].negate = negate;
                    }
                });
            }
            if (!a_isLast) {
                bool orNext = a_c.orNext;
                if (FUCK::Checkbox("$MFR_Rule_OrNext"_T, &orNext, false, false)) {
                    MutateRule(a_ruleId, [&](Rule& r) {
                        if (a_index < r.conditions.size()) {
                            r.conditions[a_index].orNext = orNext;
                        }
                    });
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Rule_OrNextTip"_T);
                }
            }
            FUCK::Spacing();

            switch (a_c.kind) {
                case ConditionKind::kLocation: {
                    BuildLocTypeCacheOnce();
                    const auto& labels = g_locTypeCache.labels;
                    const auto& keys   = g_locTypeCache.keys;
                    int         current = -1;
                    for (std::size_t i = 0; i < keys.size(); ++i) {
                        if (keys[i] == a_c.form) {
                            current = static_cast<int>(i);
                            break;
                        }
                    }
                    FUCK::TextUnformatted((std::string((std::string("$MFR_Rule_Currently"_T) + " ")) + LocationDisplayName(a_c.form)).c_str());
                    if (labels.empty()) {
                        FUCK::TextDisabled("%s", "$MFR_Rule_NoLocTypes"_T);
                    } else {
                        int sel = current;
                        FUCK::SetNextItemWidth(OS::ui::FontSize() * 16.0f);
                        if (FUCK::Combo("##loctype", &sel, labels) && sel != current && sel >= 0 &&
                            sel < static_cast<int>(keys.size())) {
                            const Rules::FormKey chosen = keys[static_cast<std::size_t>(sel)];
                            MutateRule(a_ruleId, [&, chosen](Rule& r) {
                                if (a_index < r.conditions.size()) {
                                    r.conditions[a_index].form = chosen;
                                }
                            });
                        }
                    }
                    break;
                }
                case ConditionKind::kRegion: {
                    BuildRegionCacheOnce();
                    const auto& labels = g_regionCache.labels;
                    const auto& keys   = g_regionCache.keys;
                    int         current = -1;
                    for (std::size_t i = 0; i < keys.size(); ++i) {
                        if (keys[i] == a_c.form) {
                            current = static_cast<int>(i);
                            break;
                        }
                    }
                    FUCK::TextUnformatted((std::string((std::string("$MFR_Rule_Currently"_T) + " ")) + RegionDisplayName(a_c.form)).c_str());
                    if (labels.empty()) {
                        FUCK::TextDisabled("%s", "$MFR_Rule_NoRegions"_T);
                    } else {
                        int sel = current;
                        FUCK::SetNextItemWidth(OS::ui::FontSize() * 16.0f);
                        if (FUCK::ComboWithFilter("##region", &sel, labels) && sel != current &&
                            sel >= 0 && sel < static_cast<int>(keys.size())) {
                            const Rules::FormKey chosen = keys[static_cast<std::size_t>(sel)];
                            MutateRule(a_ruleId, [&, chosen](Rule& r) {
                                if (a_index < r.conditions.size()) {
                                    r.conditions[a_index].form = chosen;
                                }
                            });
                        }
                    }
                    FUCK::TextDisabled("%s",
                                       "$MFR_Rule_RegionsNote"_T);
                    break;
                }
                case ConditionKind::kCell: {
                    FUCK::TextUnformatted((std::string((std::string("$MFR_Rule_Currently"_T) + " ")) + CellDisplayName(a_c.form)).c_str());
                    const auto cellBtn = OS::ui::Button("$MFR_Rule_UseCell"_T);
                    if (cellBtn.clicked) {
                        auto* player = RE::PlayerCharacter::GetSingleton();
                        auto* cell   = player ? player->GetParentCell() : nullptr;
                        Rules::FormKey key;
                        if (cell && MakeFormKey(cell, key)) {
                            MutateRule(a_ruleId, [&, key](Rule& r) {
                                if (a_index < r.conditions.size()) {
                                    r.conditions[a_index].form = key;
                                }
                            });
                        }
                    }
                    if (cellBtn.hovered) {
                        FUCK::SetTooltip("$MFR_Rule_UseCellTip"_T);
                    }
                    break;
                }
                case ConditionKind::kWeather: {
                    std::vector<std::string> labels{ "$MFR_Rule_Raining"_T, "$MFR_Rule_Snowing"_T };
                    int sel = a_c.weather == WeatherFlag::kSnowing ? 1 : 0;
                    const int before = sel;
                    FUCK::SetNextItemWidth(OS::ui::FontSize() * 10.0f);
                    if (FUCK::Combo("##weather", &sel, labels) && sel != before) {
                        const auto chosen = sel == 1 ? WeatherFlag::kSnowing : WeatherFlag::kRaining;
                        MutateRule(a_ruleId, [&, chosen](Rule& r) {
                            if (a_index < r.conditions.size()) {
                                r.conditions[a_index].weather = chosen;
                            }
                        });
                    }
                    break;
                }
                case ConditionKind::kTimeOfDay: {
                    const std::string key = ConditionKey(a_ruleId, a_index);
                    float             hours[2];
                    if (g_conditionEdit.key == key) {
                        hours[0] = g_conditionEdit.hours[0];
                        hours[1] = g_conditionEdit.hours[1];
                    } else {
                        hours[0] = a_c.startHour;
                        hours[1] = a_c.endHour;
                    }
                    bool              active = false, commit = false, released = false;
                    const char* const kLabels[2] = { "$MFR_Rule_StartHour"_T, "$MFR_Rule_EndHour"_T };
                    for (int i = 0; i < 2; ++i) {
                        FUCK::SetNextItemWidth(OS::ui::FontSize() * 12.0f);
                        FUCK::SliderFloat(kLabels[i], &hours[i], 0.0f, 24.0f, "%.1f");
                        active   = active || FUCK::IsItemActive();
                        commit   = commit || FUCK::IsItemDeactivatedAfterEdit();
                        released = released || FUCK::IsItemDeactivated();
                    }
                    if (active) {
                        g_conditionEdit.key      = key;
                        g_conditionEdit.hours[0] = hours[0];
                        g_conditionEdit.hours[1] = hours[1];
                    }
                    if (commit) {
                        const float start = hours[0];
                        const float end   = hours[1];
                        MutateRule(a_ruleId, [&, start, end](Rule& r) {
                            if (a_index < r.conditions.size()) {
                                r.conditions[a_index].startHour = start;
                                r.conditions[a_index].endHour   = end;
                            }
                        });
                    }
                    // Only drop the sticky buffer once neither slider is being held: releasing one to grab the other
                    // must not discard the edit in between
                    if (released && !active) {
                        g_conditionEdit.key.clear();
                    }
                    FUCK::TextDisabled("%s", "$MFR_Rule_WrapsMidnight"_T);
                    break;
                }
                case ConditionKind::kWornSlot: {
                    std::vector<std::string> labels;
                    labels.reserve(std::size(kSlotInfo));
                    for (const auto& s : kSlotInfo) {
                        labels.push_back(FUCK::Translate(s.label));
                    }
                    int sel = -1;
                    for (std::size_t i = 0; i < std::size(kSlotInfo); ++i) {
                        if (kSlotInfo[i].bit == a_c.slotBit) {
                            sel = static_cast<int>(i);
                            break;
                        }
                    }
                    const int before = sel;
                    FUCK::SetNextItemWidth(OS::ui::FontSize() * 14.0f);
                    if (FUCK::Combo("##wornslot", &sel, labels) && sel != before && sel >= 0) {
                        const std::uint32_t bit = kSlotInfo[static_cast<std::size_t>(sel)].bit;
                        MutateRule(a_ruleId, [&, bit](Rule& r) {
                            if (a_index < r.conditions.size()) {
                                r.conditions[a_index].slotBit = bit;
                            }
                        });
                    }
                    break;
                }
                case ConditionKind::kAdvanced: {
                    const std::string key = ConditionKey(a_ruleId, a_index);
                    std::string       text =
                        (g_conditionEdit.key == key) ? g_conditionEdit.advancedText : a_c.advancedText;
                    FUCK::SetNextItemWidth(OS::ui::FontSize() * 24.0f);
                    FUCK::InputText("##advtext", &text);
                    if (FUCK::IsItemActive()) {
                        g_conditionEdit.key          = key;
                        g_conditionEdit.advancedText = text;
                    }
                    if (FUCK::IsItemDeactivatedAfterEdit()) {
                        MutateRule(a_ruleId, [&, text](Rule& r) {
                            if (a_index < r.conditions.size()) {
                                r.conditions[a_index].advancedText = text;
                            }
                        });
                    }
                    if (FUCK::IsItemDeactivated()) {
                        g_conditionEdit.key.clear();
                    }
                    FUCK::TextDisabled("%s", "$MFR_Rule_AdvSyntax"_T);
                    FUCK::TextDisabled("%s",
                                       "$MFR_Rule_AdvExample"_T);
                    FUCK::TextDisabled("%s", "$MFR_Rule_AdvOperators"_T);
                    break;
                }
                case ConditionKind::kDialogue:
                    FUCK::TextDisabled("%s", "$MFR_Rule_TalkingNote"_T);
                    FUCK::TextDisabled("%s", "$MFR_Rule_NothingToSet"_T);
                    break;
                case ConditionKind::kVampire:
                    FUCK::TextDisabled("%s", "$MFR_Rule_VampireNote"_T);
                    FUCK::TextDisabled("%s", "$MFR_Rule_NothingToSet"_T);
                    break;
                case ConditionKind::kCasting:
                    FUCK::TextDisabled("%s", "$MFR_Rule_CastingNote"_T);
                    FUCK::TextDisabled("%s",
                                       "$MFR_Rule_CastingHold"_T);
                    FUCK::TextDisabled(
                        "$MFR_Rule_CastingLinger"_T,
                        static_cast<double>(Settings::GetSingleton().castHoldSeconds));
                    FUCK::TextDisabled("%s",
                                       "$MFR_Rule_CastingScript"_T);
                    break;
                case ConditionKind::kInterior:
                case ConditionKind::kCombat:
                case ConditionKind::kSneaking:
                case ConditionKind::kSwimming:
                case ConditionKind::kMounted:
                    FUCK::TextDisabled("%s", "$MFR_Rule_NothingToSet"_T);
                    break;
            }

            FUCK::Separator();
            if (OS::ui::Button("$MFR_Rule_RemoveCondition"_T).clicked) {
                MutateRule(a_ruleId, [&](Rule& r) {
                    Rules::EraseCondition(r, a_index);  // ends its or group
                });
                FUCK::CloseCurrentPopup();
            }
            FUCK::EndPopup();
        }

        struct ChipFlow {
            float left     = 0.0f;   // screen X a wrapped line restarts at
            float right    = 0.0f;   // screen X the flow must not cross
            float spacing  = 0.0f;
            float pen      = 0.0f;   // screen X just past the last item drawn
            float framePad = -1.0f;
            bool  first    = true;

            [[nodiscard]] float Predict(const char* a_text) const {
                const float pad = framePad >= 0.0f ? framePad : OS::ui::FramePadding().x * 2.0f;
                return FUCK::CalcTextSize(a_text).x + pad;
            }

            void Place(float a_width) {
                if (first) {
                    first = false;
                    return;  // nothing on this line yet, so nothing to wrap against
                }
                if (pen + spacing + a_width <= right) {
                    FUCK::SameLine();
                }
                // Otherwise fall through: the cursor is already on the next line.
            }

            void Commit(const char* a_text) {
                pen = FUCK::GetItemRectMax().x;
                if (framePad < 0.0f) {
                    framePad = std::max(
                        0.0f, FUCK::GetItemRectSize().x - FUCK::CalcTextSize(a_text).x);
                }
            }
        };

        // ---- one condition chip ---------------------------------------------
        void DrawConditionChip(const std::string& a_ruleId, std::size_t a_index, const Condition& a_c,
                               const WorldSnapshot& a_snapshot, bool a_editable, bool a_isLast) {
            const bool   live  = Matches(a_c, a_snapshot, a_ruleId, a_index);
            const ImVec4 color = live ? kLiveColor : FUCK::GetStyleColorVec4(ImGuiCol_TextDisabled);
            const std::string label = ChipText(a_c, a_isLast);
            FUCK::PushID(static_cast<int>(a_index));

            FUCK::PushStyleColor(ImGuiCol_Text, color);
            const auto chipBtn = OS::ui::Button(label.c_str());
            FUCK::PopStyleColor();
            if (chipBtn.hovered) {
                FUCK::SetTooltip(live ? "$MFR_Rule_CurrentlyTrue"_T : "$MFR_Rule_CurrentlyFalse"_T);
            }
            if (chipBtn.clicked && a_editable) {
                FUCK::OpenPopup(fmt::format("rules_cond_{}_{}", a_ruleId, a_index).c_str());
            }
            if (a_editable) {
                DrawConditionEditorPopup(a_ruleId, a_index, a_c, a_isLast);
            }
            FUCK::PopID();
        }

        bool g_tutorialRowClaimed = false;

        void DrawAddConditionButton(const std::string& a_ruleId, bool a_tutorialRow) {
            const std::string popupId = "rules_addcond_" + a_ruleId;
            if (OS::ui::Button("$MFR_Rule_AddCondition"_T).clicked) {
                FUCK::OpenPopup(popupId.c_str());
            }
            if (a_tutorialRow) {
                Tutorial::PublishAnchor(Tutorial::Anchor::kRuleAddCondition,
                                        FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
            }
            if (!FUCK::BeginPopup(popupId.c_str())) {
                return;
            }
            for (const auto& [kind, negate, label] : kAddConditionEntries) {
                if (FUCK::Selectable(FUCK::Translate(label))) {
                    MutateRule(a_ruleId, [&](Rule& r) {
                        Condition c;
                        c.kind   = kind;
                        c.negate = negate;
                        if (kind == ConditionKind::kTimeOfDay) {
                            c.startHour = 0.0f;
                            c.endHour   = 24.0f;
                        }
                        r.conditions.push_back(std::move(c));
                    });
                    Tutorial::NotifyAction(Tutorial::Action::kAddedCondition);
                    FUCK::CloseCurrentPopup();
                }
            }
            FUCK::EndPopup();
        }

        void DrawConditionFlow(const Rule& a_rule, const WorldSnapshot& a_snapshot, bool a_editable,
                               float a_rightEdge, float a_spacing, float a_leftX) {
            if (a_rule.conditions.empty() && !a_editable) {
                return;  // a pack rule with no clauses has nothing to show
            }
            FUCK::SetCursorPosX(a_leftX);
            ChipFlow flow;
            flow.left    = FUCK::GetCursorScreenPos().x;
            flow.right   = a_rightEdge;
            flow.spacing = a_spacing;
            flow.pen     = flow.left;

            for (std::size_t i = 0; i < a_rule.conditions.size(); ++i) {
                const bool        isLast = i + 1 == a_rule.conditions.size();
                const std::string text   = ChipText(a_rule.conditions[i], isLast);
                flow.Place(flow.Predict(text.c_str()));
                DrawConditionChip(a_rule.id, i, a_rule.conditions[i], a_snapshot, a_editable, isLast);
                flow.Commit(text.c_str());
            }
            if (a_editable) {
                const char* const kAddLabel = "$MFR_Rule_AddCondition"_T;
                flow.Place(flow.Predict(kAddLabel));
                DrawAddConditionButton(a_rule.id, /*tutorialRow*/ false);
                flow.Commit(kAddLabel);
            }
        }

        constexpr std::uint32_t kHeadgearBits[] = {
            BitForEditorSlot(31),  // hair / helmet
            BitForEditorSlot(41),  // long hair
            BitForEditorSlot(42),  // circlet
        };

        enum class HeadgearState { kDefault = 0, kHidden, kShown };

        [[nodiscard]] HeadgearState HeadgearStateOf(const Overlay& a_overlay) {
            const auto it = a_overlay.find(kHeadgearBits[0]);
            if (it == a_overlay.end()) {
                return HeadgearState::kDefault;
            }
            if (it->second.kind == SlotEntry::Kind::kHide) {
                return HeadgearState::kHidden;
            }
            if (it->second.kind == SlotEntry::Kind::kPassthrough) {
                return HeadgearState::kShown;
            }
            return HeadgearState::kDefault;  // a style entry; the popup owns those
        }

        void SetHeadgearState(const std::string& a_ruleId, HeadgearState a_state) {
            MutateRule(a_ruleId, [a_state](Rule& r) {
                for (const auto bit : kHeadgearBits) {
                    const auto it = r.overlay.find(bit);
                    if (a_state == HeadgearState::kDefault) {
                        if (it != r.overlay.end() &&
                            it->second.kind != SlotEntry::Kind::kStyle) {
                            r.overlay.erase(it);
                        }
                        continue;
                    }
                    r.overlay[bit] = a_state == HeadgearState::kHidden
                                         ? SlotEntry{ SlotEntry::Kind::kHide, {} }
                                         : SlotEntry{};  // kPassthrough == "show it"
                }
            });
            // Clearing back to default is a removal, not an effect, so only the
            // two states that write one satisfy the tutorial's Then step.
            if (a_state != HeadgearState::kDefault) {
                Tutorial::NotifyAction(Tutorial::Action::kAddedEffect);
            }
        }

        [[nodiscard]] std::string WornHeadgearSummary(std::uint32_t a_wornMask) {
            std::string out;
            for (const auto bit : kHeadgearBits) {
                if (((a_wornMask >> bit) & 1u) != 0) {
                    if (!out.empty()) {
                        out += ", ";
                    }
                    out += SlotLabel(bit);
                }
            }
            return out;
        }

        struct EffectChip {
            enum class Kind : std::uint8_t { kBase, kHeadgear, kSlot };
            Kind          kind{ Kind::kBase };
            std::uint32_t bit{ 0 };  // kSlot only
            std::string   text;
        };

        [[nodiscard]] std::vector<EffectChip> BuildEffectChips(const Rule& a_rule) {
            std::vector<EffectChip> out;
            if (a_rule.base.kind == BaseKind::kRealGear) {
                out.push_back({ EffectChip::Kind::kBase, 0, "$MFR_Rule_WearReal"_T });
            } else if (a_rule.base.kind == BaseKind::kOutfit) {
                out.push_back({ EffectChip::Kind::kBase, 0,
                                "$MFR_Rule_WearOpen"_T + a_rule.base.outfitName + "$MFR_Rule_WearClose"_T });
            }

            const auto              hg = HeadgearStateOf(a_rule.overlay);
            std::set<std::uint32_t> grouped;
            if (hg != HeadgearState::kDefault) {
                const auto want = hg == HeadgearState::kHidden ? SlotEntry::Kind::kHide
                                                               : SlotEntry::Kind::kPassthrough;
                for (const auto bit : kHeadgearBits) {
                    const auto it = a_rule.overlay.find(bit);
                    if (it != a_rule.overlay.end() && it->second.kind == want) {
                        grouped.insert(bit);
                    }
                }
                out.push_back({ EffectChip::Kind::kHeadgear, 0,
                                hg == HeadgearState::kHidden ? "$MFR_Rule_HideHeadgear"_T : "$MFR_Rule_ShowHeadgear"_T });
            }

            for (const auto& [bit, entry] : a_rule.overlay) {
                if (grouped.count(bit) != 0) {
                    continue;
                }
                if (entry.kind == SlotEntry::Kind::kHide) {
                    out.push_back({ EffectChip::Kind::kSlot, bit, (std::string("$MFR_Rule_HideSlot"_T) + " ") + SlotLabel(bit) });
                } else if (entry.kind == SlotEntry::Kind::kPassthrough) {
                    out.push_back({ EffectChip::Kind::kSlot, bit, (std::string("$MFR_Rule_ShowSlot"_T) + " ") + SlotLabel(bit) });
                } else if (entry.kind == SlotEntry::Kind::kStyle) {
                    const char* nm = nullptr;
                    if (auto* armo = StyleRef::Resolve(entry.style)) {
                        nm = armo->GetName();
                    }
                    out.push_back({ EffectChip::Kind::kSlot, bit,
                                    (std::string("$MFR_Rule_RestyleSlot"_T) + " ") + SlotLabel(bit) + (" " + std::string("$MFR_Rule_RestyleTo"_T) + " ") +
                                        (nm && *nm ? nm : "$MFR_Rule_Missing"_T) });
                }
            }
            return out;
        }

        void SetBase(const std::string& a_ruleId, Base a_base) {
            MutateRule(a_ruleId, [b = std::move(a_base)](Rule& r) { r.base = b; });
            Tutorial::NotifyAction(Tutorial::Action::kAddedEffect);
        }

        void SetSlotEntry(const std::string& a_ruleId, std::uint32_t a_bit,
                          std::optional<SlotEntry> a_entry) {
            MutateRule(a_ruleId, [a_bit, a_entry](Rule& r) {
                if (a_entry) {
                    r.overlay[a_bit] = *a_entry;
                } else {
                    r.overlay.erase(a_bit);
                }
            });
            if (a_entry) {
                Tutorial::NotifyAction(Tutorial::Action::kAddedEffect);
            }
        }

        void DrawOutfitChoices(const std::string& a_ruleId,
                               const std::vector<std::string>& a_libNames,
                               const Base&                     a_current) {
            for (std::size_t i = 0; i < a_libNames.size(); ++i) {
                const auto& name = a_libNames[i];
                const bool  selected =
                    a_current.kind == BaseKind::kOutfit && a_current.outfitName == name;
                FUCK::PushID(static_cast<int>(i));
                if (FUCK::Selectable((std::string("$MFR_Rule_WearOpen"_T) + name + "$MFR_Rule_WearClose"_T).c_str(), selected)) {
                    Base b;
                    b.kind       = BaseKind::kOutfit;
                    b.outfitName = name;
                    SetBase(a_ruleId, std::move(b));
                    FUCK::CloseCurrentPopup();
                }
                FUCK::PopID();
            }
            if (FUCK::Selectable("$MFR_Rule_WearReal"_T, a_current.kind == BaseKind::kRealGear)) {
                Base b;
                b.kind = BaseKind::kRealGear;
                SetBase(a_ruleId, std::move(b));
                FUCK::CloseCurrentPopup();
            }
        }

        void DrawEffectEditPopup(const std::string& a_ruleId, const EffectChip& a_chip,
                                 const Rule&                     a_rule,
                                 const std::vector<std::string>& a_libNames, std::size_t a_index) {
            const std::string popupId = fmt::format("rules_effect_{}_{}", a_ruleId, a_index);
            if (!FUCK::BeginPopup(popupId.c_str())) {
                return;
            }
            switch (a_chip.kind) {
                case EffectChip::Kind::kBase:
                    DrawOutfitChoices(a_ruleId, a_libNames, a_rule.base);
                    FUCK::Separator();
                    if (FUCK::Selectable("$MFR_Rule_RemoveKeepLook"_T)) {
                        SetBase(a_ruleId, Base{});  // kKeep
                        FUCK::CloseCurrentPopup();
                    }
                    break;
                case EffectChip::Kind::kHeadgear: {
                    const auto current = HeadgearStateOf(a_rule.overlay);
                    if (FUCK::Selectable("$MFR_Rule_HideHeadgear"_T, current == HeadgearState::kHidden)) {
                        SetHeadgearState(a_ruleId, HeadgearState::kHidden);
                        FUCK::CloseCurrentPopup();
                    }
                    if (FUCK::Selectable("$MFR_Rule_ShowHeadgear"_T, current == HeadgearState::kShown)) {
                        SetHeadgearState(a_ruleId, HeadgearState::kShown);
                        FUCK::CloseCurrentPopup();
                    }
                    FUCK::Separator();
                    if (FUCK::Selectable("$MFR_Rule_Remove"_T)) {
                        SetHeadgearState(a_ruleId, HeadgearState::kDefault);
                        FUCK::CloseCurrentPopup();
                    }
                    break;
                }
                case EffectChip::Kind::kSlot: {
                    const auto it      = a_rule.overlay.find(a_chip.bit);
                    const bool hidden  = it != a_rule.overlay.end() &&
                                        it->second.kind == SlotEntry::Kind::kHide;
                    const bool shown   = it != a_rule.overlay.end() &&
                                       it->second.kind == SlotEntry::Kind::kPassthrough;
                    const bool neverHide = ((kNeverHideMask >> a_chip.bit) & 1u) != 0;
                    if (!neverHide && FUCK::Selectable((std::string((std::string("$MFR_Rule_HideSlot"_T) + " ")) + SlotLabel(a_chip.bit)).c_str(),
                                                       hidden)) {
                        SetSlotEntry(a_ruleId, a_chip.bit,
                                     SlotEntry{ SlotEntry::Kind::kHide, {} });
                        FUCK::CloseCurrentPopup();
                    }
                    if (FUCK::Selectable((std::string((std::string("$MFR_Rule_ShowSlot"_T) + " ")) + SlotLabel(a_chip.bit)).c_str(), shown)) {
                        SetSlotEntry(a_ruleId, a_chip.bit, SlotEntry{});
                        FUCK::CloseCurrentPopup();
                    }
                    FUCK::Separator();
                    if (FUCK::Selectable("$MFR_Rule_Remove"_T)) {
                        SetSlotEntry(a_ruleId, a_chip.bit, std::nullopt);
                        FUCK::CloseCurrentPopup();
                    }
                    break;
                }
            }
            FUCK::EndPopup();
        }

        void DrawAddEffectButton(const Rule& a_rule, const std::vector<std::string>& a_libNames,
                                 std::uint32_t a_wornMask, bool a_tutorialRow) {
            const std::string popupId = "rules_addeffect_" + a_rule.id;
            if (OS::ui::Button("$MFR_Rule_AddEffect"_T).clicked) {
                FUCK::OpenPopup(popupId.c_str());
            }
            if (a_tutorialRow) {
                Tutorial::PublishAnchor(Tutorial::Anchor::kRuleAddEffect,
                                        FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
            }
            if (!FUCK::BeginPopup(popupId.c_str())) {
                return;
            }
            if (a_rule.base.kind == BaseKind::kKeep) {
                DrawOutfitChoices(a_rule.id, a_libNames, a_rule.base);
                FUCK::Separator();
            }
            if (HeadgearStateOf(a_rule.overlay) == HeadgearState::kDefault) {
                if (FUCK::Selectable("$MFR_Rule_HideHeadgear"_T)) {
                    SetHeadgearState(a_rule.id, HeadgearState::kHidden);
                    FUCK::CloseCurrentPopup();
                }
                if (FUCK::Selectable("$MFR_Rule_ShowHeadgear"_T)) {
                    SetHeadgearState(a_rule.id, HeadgearState::kShown);
                    FUCK::CloseCurrentPopup();
                }
                if (FUCK::IsItemHovered()) {
                    const std::string worn = WornHeadgearSummary(a_wornMask);
                    FUCK::SetTooltip(
                        (std::string((std::string("$MFR_Rule_HeadgearTip"_T) + " ")) +
                         (worn.empty() ? std::string("$MFR_Rule_HeadgearNone"_T) : worn) +
                         "$MFR_Rule_HeadgearMasks"_T)
                            .c_str());
                }
                FUCK::Separator();
            }
            if (FUCK::Selectable("$MFR_Rule_OtherSlots"_T)) {
                FUCK::CloseCurrentPopup();
                g_openOverlayForRule = a_rule.id;
            }
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_Rule_OtherSlotsTip"_T);
            }
            FUCK::EndPopup();
        }

        [[nodiscard]] float RowRoom() { return OS::ui::FontSize() * 0.3f; }

        struct CardSpacing {
            CardSpacing() {
                const ImVec2 cur = OS::ui::ItemSpacing();
                FUCK::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                                   ImVec2(cur.x, std::max(cur.y, RowRoom())));
            }
            ~CardSpacing() { FUCK::PopStyleVar(); }
            CardSpacing(const CardSpacing&)            = delete;
            CardSpacing& operator=(const CardSpacing&) = delete;
        };

        // ---- one save-owned (editable) rule row -----------------------------
        void DrawEditableRule(const Rule& a_rule, const WorldSnapshot& a_snapshot,
                             const std::vector<std::string>& a_libNames,
                             const std::map<std::string, std::string>& a_advancedInvalid,
                             bool a_isWinner) {
            FUCK::PushID(a_rule.id.c_str());
            const CardSpacing roomy;
            const bool tutorialRow = !g_tutorialRowClaimed;
            g_tutorialRowClaimed   = true;

            const float em      = OS::ui::FontSize();
            const float spacing = OS::ui::ItemSpacing().x;
            const float rowLeft = FUCK::GetCursorPos().x;
            const float avail   = FUCK::GetContentRegionAvail().x;

            const std::string gripTxt  = ICON_FA_GRIP_VERTICAL;
            const std::string trashTxt = ICON_FA_TRASH;
            const std::string warnTxt  = ICON_FA_TRIANGLE_EXCLAMATION;
            const ImVec2 rowOrigin = FUCK::GetCursorScreenPos();
            FUCK::InvisibleButton("##rowdrop", ImVec2(std::max(1.0f, avail), FUCK::GetFrameHeight()),
                                  ImGuiButtonFlags_AllowOverlap);
            AcceptRuleDropOnLastItem(a_rule.id);
            FUCK::SetCursorScreenPos(rowOrigin);  // rewind and draw the row on top

            FUCK::PushStyleColor(ImGuiCol_Text, FUCK::GetStyleColorVec4(ImGuiCol_TextDisabled));
            FUCK::Button(gripTxt.c_str());
            FUCK::PopStyleColor();
            const float gripW = FUCK::GetItemRectSize().x;
            // What the theme really pads a framed widget by, both sides.
            const float framePad =
                std::max(0.0f, (gripW - FUCK::CalcTextSize(gripTxt.c_str()).x) * 0.5f);
            const auto buttonW = [&](const char* a_text) {
                return FUCK::CalcTextSize(a_text).x + framePad * 2.0f;
            };

            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_Rule_DragTip"_T);
            }
            FUCK::PushStyleVar(ImGuiStyleVar_WindowPadding,
                               ImVec2(em * 0.55f, em * 0.35f));
            if (FUCK::BeginDragDropSource(FUCK::DragDropFlags::kNone)) {
                FUCK::SetDragDropPayload(kRuleDragType, a_rule.id.c_str(), a_rule.id.size() + 1);
                FUCK::PushStyleColor(ImGuiCol_Text, kLiveColor);
                FUCK::TextUnformatted((gripTxt + "  " + a_rule.name).c_str());
                FUCK::PopStyleColor();
                FUCK::EndDragDropSource();
            }
            FUCK::PopStyleVar();
            FUCK::SameLine();

            bool enabled = a_rule.enabled;
            if (FUCK::Checkbox("##enabled", &enabled, false, false)) {
                MutateRule(a_rule.id, [&](Rule& r) { r.enabled = enabled; });
            }
            FUCK::SameLine();

            const char*  stateTxt = RuleStateWord(a_rule.enabled, a_isWinner);
            const ImVec4 stateCol = (a_rule.enabled && a_isWinner)
                                        ? kLiveColor
                                        : FUCK::GetStyleColorVec4(ImGuiCol_TextDisabled);
            float stateWidest = 0.0f;
            for (const char* s : { "$MFR_Rule_StateOff"_T, "$MFR_Rule_StateActive"_T, "$MFR_Rule_StateWaiting"_T }) {
                stateWidest = std::max(stateWidest, FUCK::CalcTextSize(s).x);
            }

            const float tailAfterState = FUCK::CalcTextSize(warnTxt.c_str()).x +
                                         buttonW(trashTxt.c_str()) + spacing;
            const float trailing       = stateWidest + spacing + tailAfterState;
            const float consumed = FUCK::GetCursorPos().x - rowLeft;
            const float fields   = std::max(em * 8.0f, avail - consumed - trailing - spacing * 2.0f);

            {
                std::string name =
                    (g_nameEdit.ruleId == a_rule.id) ? g_nameEdit.buffer : a_rule.name;
                FUCK::SetNextItemWidth(fields);
                if (a_isWinner) {
                    FUCK::PushStyleColor(ImGuiCol_Text, kLiveColor);
                }
                FUCK::InputText("##name", &name);
                if (a_isWinner) {
                    FUCK::PopStyleColor();
                }
                if (FUCK::IsItemActive()) {
                    g_nameEdit.ruleId = a_rule.id;
                    g_nameEdit.buffer = name;
                }
                if (FUCK::IsItemDeactivatedAfterEdit()) {
                    MutateRule(a_rule.id, [&](Rule& r) { r.name = name; });
                }
                if (FUCK::IsItemDeactivated()) {
                    g_nameEdit.ruleId.clear();
                }
            }
            FUCK::SameLine();
            FUCK::SetCursorPosX(rowLeft + avail - trailing);

            {
                FUCK::AlignTextToFramePadding();
                FUCK::TextColored(stateCol, "%s", stateTxt);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip(
                        !a_rule.enabled
                            ? "$MFR_Rule_StateOffTip"_T
                        : a_isWinner
                            ? "$MFR_Rule_StateActiveTip"_T
                            : "$MFR_Rule_StateWaitingTip"_T);
                }
                FUCK::SameLine();
                FUCK::SetCursorPosX(rowLeft + avail - tailAfterState);
            }

            if (const auto info = ResolveInvalid(a_rule, a_advancedInvalid); info.invalid) {
                FUCK::TextColored(kBadColor, "%s", warnTxt.c_str());
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip(info.reason.empty() ? "$MFR_Rule_Invalid"_T : info.reason.c_str());
                }
            } else {
                // Hold the slot so the row does not shift when a rule flips valid.
                FUCK::Dummy(ImVec2(FUCK::CalcTextSize(warnTxt.c_str()).x, 1.0f));
            }

            FUCK::SameLine();
            const auto deleteBtn = OS::ui::Button(ICON_FA_TRASH);
            if (deleteBtn.clicked) {
                const std::string id = a_rule.id;
                RuleStore::WithRules([id](RuleSet& rules) {
                    std::erase_if(rules, [&](const Rule& r) { return r.id == id; });
                });
                WorldWatch::RequestEvaluationForUserEdit();
                FUCK::PopID();
                return;
            }
            if (deleteBtn.hovered) {
                FUCK::SetTooltip("$MFR_Rule_DeleteTip"_T);
            }

            const float labelW = std::max(FUCK::CalcTextSize("$MFR_Rule_When"_T).x,
                                          FUCK::CalcTextSize("$MFR_Rule_Then"_T).x) +
                                 spacing * 2.0f;
            const float flowRight = rowOrigin.x + avail;

            const auto beginFlowRow = [&](const char* a_label) {
                FUCK::AlignTextToFramePadding();
                FUCK::TextDisabled("%s", a_label);
                FUCK::SameLine();
                FUCK::SetCursorPosX(rowLeft + labelW);
                ChipFlow f;
                f.left    = FUCK::GetCursorScreenPos().x;
                f.right   = flowRight;
                f.spacing = spacing;
                f.pen     = f.left;
                return f;
            };

            {
                ChipFlow flow = beginFlowRow("$MFR_Rule_When"_T);
                for (std::size_t i = 0; i < a_rule.conditions.size(); ++i) {
                    const bool        isLast = i + 1 == a_rule.conditions.size();
                    const std::string text   = ChipText(a_rule.conditions[i], isLast);
                    flow.Place(flow.Predict(text.c_str()));
                    DrawConditionChip(a_rule.id, i, a_rule.conditions[i], a_snapshot,
                                      /*editable=*/true, isLast);
                    flow.Commit(text.c_str());
                }
                const char* const kAdd = "$MFR_Rule_AddCondition"_T;
                flow.Place(flow.Predict(kAdd));
                DrawAddConditionButton(a_rule.id, tutorialRow);
                flow.Commit(kAdd);
                if (a_rule.conditions.empty()) {
                    flow.Place(flow.Predict("$MFR_Rule_Always"_T));
                    FUCK::AlignTextToFramePadding();
                    FUCK::TextDisabled("%s", "$MFR_Rule_Always"_T);
                    flow.Commit("$MFR_Rule_Always"_T);
                }
            }
            {
                ChipFlow   flow    = beginFlowRow("$MFR_Rule_Then"_T);
                const auto effects = BuildEffectChips(a_rule);
                for (std::size_t i = 0; i < effects.size(); ++i) {
                    const auto& fx = effects[i];
                    flow.Place(flow.Predict(fx.text.c_str()));
                    FUCK::PushID(static_cast<int>(i));
                    const auto chipBtn = OS::ui::Button(fx.text.c_str());
                    if (chipBtn.clicked) {
                        FUCK::OpenPopup(
                            fmt::format("rules_effect_{}_{}", a_rule.id, i).c_str());
                    }
                    DrawEffectEditPopup(a_rule.id, fx, a_rule, a_libNames, i);
                    FUCK::PopID();
                    // The flow measures the last item, the button or a plain TextDisabled chip
                    flow.Commit(fx.text.c_str());
                }
                const char* const kAddFx = "$MFR_Rule_AddEffect"_T;
                flow.Place(flow.Predict(kAddFx));
                DrawAddEffectButton(a_rule, a_libNames, a_snapshot.wornSlotMask, tutorialRow);
                flow.Commit(kAddFx);
                if (effects.empty()) {
                    flow.Place(flow.Predict("$MFR_Rule_NothingYet"_T));
                    FUCK::AlignTextToFramePadding();
                    FUCK::TextDisabled("%s", "$MFR_Rule_NothingYet"_T);
                    flow.Commit("$MFR_Rule_NothingYet"_T);
                }
            }

            if (g_openOverlayForRule == a_rule.id) {
                g_openOverlayForRule.clear();
                FUCK::OpenPopup(("rules_overlay_" + a_rule.id).c_str());
            }
            DrawOverlayPopup(a_rule.id, a_rule.overlay);

            FUCK::PopID();
        }

        void DrawPackRule(const Rule& a_rule,
                          const WorldSnapshot& a_snapshot,
                          const std::map<std::string, std::string>& a_advancedInvalid) {
            FUCK::PushID(a_rule.id.c_str());
            const CardSpacing roomy;

            const ImVec2 rowOrigin = FUCK::GetCursorScreenPos();
            const float  rowLeft   = FUCK::GetCursorPos().x;  // window space, for SetCursorPosX
            const float  avail     = FUCK::GetContentRegionAvail().x;
            const float  spacing   = OS::ui::ItemSpacing().x;

            const float nameX = FUCK::GetCursorPos().x;
            FUCK::AlignTextToFramePadding();
            FUCK::BeginDisabled(true);
            FUCK::TextUnformatted(a_rule.name.c_str());
            FUCK::EndDisabled();
            FUCK::SameLine();
            FUCK::TextDisabled("$MFR_Rule_Pack"_T, a_rule.packName.c_str());

            FUCK::SameLine();
            const char* baseLabel = a_rule.base.kind == BaseKind::kRealGear ? "$MFR_Rule_RealGear"_T
                                    : a_rule.base.kind == BaseKind::kOutfit
                                        ? a_rule.base.outfitName.c_str()
                                        : "$MFR_Rule_KeepLook"_T;
            FUCK::TextDisabled("-> %s", baseLabel);

            if (!a_rule.overlay.empty()) {
                FUCK::SameLine();
                FUCK::TextDisabled("$MFR_Rule_PlusOverlay"_T, static_cast<int>(a_rule.overlay.size()));
                if (FUCK::IsItemHovered()) {
                    std::string tip = "$MFR_Rule_HidesOrRestyles"_T;
                    for (const auto& [bit, entry] : a_rule.overlay) {
                        tip += "\n  " + SlotLabel(bit) + (" " + std::string("$MFR_Rule_SlotParen"_T) + " ") + std::to_string(bit + 30u) +
                               ")" + (entry.kind == SlotEntry::Kind::kHide ? (" " + std::string("$MFR_Rule_DashHidden"_T)) : (" " + std::string("$MFR_Rule_DashRestyled"_T)));
                    }
                    tip += "$MFR_Rule_CopyHint"_T;
                    FUCK::SetTooltip(tip.c_str());
                }
            }

            if (const auto info = ResolveInvalid(a_rule, a_advancedInvalid); info.invalid) {
                FUCK::SameLine();
                FUCK::TextColored(kBadColor, "%s", ICON_FA_TRIANGLE_EXCLAMATION);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip(info.reason.empty() ? "$MFR_Rule_Invalid"_T : info.reason.c_str());
                }
            }

            {
                const std::string kImportIcon = ICON_FA_FILE_IMPORT;
                static float g_importBtnW = -1.0f;
                const float  predicted =
                    g_importBtnW > 0.0f
                        ? g_importBtnW
                        : FUCK::CalcTextSize(kImportIcon.c_str()).x +
                              OS::ui::FramePadding().x * 2.0f;
                FUCK::SameLine();
                FUCK::SetCursorPosX(
                    std::max(FUCK::GetCursorPos().x, rowLeft + avail - predicted));
                const auto importBtn = OS::ui::Button(kImportIcon.c_str());
                if (importBtn.clicked) {
                    CopyPackRuleToOwn(a_rule);
                }
                // The button's width, which the next frame lays out against
                g_importBtnW = importBtn.max.x - importBtn.min.x;
                if (importBtn.hovered) {
                    // Short: by the time someone hovers, they know what a copy
                    // lets them change.
                    FUCK::SetTooltip("$MFR_Rule_CopyTip"_T);
                }
            }

            DrawConditionFlow(a_rule, a_snapshot, /*editable=*/false, rowOrigin.x + avail,
                              spacing, nameX);

            FUCK::PopID();
        }

        std::mutex  g_loadSeedResultLock;
        bool        g_loadSeedResultPending = false;
        std::string g_loadSeedResultText;

        void PostLoadSeedResult(std::string a_text) {
            std::scoped_lock l(g_loadSeedResultLock);
            g_loadSeedResultPending = true;
            g_loadSeedResultText    = std::move(a_text);
        }

        // Render-thread-only display state, latched from the pending result
        // (if any) once per Draw() call.
        std::string g_loadSeedDisplayText;
        double      g_loadSeedDisplayUntil = 0.0;

        void PumpLoadSeedResult() {
            std::string text;
            {
                std::scoped_lock l(g_loadSeedResultLock);
                if (!g_loadSeedResultPending) {
                    return;
                }
                text                    = std::move(g_loadSeedResultText);
                g_loadSeedResultText.clear();
                g_loadSeedResultPending = false;
            }
            g_loadSeedDisplayText  = std::move(text);
            g_loadSeedDisplayUntil = FUCK::GetTime() + 6.0;
        }

        struct Starter {
            const char*   label;
            const char*   ruleName;
            ConditionKind kind;
            const char*   tip;
        };

        void CreateStarterRule(const Starter& a_starter, const std::string& a_outfitName) {
            // Merged() before WithRules: taking it inside would ask the store
            // for the merged set while holding its own lock.
            const std::string newId = GenerateRuleId(RuleStore::Merged());
            RuleStore::WithRules([&](RuleSet& rules) {
                Rule r;
                r.id      = newId;
                r.name    = FUCK::Translate(a_starter.ruleName);
                r.enabled = true;
                Condition c;
                c.kind = a_starter.kind;
                r.conditions.push_back(c);
                if (!a_outfitName.empty()) {
                    r.base.kind       = BaseKind::kOutfit;
                    r.base.outfitName = a_outfitName;
                }
                rules.insert(rules.begin(), std::move(r));
                RenumberByPositionLocked(rules);
            });
            WorldWatch::RequestEvaluationForUserEdit();
            g_scrollToRuleId = newId;
            // The tutorial's one ask on this page. A no-op unless a step is
            // waiting for exactly this, so no guard is needed here.
            Tutorial::NotifyAction(Tutorial::Action::kMadeRule);
        }

        void DrawFirstRuleGuide(const std::vector<std::string>& a_outfitNames) {
            const std::string outfit =
                a_outfitNames.empty() ? std::string{} : a_outfitNames.front();

            FUCK::TextWrapped(
                "%s", "$MFR_Rule_GuideIntro"_T);
            FUCK::Spacing();

            static constexpr Starter kStarters[] = {
                { "$MFR_Rule_StarterIndoors", "$MFR_Rule_StarterIndoorsName", ConditionKind::kInterior,
                  "$MFR_Rule_StarterIndoorsTip" },
                { "$MFR_Rule_StarterCombat", "$MFR_Rule_StarterCombatName", ConditionKind::kCombat,
                  "$MFR_Rule_StarterCombatTip" },
                { "$MFR_Rule_StarterSneaking", "$MFR_Rule_StarterSneakingName", ConditionKind::kSneaking,
                  "$MFR_Rule_StarterSneakingTip" },
            };
            const ImVec2 startersMin = FUCK::GetCursorScreenPos();
            float        startersMaxX = startersMin.x;
            float        startersMaxY = startersMin.y;
            for (std::size_t i = 0; i < std::size(kStarters); ++i) {
                const auto& starter = kStarters[i];
                if (i > 0) {
                    FUCK::SameLine();
                }
                if (OS::ui::Button(FUCK::Translate(starter.label)).clicked) {
                    CreateStarterRule(starter, outfit);
                }
                if (FUCK::IsItemHovered()) {
                    // No full stop at the end: the standing tooltip rule.
                    const std::string tip =
                        outfit.empty()
                            ? std::string(FUCK::Translate(starter.tip)) + "$MFR_Rule_StarterNoOutfits"_T
                            : std::string(FUCK::Translate(starter.tip)) + "$MFR_Rule_StarterWillWear"_T + outfit +
                                  "$MFR_Rule_StarterPickAnother"_T;
                    FUCK::SetTooltip(tip.c_str());
                }
                const ImVec2 btnMax = FUCK::GetItemRectMax();
                startersMaxX        = std::max(startersMaxX, btnMax.x);
                startersMaxY        = std::max(startersMaxY, btnMax.y);
            }
            Tutorial::PublishAnchor(Tutorial::Anchor::kRuleStarters, startersMin,
                                    ImVec2(startersMaxX, startersMaxY));
            FUCK::Spacing();
            FUCK::TextDisabled(
                "%s", "$MFR_Rule_GuideBlank"_T);
        }
    }  // namespace

    void Draw(const std::vector<std::string>& a_playerOutfitNames) {
        PumpLoadSeedResult();

        // The bar's room, taken before the page is sized and fitted to the bar once it's drawn. It carries only Hide outfit, as a
        // rules list has no transaction of its own
        static OS::ui::FooterFit s_footer;
        const float              footerH = s_footer.Height();

        // The page in a child with the window's padding, as the other pages have, and no outline, as the list has its own
        FUCK::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        FUCK::BeginChild("rules_page", ImVec2(0, -footerH), true);
        FUCK::PopStyleColor();

        const auto published   = WorldWatch::GetPublished();
        const auto engineState = RuleStore::GetEngineState();
        const auto merged      = RuleStore::Merged();

        if (engineState.pinned) {
            const bool selfClearing = WorldWatch::PinResolvesOnEditorExit();
            const std::string what =
                engineState.pinnedName.empty()
                    ? std::string("$MFR_Rule_YourRealGear"_T)
                    : fmt::format("'{}'", engineState.pinnedName);
            if (!Rules::AnyRuleCanApply(merged)) {
                WorldWatch::Resume();
            } else if (selfClearing) {
                FUCK::TextColored(
                    kLiveColor, "%s",
                    fmt::format(fmt::runtime("$MFR_Rule_PinnedBanner"_T),
                                what)
                        .c_str());
                FUCK::Separator();
            } else {
                FUCK::AlignTextToFramePadding();
                FUCK::TextColored(
                    kLiveColor, "%s",
                    fmt::format(fmt::runtime("$MFR_Rule_PausedBanner"_T), what).c_str());
                FUCK::SameLine();
                const auto resumeBtn = OS::ui::Button("$MFR_Rule_Resume"_T);
                if (resumeBtn.clicked) {
                    WorldWatch::Resume();
                }
                if (resumeBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Rule_ResumeTip"_T);
                }
                FUCK::Separator();
            }
        }

        // ---- status strip ----
        {
            bool engineOn = engineState.engineEnabled;
            if (FUCK::Checkbox("$MFR_Rule_AutoSwitch"_T, &engineOn, false, false)) {
                WorldWatch::SetEngineEnabled(engineOn);
            }
            const float textY = TextYCenteredOnLastItem();

            SameLineAtY(textY);
            FUCK::TextDisabled("|");
            SameLineAtY(textY);
            FUCK::TextDisabled("%s", "$MFR_Rule_Matched"_T);
            SameLineAtY(textY);
            if (engineState.pinned) {
                FUCK::TextDisabled("%s", "$MFR_Rule_Paused"_T);
            } else if (const auto* winner =
                           FindRuleById(merged, published.decision.matchedRuleId)) {
                FUCK::TextColored(kLiveColor, "%s", winner->name.c_str());
                const auto extra = published.decision.activeRuleIds.size();
                if (extra > 1) {
                    SameLineAtY(textY);
                    FUCK::TextDisabled("$MFR_Rule_More"_T, static_cast<int>(extra - 1));
                    if (FUCK::IsItemHovered()) {
                        std::string tip = "$MFR_Rule_MatchedTip"_T;
                        for (const auto& id : published.decision.activeRuleIds) {
                            const auto* r = FindRuleById(merged, id);
                            tip += "\n  " + (r ? r->name : id);
                        }
                        FUCK::SetTooltip(tip.c_str());
                    }
                }
            } else {
                FUCK::TextDisabled("%s", "$MFR_Rule_None"_T);
            }
        }
        FUCK::Separator();

        const auto newRuleBtn = OS::ui::Button("$MFR_Rule_NewRule"_T);
        Tutorial::PublishAnchor(Tutorial::Anchor::kNewRuleButton, newRuleBtn.min,
                                newRuleBtn.max);
        if (newRuleBtn.clicked) {
            const std::string newId = GenerateRuleId(merged);
            RuleStore::WithRules([newId](RuleSet& rules) {
                Rule r;
                r.id      = newId;
                r.name    = "$MFR_Rule_NewRuleName"_T;
                r.enabled = true;
                rules.insert(rules.begin(), std::move(r));
                RenumberByPositionLocked(rules);
            });
            WorldWatch::RequestEvaluationForUserEdit();
            g_scrollToRuleId = newId;
            Tutorial::NotifyAction(Tutorial::Action::kMadeRule);
        }
        const float toolbarTextY = TextYCenteredOnLastItem();
        if (newRuleBtn.hovered) {
            FUCK::SetTooltip("$MFR_Rule_NewRuleTip"_T);
        }

        FUCK::SameLine();
        if (OS::ui::Button("$MFR_Rule_Import"_T).clicked) {
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] {
                    RuleSet seed;
                    if (RuleStore::LoadSeed(seed)) {
                        std::set<std::string> existing;
                        for (const auto& r : RuleStore::Merged()) {
                            existing.insert(r.id);
                        }
                        std::size_t added = 0;
                        RuleStore::WithRules([&](RuleSet& rules) {
                            for (auto& r : seed) {
                                if (existing.insert(r.id).second) {
                                    rules.push_back(std::move(r));
                                    ++added;
                                }
                            }
                        });
                        WorldWatch::RequestEvaluationForUserEdit();
                        PostLoadSeedResult(added > 0
                                               ? fmt::format(fmt::runtime("$MFR_Rule_Imported"_T), added)
                                               : "$MFR_Rule_ImportNothing"_T);
                    } else {
                        PostLoadSeedResult("$MFR_Rule_ImportMissing"_T);
                    }
                });
            }
        }
        if (FUCK::IsItemHovered()) {
            FUCK::SetTooltip("$MFR_Rule_ImportTip"_T);
        }
        if (!g_loadSeedDisplayText.empty() && FUCK::GetTime() < g_loadSeedDisplayUntil) {
            SameLineAtY(toolbarTextY);
            FUCK::TextDisabled("%s", g_loadSeedDisplayText.c_str());
        }

        g_tutorialRowClaimed = false;  // one claimant per frame; see the flag's note

        const ImVec2 listMin = FUCK::GetCursorScreenPos();
        const ImVec2 listAvail = FUCK::GetContentRegionAvail();
        // Bordered for the window's padding, with the border itself clear, so the rows sit inside the outline drawn after rather
        // than under it
        FUCK::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        FUCK::BeginChild("rules_list", ImVec2(0, 0), true);
        FUCK::PopStyleColor();
        if (OS::ScrollReset::Pending()) {
            FUCK::SetScrollHereY(0.0f);
        }
        Tutorial::PublishAnchor(
            Tutorial::Anchor::kRuleList, listMin,
            ImVec2(listMin.x + listAvail.x, listMin.y + std::max(1.0f, listAvail.y)));
        if (merged.empty()) {
            DrawFirstRuleGuide(a_playerOutfitNames);
        }
        std::size_t ownedCount = 0;
        std::size_t packCount  = 0;
        for (const auto& rule : merged) {
            (rule.packName.empty() ? ownedCount : packCount) += 1;
        }

        std::set<std::string> activeIds;
        if (!engineState.pinned) {
            for (const auto& id : published.decision.activeRuleIds) {
                activeIds.insert(id);
            }
        }

        const ImU32 winnerBg =
            OS::ui::Col(ImVec4(kLiveColor.x, kLiveColor.y, kLiveColor.z, 0.13f));

        {
            const ImVec2 cell = FUCK::GetStyleVarVec(ImGuiStyleVar_CellPadding);
            FUCK::PushStyleVar(ImGuiStyleVar_CellPadding,
                               ImVec2(cell.x, std::max(cell.y, RowRoom())));
        }
        if (FUCK::BeginTable("rules_table", 1,
                             FUCK::TableFlags::kNoSavedSettings |
                                 FUCK::TableFlags::kBordersInnerH)) {
            FUCK::TableSetupColumn("##rule", FUCK::TableColumnFlags::kWidthStretch);

            const auto beginRow = [&](bool a_winner) {
                FUCK::TableNextRow();
                FUCK::TableNextColumn();
                if (a_winner) {
                    FUCK::TableSetBgColor(FUCK::TableBgTarget::kRowBg0, winnerBg);
                }
            };

            const bool sectioned = packCount > 0;

            bool       ownedOpen    = true;
            bool       tailZoneDone = false;
            const auto emitTailZone = [&] {
                if (tailZoneDone || ownedCount == 0 || !ownedOpen) {
                    return;
                }
                tailZoneDone = true;
                beginRow(false);
                FUCK::InvisibleButton("##droptail",
                                      ImVec2(std::max(1.0f, FUCK::GetContentRegionAvail().x),
                                             std::max(4.0f, OS::ui::ItemSpacing().y * 2.0f)));
                AcceptRuleDropAtEndOnLastItem();
            };

            if (sectioned && ownedCount > 0) {
                beginRow(false);
                ownedOpen = FUCK::CollapsingHeader("$MFR_Rule_YourRules"_T,
                                                   ImGuiTreeNodeFlags_DefaultOpen);
            }

            bool packsOpen      = false;
            bool packHeaderDone = false;
            for (const auto& rule : merged) {
                const bool isWinner = activeIds.count(rule.id) != 0;
                if (rule.packName.empty()) {
                    if (!ownedOpen) {
                        continue;  // header drawn above, rows suppressed
                    }
                    beginRow(isWinner);
                    DrawEditableRule(rule, published.snapshot, a_playerOutfitNames,
                                     published.advancedInvalid, isWinner);
                    if (!g_scrollToRuleId.empty() && rule.id == g_scrollToRuleId) {
                        FUCK::SetScrollHereY(0.5f);
                        g_scrollToRuleId.clear();
                    }
                } else {
                    emitTailZone();  // the save-owned run just ended
                    if (!packHeaderDone) {
                        packHeaderDone = true;
                        beginRow(false);
                        packsOpen = FUCK::CollapsingHeader(
                            fmt::format(fmt::runtime("$MFR_Rule_Library"_T), packCount).c_str());
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip(
                                "$MFR_Rule_LibraryTip"_T);
                        }
                    }
                    if (!packsOpen) {
                        continue;  // header drawn, rows suppressed
                    }
                    beginRow(isWinner);
                    DrawPackRule(rule, published.snapshot, published.advancedInvalid);
                }
            }
            emitTailZone();  // no pack rules at all, so the boundary is the end
            FUCK::EndTable();
        }
        FUCK::PopStyleVar();  // CellPadding, pushed above BeginTable
        // A rule deleted before its scroll landed would otherwise leave the
        // request pending forever, stealing the scroll off the next new rule.
        g_scrollToRuleId.clear();
        FUCK::EndChild();
        // The list's outline in the theme's shape, after EndChild, as that's when its rect is the last item
        FUCK::DrawThemedRect(FUCK::GetItemRectMin(), FUCK::GetItemRectMax(), OS::ui::StyleColor(ImGuiCol_Border),
                             OS::ui::FrameRounding(), std::max(1.0f, FUCK::GetResolutionScale()));
        FUCK::EndChild();  // rules_page

        s_footer.Pin();
        FUCK::Separator();
        OS::EditorUI::DrawHideOutfitButton();
        s_footer.Fit();
    }
}  // namespace OS::RulesUI
