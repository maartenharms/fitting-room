#include "BodyStudioUI.h"

#include "BodyPresetStore.h"
#include "BodySlideCatalog.h"
#include "BodyStudioDraft.h"
#include "BodyStudioLayout.h"
#include "BodyWeight.h"
#include "DefaultBody.h"
#include "BuildChannel.h"
#include "Settings.h"
#include "FuckCompat.h"
#include "BodyMeshPath.h"
#include "BodyCardScene.h"   // one preset -> the scene that photographs it
#include "PreviewCardUI.h"   // the same card the appearance pane draws
#include "FUCK/IconsFontAwesome6.h"
#include "Tutorial.h"  // action steps and the anchors they ring
#include "UndoRedoKeys.h"  // Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y, shared with every other page
#include "EditorUI.h"  // FocusRightPaneOnGamepad: picking a preset opens the pane

#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace OS::BodyStudioUI {
    namespace {
        enum class SourceFilter : std::uint8_t { kAll, kInstalled, kCustom };
        enum class Endpoint : std::uint8_t { kBoth, kSmall, kBig };

        struct State {
            SourceFilter filter{ SourceFilter::kAll };
            Endpoint endpoint{ Endpoint::kBoth };
            std::string search;
            std::string sliderSearch;
            std::optional<BodyPreset> edit;
            std::optional<BodyPreset> emptySource;
            BodyPreset saved;
            bool sourceCustom{ false };
            bool emptyDraft{ false };
            bool narrowEditor{ false };
            std::vector<BodyPreset> undo;
            std::vector<BodyPreset> redo;
            std::string status;  // what the last action did, for the status line's tooltip
            std::string pendingDeleteId;
            std::vector<std::string> allowedNames;

            std::string builtMesh;    // the body mesh the subject is wearing
            std::string builtLogged;
        } g;

        constexpr std::size_t kUndoLimit = 64;
        // Read when drawn, as the translations aren't loaded when statics are built
        [[nodiscard]] std::vector<std::string> SourceFilterLabels() {
            return { "$MFR_Body_FilterAll"_T, "$MFR_BodyInstalled"_T, "$MFR_BodyCustom"_T };
        }
        inline const std::vector<std::string> kBlankSourceFilterLabels(3);
        [[nodiscard]] std::vector<std::string> EndpointLabels() {
            return { "$MFR_Body_EndBoth"_T, "$MFR_Body_EndSmall"_T, "$MFR_Body_EndBig"_T };
        }
        inline const std::vector<std::string> kBlankEndpointLabels(3);

        // A sex or body family as the player reads it. The names in BodyPreset stay English for the files and the log
        [[nodiscard]] const char* SexLabel(BodySex a_sex) {
            switch (a_sex) {
                case BodySex::kFemale:  return "$MFR_Body_Female"_T;
                case BodySex::kMale:    return "$MFR_Body_Male"_T;
                case BodySex::kUnknown: break;
            }
            return "$MFR_Body_Unknown"_T;
        }
        [[nodiscard]] const char* FamilyLabel(BodyFamily a_family) {
            switch (a_family) {
                case BodyFamily::kGenericV1: return "$MFR_Body_FamilyOther"_T;
                case BodyFamily::kUnknown:   return "$MFR_Body_Unknown"_T;
                default:                     return BodyFamilyName(a_family);  // 3BA, UBE, HIMBO and CBBE are names
            }
        }

        [[nodiscard]] std::string Lower(std::string_view a_value) {
            std::string out(a_value);
            std::ranges::transform(out, out.begin(), [](unsigned char a_char) {
                return static_cast<char>(std::tolower(a_char));
            });
            return out;
        }

        [[nodiscard]] bool Matches(std::string_view a_name) {
            return g.search.empty() || Lower(a_name).find(Lower(g.search)) != std::string::npos;
        }

        [[nodiscard]] bool Dirty() {
            return g.edit && *g.edit != g.saved;
        }

        void Remember(const BodyPreset& a_before) {
            if (!g.undo.empty() && g.undo.back() == a_before) return;
            g.undo.push_back(a_before);
            if (g.undo.size() > kUndoLimit) g.undo.erase(g.undo.begin());
            g.redo.clear();
        }

        void Preview(RE::Actor* a_actor, BodyStudioProof::ORefitPolicy a_policy) {
            if (!g.edit || !a_actor) return;
            BodyStudioProof::QueueCustomPreset(a_actor, *g.edit, a_policy);
        }

        void RestoreSaved(RE::Actor* a_actor, BodyStudioProof::ORefitPolicy a_policy) {
            if (!a_actor || !g.edit) return;
            if (g.emptyDraft) {
                Preview(a_actor, a_policy);
            } else if (g.sourceCustom && BodyPresetApplicable(g.saved)) {
                BodyStudioProof::QueueCustomPreset(a_actor, g.saved, a_policy);
            } else if (!g.edit->sourcePreset.empty()) {
                BodyStudioProof::QueueInstalled(a_actor, g.edit->sourcePreset, a_policy);
            }
        }

        void RestoreEmptySource(RE::Actor* a_actor,
                                BodyStudioProof::ORefitPolicy a_policy) {
            if (!a_actor || !g.emptySource) return;
            if (!g.emptySource->id.empty()) {
                BodyStudioProof::QueueCustomPreset(a_actor, *g.emptySource, a_policy);
            } else if (!g.emptySource->sourcePreset.empty()) {
                BodyStudioProof::QueueInstalled(a_actor, g.emptySource->sourcePreset,
                                                a_policy);
            }
        }

        void OpenInstalled(const BodyCatalogPreset& a_item, RE::Actor* a_actor,
                           BodyStudioProof::ORefitPolicy a_policy, bool a_narrow) {
            if (!a_item.authorable) {
                g.status = FUCK::Translate(a_item.diagnostic.c_str());
                return;
            }
            g.edit = a_item.seed;
            g.edit->id.clear();
            g.edit->name += " ";
            g.edit->name += "$MFR_Body_CustomSuffix"_T;
            g.saved = *g.edit;
            g.sourceCustom = false;
            g.emptyDraft = false;
            g.emptySource.reset();
            g.undo.clear();
            g.redo.clear();
            g.narrowEditor = a_narrow;
            g.status = "$MFR_Body_StInstalled"_T;
            BodyStudioProof::QueueInstalled(a_actor, a_item.seed.sourcePreset, a_policy);
        }

        void OpenCustom(const BodyPreset& a_preset, RE::Actor* a_actor,
                        BodyStudioProof::ORefitPolicy a_policy, bool a_narrow) {
            g.edit = a_preset;
            g.saved = a_preset;
            g.sourceCustom = true;
            g.emptyDraft = false;
            g.emptySource.reset();
            g.undo.clear();
            g.redo.clear();
            g.narrowEditor = a_narrow;
            g.status = "$MFR_Body_StCustom"_T;
            Preview(a_actor, a_policy);
        }

        void OpenEmpty(const BodyPreset& a_source, RE::Actor* a_actor,
                       BodyStudioProof::ORefitPolicy a_policy, bool a_narrow) {
            auto draft = MakeEmptyBodyDraft(a_source);
            if (!draft) {
                g.status = "$MFR_Body_StNoEmpty"_T;
                return;
            }
            g.edit = std::move(*draft);
            g.saved = *g.edit;
            g.sourceCustom = false;
            g.emptyDraft = true;
            g.emptySource = a_source;
            g.undo.clear();
            g.redo.clear();
            g.narrowEditor = a_narrow;
            g.status = "$MFR_Body_StEmpty"_T;
            Preview(a_actor, a_policy);
        }

        [[nodiscard]] const BodyPreset* ResolveEmptySource(
            bool a_actorFemale, const BodySlideCatalogSnapshot& a_catalog,
            const std::vector<BodyPreset>& a_custom,
            std::string_view a_currentInstalledPreset,
            std::string_view a_currentCustomPresetId) {
            const auto usable = [a_actorFemale](const BodyPreset& a_preset) {
                return BodySexCompatible(a_preset.sex, a_actorFemale) &&
                       CanMakeEmptyBodyDraft(a_preset);
            };
            if (g.emptyDraft && g.emptySource && usable(*g.emptySource)) {
                return &*g.emptySource;
            }
            if (g.edit && usable(*g.edit)) {
                return &*g.edit;
            }
            if (!a_currentCustomPresetId.empty()) {
                const auto custom = std::ranges::find_if(
                    a_custom, [&](const BodyPreset& a_preset) {
                        return a_preset.id == a_currentCustomPresetId;
                    });
                if (custom != a_custom.end() && usable(*custom)) return &*custom;
            }
            if (!a_currentInstalledPreset.empty()) {
                if (const auto* installed = a_catalog.Find(a_currentInstalledPreset);
                    installed && installed->authorable && usable(installed->seed)) {
                    return &installed->seed;
                }
            }
            return nullptr;
        }

        template <typename E>
        void DrawEnumStepper(const char* a_label, E* a_value,
                             const std::vector<std::string>& a_labels,
                             const std::vector<std::string>& a_blanks,
                             const char* a_tooltip) {
            (void)FUCK::EnumStepper(a_label, a_value, a_blanks, false);
            const int current = std::clamp(static_cast<int>(*a_value), 0,
                                           static_cast<int>(a_labels.size()) - 1);
            const char* text = a_labels[static_cast<std::size_t>(current)].c_str();
            const bool hovered = FUCK::IsItemHovered();
            const ImVec2 min = FUCK::GetItemRectMin();
            const ImVec2 max = FUCK::GetItemRectMax();
            const ImVec2 size = FUCK::CalcTextSize(text);
            OS::ui::TextAt(ImVec2(std::floor(min.x + (max.x - min.x - size.x) * 0.5f),
                                  std::floor(min.y + (max.y - min.y - size.y) * 0.5f)),
                           OS::ui::Col(ImGuiCol_Text), text);
            if (hovered && a_tooltip) FUCK::SetTooltip(a_tooltip);
        }

        void DrawSourceFilter() {
            DrawEnumStepper("$MFR_ColSource"_T, &g.filter, SourceFilterLabels(), kBlankSourceFilterLabels,
                            "$MFR_Body_FilterTip"_T);
        }

        void CaptureBuiltBody(RE::Actor* a_actor) {
            g.builtMesh = BuiltBodyMeshKey(a_actor);
        }

        [[nodiscard]] BuiltBody ResolveBuiltBody(
            const BodySlideCatalogSnapshot& a_catalog) {
            BuiltBody out;
            out.meshKey = g.builtMesh;
            out.family = a_catalog.FamilyForMesh(g.builtMesh);
            out.sourceSet = std::string{ a_catalog.SetForMesh(g.builtMesh) };
            return out;
        }

        struct FitFilter {
            BuiltBody   built;
            bool        active{ false };
            std::size_t hidden{ 0 };
        };

        [[nodiscard]] FitFilter ResolveFitFilter(
            const BodySlideCatalogSnapshot& a_catalog,
            const std::vector<BodyPreset>&  a_custom) {
            FitFilter out;
            if (!Settings::GetSingleton().bodyFitFilter) {
                return out;
            } else {
            out.built = ResolveBuiltBody(a_catalog);
            if (!out.built.Known()) {
                return out;
            }
            std::size_t kept = 0;
            for (const auto& preset : a_custom) {
                if (BodyFitCompatible(preset, a_catalog.MeshForSet(preset.sourceSet),
                                      out.built)) {
                    ++kept;
                } else {
                    ++out.hidden;
                }
            }
            for (const auto& item : a_catalog.presets) {
                if (BodyFitCompatible(item.seed, item.outputMesh, out.built)) {
                    ++kept;
                } else {
                    ++out.hidden;
                }
            }
            if (kept == 0 || out.hidden == 0) {
                out.hidden = 0;
                return out;
            }
            out.active = true;
            return out;
            }
        }

        void LogFitFilter(const FitFilter& a_fit) {
            const auto line = OS::ui::FormatF(
                "Bodies: body mesh '%s', family %s; filter %s, %zu hidden",
                g.builtMesh.empty() ? "(unknown)" : g.builtMesh.c_str(),
                BodyFamilyName(a_fit.built.family), a_fit.active ? "ON" : "off",
                a_fit.hidden);
            if (line == g.builtLogged) {
                return;
            }
            g.builtLogged = line;
            spdlog::info("{}", line);
        }

        [[nodiscard]] OS::PreviewCardUI::PreviewCardResult DrawLibraryCard(
            const BodyCardScene::Context& a_ctx, const std::string& a_name,
            const std::vector<BodySliderValue>& a_sliders, const std::string& a_setName,
            float a_side, bool a_selected, std::size_t a_order) {
            const auto scene = BodyCardScene::Build(a_ctx, a_name, a_sliders, a_setName);
            OS::PreviewCardUI::PreviewCardDesc d;
            d.pushId = static_cast<std::uint32_t>(
                (PreviewGrid::Fnv1a64(a_name) ^
                 (static_cast<std::uint64_t>(a_order) * 0x9E3779B97F4A7C15ull)) &
                0xFFFFFFFFull);
            d.side      = a_side;
            d.name      = &a_name;
            d.nameCol   = OS::ui::Col(ImGuiCol_Text);
            d.selected  = a_selected;
            d.orderHint = static_cast<std::uint32_t>(a_order);
            d.scene     = scene.ok ? &scene.id : nullptr;
            const auto r = OS::PreviewCardUI::DrawPreviewCard(d);
            if (r.hovered && scene.noCardKey) {
                // The cross says what it means here rather than only in a log.
                char reason[512]{};
                std::snprintf(reason, sizeof reason, FUCK::Translate(scene.noCardKey),
                              a_setName.empty() ? "?" : a_setName.c_str());
                OS::ui::SetTooltipF("%s\n%s", a_name.c_str(), reason);
            }
            return r;
        }

        void DrawLibrary(RE::Actor* a_actor, bool a_actorFemale,
                         BodyStudioProof::ORefitPolicy a_policy,
                         const BodySlideCatalogSnapshot& a_catalog,
                         const std::vector<BodyPreset>& a_custom, bool a_narrow,
                         std::string_view a_currentInstalledPreset,
                         std::string_view a_currentCustomPresetId) {
            FUCK::TextDisabled("%s", "$MFR_Body_LibraryTitle"_T);

            FUCK::SetNextItemWidth(-1.0f);
            FUCK::FilterBox("##body_search", &g.search);
            if (FUCK::IsItemHovered() && g.search.empty()) {
                FUCK::SetTooltip("$MFR_Body_SearchPresets"_T);
            }
            DrawSourceFilter();

            const bool useCards = Settings::GetSingleton().previewGrid && !a_narrow;
            const float cardSide =
                OS::ui::FontSize() * Settings::GetSingleton().previewCardScale;
            // Once per frame: it walks the mannequin's parts and reads the
            // character's weight, and a grid callback runs per card.
            const auto bodyCtx = BodyCardScene::MakeContext(&a_catalog, a_actor);

            CaptureBuiltBody(a_actor);
            const auto fit = ResolveFitFilter(a_catalog, a_custom);
            LogFitFilter(fit);
            FUCK::Separator();

            FUCK::BeginChild("body_library_rows", ImVec2(0, 0), false);
            if (BodySlideCatalog::GetSingleton().Scanning()) {
                FUCK::TextDisabled("%s", "$MFR_Body_Scanning"_T);
            }
            if (g.filter != SourceFilter::kInstalled) {
                const auto* emptySource = ResolveEmptySource(
                    a_actorFemale, a_catalog, a_custom, a_currentInstalledPreset,
                    a_currentCustomPresetId);
                const bool emptyVisible = Matches("$MFR_Body_Empty"_T);
                std::size_t matches = 0;
                for (const auto& preset : a_custom) {
                    if (fit.active &&
                        !BodyFitCompatible(preset, a_catalog.MeshForSet(preset.sourceSet),
                                           fit.built)) {
                        continue;
                    }
                    if (Matches(preset.name)) ++matches;
                }
                if (FUCK::CollapsingHeader("$MFR_BodyCustom"_T, ImGuiTreeNodeFlags_DefaultOpen)) {
                    if (emptyVisible) {
                        FUCK::PushID("empty_body_draft");
                        FUCK::BeginDisabled(!emptySource);
                        if (FUCK::Selectable("$MFR_Body_Empty"_T, g.emptyDraft) && emptySource) {
                            OS::Tutorial::NotifyAction(
                                OS::Tutorial::Action::kPickedBodyPreset);
                            OpenEmpty(*emptySource, a_actor, a_policy, a_narrow);
                        }
                        FUCK::EndDisabled();
                        if (FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                            if (emptySource) {
                                OS::ui::SetTooltipF("$MFR_Body_EmptyTip"_T, SexLabel(emptySource->sex),
                                                    FamilyLabel(emptySource->family));
                            } else {
                                FUCK::SetTooltip("$MFR_Body_EmptyNoSourceTip"_T);
                            }
                        }
                        FUCK::PopID();
                    }
                    if (matches == 0 && !emptyVisible) {
                        FUCK::TextDisabled("%s", g.search.empty() ? "$MFR_Body_NoCustom"_T : "$MFR_Body_NoCustomMatch"_T);
                    }
                    std::vector<const BodyPreset*> customShown;
                    if (useCards) {
                        for (const auto& preset : a_custom) {
                            if (fit.active &&
                                !BodyFitCompatible(
                                    preset, a_catalog.MeshForSet(preset.sourceSet),
                                    fit.built)) {
                                continue;
                            }
                            if (!Matches(preset.name)) continue;
                            if (!BodySexCompatible(preset.sex, a_actorFemale)) continue;
                            customShown.push_back(&preset);
                        }
                        OS::PreviewCardUI::DrawCardGrid(
                            customShown.size(), cardSide, [&](std::size_t a_i, float a_side) {
                                const auto& preset = *customShown[a_i];
                                const auto  r      = DrawLibraryCard(
                                    bodyCtx, preset.name, preset.sliders,
                                    preset.sourceSet, a_side,
                                    g.edit && g.edit->id == preset.id, a_i);
                                if (r.clicked) {
                                    OpenCustom(preset, a_actor, a_policy, a_narrow);
                                    OS::Tutorial::NotifyAction(
                                        OS::Tutorial::Action::kPickedBodyPreset);
                                }
                            });
                    }
                    for (const auto& preset : a_custom) {
                        if (useCards) break;
                        if (fit.active &&
                            !BodyFitCompatible(preset, a_catalog.MeshForSet(preset.sourceSet),
                                               fit.built)) {
                            continue;
                        }
                        if (!Matches(preset.name)) continue;
                        FUCK::PushID(preset.id.c_str());
                        const bool compatible = BodySexCompatible(preset.sex, a_actorFemale);
                        FUCK::BeginDisabled(!compatible);
                        if (FUCK::Selectable(preset.name.c_str(),
                                             g.edit && g.edit->id == preset.id)) {
                            OpenCustom(preset, a_actor, a_policy, a_narrow);
                            // A pad has no way back to the pane this just
                            // filled, so send it there.
                            OS::EditorUI::FocusRightPaneOnGamepad();
                            // The page is empty until this happens, which is
                            // what its first tutorial step asks for.
                            OS::Tutorial::NotifyAction(
                                OS::Tutorial::Action::kPickedBodyPreset);
                        }
                        FUCK::EndDisabled();
                        if (FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                            OS::ui::SetTooltipF("$MFR_Body_PresetTip"_T, SexLabel(preset.sex),
                                                FamilyLabel(preset.family), preset.sourcePreset.c_str());
                        }
                        FUCK::PopID();
                    }
                }
            }
            if (g.filter != SourceFilter::kCustom) {
                const auto passesFilters = [&](const BodyCatalogPreset& a_item) {
                    return (!fit.active ||
                            BodyFitCompatible(a_item.seed, a_item.outputMesh,
                                              fit.built)) &&
                           Matches(a_item.seed.name);
                };
                const auto usable = [&](const BodyCatalogPreset& a_item) {
                    return a_item.authorable &&
                           BodySexCompatible(a_item.seed.sex, a_actorFemale);
                };
                std::size_t matches = 0;
                for (const auto& item : a_catalog.presets) {
                    if (!passesFilters(item)) continue;
                    if (useCards && !usable(item)) continue;
                    ++matches;
                }
                if (FUCK::CollapsingHeader("$MFR_BodyInstalled"_T, ImGuiTreeNodeFlags_DefaultOpen)) {
                    if (matches == 0) {
                        FUCK::TextDisabled("%s", g.search.empty() ? "$MFR_Body_NoInstalled"_T : "$MFR_Body_NoInstalledMatch"_T);
                    }
                    std::vector<const BodyCatalogPreset*> installedShown;
                    if (useCards) {
                        for (const auto& item : a_catalog.presets) {
                            if (!passesFilters(item) || !usable(item)) continue;
                            installedShown.push_back(&item);
                        }
                        OS::PreviewCardUI::DrawCardGrid(
                            installedShown.size(), cardSide, [&](std::size_t a_i, float a_side) {
                                const auto& item     = *installedShown[a_i];
                                const bool  selected = g.edit && !g.sourceCustom &&
                                                      !g.emptyDraft &&
                                                      g.edit->sourcePreset ==
                                                          item.seed.sourcePreset;
                                const auto r = DrawLibraryCard(
                                    bodyCtx, item.seed.name, item.seed.sliders,
                                    item.seed.sourceSet, a_side, selected, a_i);
                                if (r.clicked) {
                                    OS::Tutorial::NotifyAction(
                                        OS::Tutorial::Action::kPickedBodyPreset);
                                    OpenInstalled(item, a_actor, a_policy, a_narrow);
                                }
                            });
                    }
                    for (const auto& item : a_catalog.presets) {
                        if (useCards) break;
                        if (!passesFilters(item)) continue;
                        FUCK::PushID(item.seed.name.c_str());
                        const bool compatible = usable(item);
                        FUCK::BeginDisabled(!compatible);
                        const bool selected = g.edit && !g.sourceCustom && !g.emptyDraft &&
                                              g.edit->sourcePreset == item.seed.sourcePreset;
                        if (FUCK::Selectable(item.seed.name.c_str(), selected)) {
                            OS::Tutorial::NotifyAction(
                                OS::Tutorial::Action::kPickedBodyPreset);
                            OpenInstalled(item, a_actor, a_policy, a_narrow);
                        }
                        FUCK::EndDisabled();
                        if (FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                            OS::ui::SetTooltipF("%s\n%s / %s\n%s",
                                                item.seed.sourceSet.c_str(),
                                                SexLabel(item.seed.sex),
                                                FamilyLabel(item.seed.family),
                                                compatible ? "$MFR_Body_Customize"_T
                                                           : FUCK::Translate(item.diagnostic.c_str()));
                        }
                        FUCK::PopID();
                    }
                }
            }
            FUCK::EndChild();
        }

        // Same quiet, centred empty state as Outfit mode: two short disabled
        // lines, no heading and no explanatory wall of text.
        void DrawEmptyEditorPrompt() {
            const std::array<const char*, 2> lines{
                "$MFR_Body_PickPrompt1"_T,
                "$MFR_Body_PickPrompt2"_T
            };
            const float availableWidth = FUCK::GetContentRegionAvail().x;
            const float availableHeight = FUCK::GetContentRegionAvail().y;
            const float lineHeight = OS::ui::FontSize() + OS::ui::ItemSpacing().y;
            const float gap = OS::ui::WindowPadding().y;
            const float blockHeight = lineHeight * static_cast<float>(lines.size()) + gap;
            const float baseX = FUCK::GetCursorPos().x;
            if (availableHeight > blockHeight) {
                FUCK::SetCursorPosY(FUCK::GetCursorPos().y +
                                    (availableHeight - blockHeight) * 0.5f);
            }
            for (std::size_t index = 0; index < lines.size(); ++index) {
                const float textWidth = FUCK::CalcTextSize(lines[index]).x;
                FUCK::SetCursorPosX(
                    baseX + std::max(0.0f, (availableWidth - textWidth) * 0.5f));
                FUCK::TextDisabled("%s", lines[index]);
                if (index + 1 < lines.size()) FUCK::Dummy(ImVec2(0.0f, gap));
            }
        }

        void DrawEndpointMode() {
            DrawEnumStepper("$MFR_Body_EditValues"_T, &g.endpoint, EndpointLabels(), kBlankEndpointLabels,
                            "$MFR_Body_EditValuesTip"_T);
        }

        void DrawWeight(RE::Actor* a_actor, BodyStudioProof::ORefitPolicy a_policy) {
            if (!a_actor) {
                return;
            }
            const bool  canEdit = OS::BodyWeight::CanEdit(a_actor);
            const float actual  = OS::BodyWeight::Of(a_actor);

            static std::uint32_t s_owner{ 0 };
            static float         s_edit{ 0.0f };
            static bool          s_editing{ false };
            static float         s_appliedTo{ 0.0f };

            if (const std::uint32_t owner = a_actor->GetFormID(); s_owner != owner) {
                s_owner   = owner;
                s_editing = false;
            }
            if (!s_editing) {
                s_edit = actual;
            }

            if (!canEdit) {
                FUCK::BeginDisabled();
            }
            FUCK::SetNextItemWidth(-1.0f);
            FUCK::SliderFloat("##bs_weight", &s_edit, 0.0f, 100.0f, "$MFR_BodyWeight"_T);
            const bool active  = FUCK::IsItemActive();
            const bool hovered = FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
            if (!canEdit) {
                FUCK::EndDisabled();
            }
            if (hovered && !canEdit) {
                FUCK::SetTooltip("$MFR_BodyWeightShared"_T);
            }

            const auto push = [&](float a_value) {
                OS::BodyWeight::Set(a_actor, a_value);
                Preview(a_actor, a_policy);
            };
            if (active) {
                if (!s_editing) {
                    s_editing   = true;
                    s_appliedTo = actual;
                }
                if (canEdit && std::lround(s_edit) != std::lround(s_appliedTo)) {
                    s_appliedTo = s_edit;
                    push(s_edit);
                }
            } else if (s_editing && !FUCK::IsAnyItemActive()) {
                s_editing = false;
                if (s_edit != actual) {
                    push(s_edit);
                }
            }
        }

        void DrawEditor(RE::Actor* a_actor, BodyStudioProof::ORefitPolicy a_policy,
                        float a_minimum, float a_maximum, bool a_narrow) {
            if (!g.edit) {
                DrawEmptyEditorPrompt();
                return;
            }
            auto& edit = *g.edit;
            if (a_narrow && OS::ui::Button("$MFR_Body_Back"_T).clicked) {
                if (g.emptyDraft) {
                    RestoreEmptySource(a_actor, a_policy);
                } else if (Dirty()) {
                    RestoreSaved(a_actor, a_policy);
                }
                g.narrowEditor = false;
                return;
            }
            if (a_narrow) FUCK::Separator();

            FUCK::TextDisabled("%s", g.sourceCustom ? "$MFR_Body_EditorTitle"_T : "$MFR_Body_EditorTitleNew"_T);
            FUCK::SetNextItemWidth(-1.0f);
            const BodyPreset beforeName = edit;
            const bool bodyNameEdited = FUCK::InputText("##body_preset_name", &edit.name);
            if (bodyNameEdited) Remember(beforeName);
            FUCK::TextDisabled("$MFR_Body_EditorFacts"_T, SexLabel(edit.sex), FamilyLabel(edit.family),
                               edit.sourcePreset.c_str());
            FUCK::Separator();

            DrawEndpointMode();
            DrawWeight(a_actor, a_policy);

            FUCK::SetNextItemWidth(-1.0f);
            FUCK::FilterBox("##body_slider_search", &g.sliderSearch);
            if (FUCK::IsItemHovered() && g.sliderSearch.empty()) {
                FUCK::SetTooltip("$MFR_Body_SearchSliders"_T);
            }

            std::vector<std::string> categories;
            for (const auto& slider : edit.sliders) {
                if (std::ranges::find(categories, slider.category) == categories.end()) {
                    categories.push_back(slider.category);
                }
            }
            FUCK::BeginChild("body_slider_rows", ImVec2(0, 0), false);
            for (const auto& category : categories) {
                bool categoryMatches = false;
                for (const auto& slider : edit.sliders) {
                    if (slider.category == category &&
                        (g.sliderSearch.empty() ||
                         Lower(slider.displayName).find(Lower(g.sliderSearch)) !=
                             std::string::npos ||
                         Lower(slider.name).find(Lower(g.sliderSearch)) !=
                             std::string::npos)) {
                        categoryMatches = true;
                        break;
                    }
                }
                if (!categoryMatches ||
                    !FUCK::CollapsingHeader(category == "Other" ? "$MFR_Body_FamilyOther"_T : category.c_str(),
                                            ImGuiTreeNodeFlags_DefaultOpen)) {
                    continue;
                }
                if (!FUCK::BeginTable(("slider_table_" + category).c_str(), 3,
                                      FUCK::TableFlags::kRowBg |
                                          FUCK::TableFlags::kBordersInnerH |
                                          FUCK::TableFlags::kSizingStretchProp)) {
                    continue;
                }
                FUCK::TableSetupColumn("##name", FUCK::TableColumnFlags::kWidthStretch, 0.42f);
                FUCK::TableSetupColumn("##value", FUCK::TableColumnFlags::kWidthStretch, 0.50f);
                FUCK::TableSetupColumn("##reset", FUCK::TableColumnFlags::kWidthFixed,
                                       OS::ui::FontSize() * 2.0f);
                for (auto& slider : edit.sliders) {
                    if (slider.category != category ||
                        (!g.sliderSearch.empty() &&
                         Lower(slider.displayName).find(Lower(g.sliderSearch)) ==
                             std::string::npos &&
                         Lower(slider.name).find(Lower(g.sliderSearch)) ==
                             std::string::npos)) {
                        continue;
                    }
                    FUCK::PushID(slider.name.c_str());
                    FUCK::TableNextRow();
                    FUCK::TableNextColumn();
                    FUCK::AlignTextToFramePadding();
                    FUCK::TextUnformatted(slider.displayName.c_str());
                    if (FUCK::IsItemHovered()) {
                        OS::ui::SetTooltipF("$MFR_Body_SliderTip"_T,
                                            slider.name.c_str(), slider.smallValue,
                                            slider.bigValue);
                    }
                    FUCK::TableNextColumn();
                    FUCK::SetNextItemWidth(-1.0f);
                    const BodyPreset before = edit;
                    float value = g.endpoint == Endpoint::kSmall ? slider.smallValue
                                : g.endpoint == Endpoint::kBig ? slider.bigValue
                                : slider.smallValue +
                                      (slider.bigValue - slider.smallValue) * 0.5f;
                    if (FUCK::SliderFloat("##value", &value, a_minimum, a_maximum, "%.1f")) {
                        Remember(before);
                        if (g.endpoint != Endpoint::kBig) slider.smallValue = value;
                        if (g.endpoint != Endpoint::kSmall) slider.bigValue = value;
                        Preview(a_actor, a_policy);
                    }
                    FUCK::TableNextColumn();
                    const auto resetSlider =
                        OS::ui::Button(ICON_FA_XMARK);
                    if (resetSlider.clicked) {
                        Remember(edit);
                        if (g.endpoint != Endpoint::kBig) slider.smallValue = 0.0f;
                        if (g.endpoint != Endpoint::kSmall) slider.bigValue = 0.0f;
                        Preview(a_actor, a_policy);
                    }
                    if (resetSlider.hovered) {
                        FUCK::SetTooltip("$MFR_Body_ResetSlider"_T);
                    }
                    FUCK::PopID();
                }
                FUCK::EndTable();
            }
            FUCK::EndChild();
        }

        void Undo(RE::Actor* a_actor, BodyStudioProof::ORefitPolicy a_policy) {
            if (g.undo.empty() || !g.edit) {
                return;
            }
            g.redo.push_back(*g.edit);
            *g.edit = g.undo.back();
            g.undo.pop_back();
            Preview(a_actor, a_policy);
        }

        void Redo(RE::Actor* a_actor, BodyStudioProof::ORefitPolicy a_policy) {
            if (g.redo.empty() || !g.edit) {
                return;
            }
            g.undo.push_back(*g.edit);
            *g.edit = g.redo.back();
            g.redo.pop_back();
            Preview(a_actor, a_policy);
        }

        void DrawTransactionBar(RE::Actor* a_actor, BodyStudioProof::ORefitPolicy a_policy,
                                bool a_narrow) {
            FUCK::Separator();
            const float footerLeft = FUCK::GetCursorPos().x;
            const float footerWidth = FUCK::GetContentRegionAvail().x;
            OS::EditorUI::DrawHideOutfitButton();
            FUCK::SameLine();
            const bool dirty = Dirty();
            const bool undoDisabled = g.undo.empty();
            FUCK::BeginDisabled(undoDisabled);
            const auto undoBtn = OS::ui::Button(
                ICON_FA_ARROW_ROTATE_LEFT, undoDisabled);
            FUCK::EndDisabled();
            if (undoBtn.clicked) {
                Undo(a_actor, a_policy);
            }
            if (undoBtn.hovered) {
                FUCK::SetTooltip("$MFR_Body_Undo"_T);
            }
            FUCK::SameLine();
            const bool redoDisabled = g.redo.empty();
            FUCK::BeginDisabled(redoDisabled);
            const auto redoBtn = OS::ui::Button(
                ICON_FA_ARROW_ROTATE_RIGHT, redoDisabled);
            FUCK::EndDisabled();
            if (redoBtn.clicked) {
                Redo(a_actor, a_policy);
            }
            if (redoBtn.hovered) {
                FUCK::SetTooltip("$MFR_Body_Redo"_T);
            }
            FUCK::SameLine();
            FUCK::BeginDisabled(!dirty);
            const auto discardBtn = OS::ui::Button("$MFR_Shape_Discard"_T, !dirty);
            FUCK::EndDisabled();
            if (discardBtn.clicked) {
                g.edit = g.saved;
                g.undo.clear();
                g.redo.clear();
                RestoreSaved(a_actor, a_policy);
                g.status = "$MFR_Body_StDiscarded"_T;
            }
            FUCK::SameLine();
            const bool commitDisabled = !g.edit || g.edit->name.empty();
            FUCK::BeginDisabled(commitDisabled);
            const auto commitBtn = OS::ui::Button(
                g.sourceCustom ? "$MFR_Body_SaveChanges"_T : "$MFR_Body_CreateCustom"_T, commitDisabled);
            FUCK::EndDisabled();
            if (commitBtn.clicked && g.edit) {
                std::string error;
                if (BodyPresetStore::GetSingleton().Save(*g.edit, error)) {
                    g.saved = *g.edit;
                    g.sourceCustom = true;
                    g.emptyDraft = false;
                    g.emptySource.reset();
                    g.status = "$MFR_Body_StSaved"_T;
                } else {
                    g.status = OS::ui::FormatF("$MFR_Body_StSaveFailed"_T, error.c_str());
                }
            }
            FUCK::SameLine();
            if (OS::ui::Button("$MFR_Body_ExportXml"_T).clicked) {
                std::string error;
                if (BodyPresetStore::GetSingleton().ExportBodySlideXml(
                        BuildChannel::BodySlideExportPath(), error)) {
                    g.status = OS::ui::FormatF("$MFR_Body_StExported"_T, BuildChannel::BodySlideExportPath().string().c_str());
                } else {
                    g.status = OS::ui::FormatF("$MFR_Body_StExportFailed"_T, error.c_str());
                }
            }
            if (g.edit && g.sourceCustom) {
                FUCK::SameLine();
                if (OS::ui::Button(ICON_FA_TRASH).clicked) {
                    g.pendingDeleteId = g.edit->id;
                    OS::ui::OpenModal("delete_body_preset");
                }
            }

            if (a_actor) {
                const bool hasCustom = g.edit && g.sourceCustom && !g.edit->id.empty();
                const bool hasSource = g.edit && !g.edit->sourcePreset.empty();
                const auto current   = OS::DefaultBody::For(a_actor);
                const bool isDefault =
                    hasCustom ? (!current.customId.empty() && current.customId == g.edit->id)
                              : (hasSource && current.customId.empty() &&
                                 current.installed == g.edit->sourcePreset);
                const bool canSet = !dirty && (hasCustom || hasSource);

                FUCK::SameLine();
                const bool defaultDisabled = !isDefault && !canSet;
                FUCK::BeginDisabled(defaultDisabled);
                const auto defaultBtn = OS::ui::Button(
                    (isDefault ? ICON_FA_XMARK : ICON_FA_THUMBTACK),
                    defaultDisabled);
                FUCK::EndDisabled();
                if (defaultBtn.clicked) {
                    if (isDefault) {
                        OS::DefaultBody::Clear(a_actor);
                        g.status = "$MFR_Body_StDefaultCleared"_T;
                    } else {
                        OS::DefaultBody::Set(a_actor, hasCustom ? "" : g.edit->sourcePreset,
                                             hasCustom ? g.edit->id : "");
                        g.status = "$MFR_Body_StDefaultSet"_T;
                    }
                }
                if (defaultBtn.hovered) {
                    FUCK::SetTooltip((std::string(isDefault ? "$MFR_ClearDefaultLook"_T : "$MFR_SetDefaultLook"_T) + "\n" +
                                      (isDefault ? "$MFR_Body_DefaultClearTip"_T
                                       : dirty   ? "$MFR_Body_DefaultUnsavedTip"_T
                                       : canSet  ? "$MFR_Body_DefaultSetTip"_T
                                                 : "$MFR_Body_DefaultNoneTip"_T))
                                         .c_str());
                }
            }
            if (OS::ui::BeginModal("delete_body_preset")) {
                FUCK::TextWrapped("$MFR_Body_DeleteConfirm"_T);
                OS::ui::CentreTwoButtons("$MFR_Delete"_T, "$MFR_Cancel"_T);
                if (OS::ui::Button("$MFR_Delete"_T).clicked) {
                    std::string error;
                    if (BodyPresetStore::GetSingleton().Delete(g.pendingDeleteId, error)) {
                        const auto source = g.edit ? g.edit->sourcePreset : std::string{};
                        if (a_actor && !source.empty()) {
                            BodyStudioProof::QueueInstalled(a_actor, source, a_policy);
                        }
                        g.edit.reset();
                        g.saved = {};
                        g.sourceCustom = false;
                        g.emptyDraft = false;
                        g.emptySource.reset();
                        g.status = "$MFR_Body_StDeleted"_T;
                    } else {
                        g.status = OS::ui::FormatF("$MFR_Body_StDeleteFailed"_T, error.c_str());
                    }
                    g.pendingDeleteId.clear();
                    FUCK::CloseCurrentPopup();
                }
                FUCK::SameLine();
                if (OS::ui::Button("$MFR_Cancel"_T).clicked) {
                    g.pendingDeleteId.clear();
                    FUCK::CloseCurrentPopup();
                }
                FUCK::EndPopup();
            }
            const char* status = dirty                      ? "$MFR_Unsaved"_T
                               : g.edit && g.sourceCustom ? "$MFR_Body_StatusSaved"_T
                                                          : "$MFR_Body_StatusNone"_T;
            if (!a_narrow) {
                FUCK::SameLine();
            } else {
                const float statusWidth = FUCK::CalcTextSize(status).x;
                FUCK::SetCursorPosX(footerLeft +
                                    std::max(0.0f, (footerWidth - statusWidth) * 0.5f));
            }
            FUCK::AlignTextToFramePadding();
            if (dirty) {
                FUCK::TextColored(ImVec4(0.95f, 0.64f, 0.24f, 1.0f),
                                  "%s", status);
            } else if (g.edit && g.sourceCustom) {
                FUCK::TextDisabled("%s", status);
            } else {
                FUCK::TextDisabled("%s", status);
            }
            if (FUCK::IsItemHovered() && !g.status.empty()) {
                FUCK::SetTooltip(g.status.c_str());
            }
        }
    }  // namespace

    void OnOpen(const std::vector<std::string>& a_installedPresetNames) {
        g = State{};
        g.allowedNames = a_installedPresetNames;
        BodyPresetStore::GetSingleton().Load();
        BodySlideCatalog::GetSingleton().RequestScan(a_installedPresetNames);
    }

    void OnPresetListChanged(const std::vector<std::string>& a_installedPresetNames) {
        g.allowedNames = a_installedPresetNames;
        BodySlideCatalog::GetSingleton().RequestScan(a_installedPresetNames);
        g.edit.reset();
        g.emptySource.reset();
        g.saved = {};
        g.emptyDraft = false;
        g.undo.clear();
        g.redo.clear();
        g.narrowEditor = false;
    }

    bool HasUnsavedChanges() { return Dirty(); }

    void OnClose(RE::Actor* a_actor) {
        if (a_actor && g.emptyDraft) {
            RestoreEmptySource(a_actor, {});
        } else if (a_actor && g.edit && Dirty()) {
            RestoreSaved(a_actor, {});
        }
        auto allowedNames = std::move(g.allowedNames);
        g = State{};
        g.allowedNames = std::move(allowedNames);
    }

    void Draw(RE::Actor* a_actor, bool a_actorFemale,
              BodyStudioProof::ORefitPolicy a_policy,
              std::string_view a_currentInstalledPreset,
              std::string_view a_currentCustomPresetId) {
        const auto catalog = BodySlideCatalog::GetSingleton().Snapshot();
        const auto custom = BodyPresetStore::GetSingleton().Snapshot();
        const bool narrow = BodyStudioLayout::UseCompact(
            FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad,
            FUCK::GetContentRegionAvail().x, OS::ui::FontSize());
        static OS::ui::FooterFit s_footer;
        const float              footerH = s_footer.Height();
        const float bodyH = std::max(1.0f, FUCK::GetContentRegionAvail().y - footerH);

        if (narrow) {
            FUCK::BeginChild("body_workbench_compact", ImVec2(0, bodyH), true);
            if (g.narrowEditor && g.edit) {
                DrawEditor(a_actor, a_policy, catalog->sliderMinimum,
                           catalog->sliderMaximum, true);
            } else {
                DrawLibrary(a_actor, a_actorFemale, a_policy, *catalog, custom, true,
                            a_currentInstalledPreset, a_currentCustomPresetId);
            }
            FUCK::EndChild();
        } else {
            const float gap = OS::ui::ItemSpacing().x;
            const float width = FUCK::GetContentRegionAvail().x;
            const float libraryW =
                BodyStudioLayout::LibraryWidth(width, OS::ui::FontSize());
            // Same visible split as the Outfit and Dye workbenches: a bounded
            // navigation pane beside a bounded detail pane, both persistent.
            FUCK::BeginChild("body_library", ImVec2(libraryW, bodyH), true);
            DrawLibrary(a_actor, a_actorFemale, a_policy, *catalog, custom, false,
                        a_currentInstalledPreset, a_currentCustomPresetId);
            FUCK::EndChild();
            // The half the page is empty without, which is what its first
            // tutorial step asks the player to use.
            OS::Tutorial::PublishAnchor(OS::Tutorial::Anchor::kBodyLibrary,
                                        FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
            FUCK::SameLine(0.0f, gap);
            FUCK::BeginChild("body_editor", ImVec2(0, bodyH), true);
            DrawEditor(a_actor, a_policy, catalog->sliderMinimum,
                       catalog->sliderMaximum, false);
            FUCK::EndChild();
        }
        s_footer.Pin();
        DrawTransactionBar(a_actor, a_policy, narrow);
        s_footer.Fit();

        switch (OS::ui::UndoRedo::Poll()) {
            case OS::ui::UndoRedo::Action::kNone:
                break;
            case OS::ui::UndoRedo::Action::kUndo:
                Undo(a_actor, a_policy);
                break;
            case OS::ui::UndoRedo::Action::kRedo:
                Redo(a_actor, a_policy);
                break;
        }

        const auto proof = BodyStudioProof::Snapshot(a_actor);
        if (proof.message != g.status && proof.activeCustom) {
            // Keep the persistent transaction message readable; runtime detail
            // is available as a tooltip without causing the footer to jitter.
            if (FUCK::IsItemHovered()) OS::ui::SetTooltipF("%s", proof.message.c_str());
        }
    }
}  // namespace OS::BodyStudioUI
