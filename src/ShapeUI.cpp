#include "ShapeUI.h"

#include "BodyMorphCatalog.h"
#include "BodyMorphPresets.h"
#include "BodyStudioLayout.h"
#include "EditorUI.h"  // DrawHideOutfitButton: the one Hide outfit control
#include "FuckCompat.h"
#include "FUCK/IconsFontAwesome6.h"
#include "NodeTransformApi.h"
#include "ObodyApi.h"
#include "RaceMenuMorphApi.h"
#include "REAugments.h"   // GetActorSkin, the body system's own identity
#include "ShapeOverlay.h"  // and StyleCatalog::SexIdxOf, for the ARMA model index
#include "StyleCatalog.h"
#include "Tutorial.h"  // action steps and the anchors they ring
#include "UndoRedoKeys.h"  // Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y, shared with every other page

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace OS::ShapeUI {
    namespace {
        using ShapeOverlay::kSliderCount;
        using ShapeOverlay::kSliders;

        constexpr float kMorphMin = -1.0f;
        constexpr float kMorphMax = 2.0f;

        constexpr std::size_t kUndoLimit = 64;

        struct Edit {
            ShapeOverlay::Values         nodes{ ShapeOverlay::DefaultValues() };
            std::map<std::string, float> morphs;  // ordered: a saved file is stable

            friend bool operator==(const Edit&, const Edit&) = default;
        };

        struct State {
            std::uint32_t owner{ 0 };
            bool          loaded{ false };

            Edit current;
            Edit saved;  // what the character had when the page opened; Discard's target

            std::vector<Edit> undo;
            std::vector<Edit> redo;
            Edit              dragBefore;
            bool              dragOpen{ false };

            std::string   search;
            std::string   scannedFor;
            std::uint32_t scannedSkin{ 0 };
            std::uint64_t readGeneration{ 0 };

            std::string newShapeName;
            std::string pendingDeleteId;
            std::string pendingDeleteName;
            bool        requestDeletePopup{ false };  // set in the library, opened at top level
            bool        shapesLoaded{ false };
            bool        narrowLibrary{ false };  // compact layout: showing the library
            float       rowTrailingW{ 0.0f };
        } g;

        [[nodiscard]] const char* Tr(const char* a_key) { return FUCK::Translate(a_key); }

        [[nodiscard]] std::vector<std::string> WornSkinMeshes(RE::Actor* a_actor) {
            std::vector<std::string> out;
            if (!a_actor) {
                return out;
            }
            auto* const skin = REAug::GetActorSkin(a_actor);
            auto* const race = a_actor->GetRace();
            auto* const npc  = a_actor->GetActorBase();
            if (!skin || !race || !npc) {
                return out;
            }
            const int sexIdx = StyleCatalog::SexIdxOf(npc);
            RE::TESRace* const armorRace = race->armorParentRace;
            for (auto* arma : skin->armorAddons) {
                if (!arma) {
                    continue;
                }
                const bool raceValid =
                    arma->IsValidRace(race) ||
                    (armorRace && armorRace != race && arma->IsValidRace(armorRace));
                if (!raceValid) {
                    continue;
                }
                const char* path = arma->bipedModels[sexIdx].GetModel();
                if (path && *path) {
                    out.emplace_back(path);
                }
            }
            return out;
        }

        [[nodiscard]] std::vector<std::string> CatalogueNames() {
            std::vector<std::string> names;
            const auto               snap = BodyMorphCatalog::Get();
            if (!snap) {
                return names;
            }
            names.reserve(BodyMorphCatalogParse::CountSliders(snap->categories));
            for (const auto& cat : snap->categories) {
                for (const auto& slider : cat.sliders) {
                    names.push_back(slider.name);
                }
            }
            return names;
        }

        [[nodiscard]] std::vector<std::pair<std::string, float>> AsPairs(
            const std::map<std::string, float>& a_morphs) {
            return { a_morphs.begin(), a_morphs.end() };
        }

        [[nodiscard]] bool Dirty() { return g.current != g.saved; }

        void Remember(const Edit& a_before) {
            if (a_before == g.current) {
                return;
            }
            g.undo.push_back(a_before);
            if (g.undo.size() > kUndoLimit) {
                g.undo.erase(g.undo.begin());
            }
            g.redo.clear();
        }

        // ---- pushing the whole edit at the character ------------------------

        void PushNode(RE::Actor* a_actor, std::size_t a_index) {
            const auto result = NodeTransformApi::Apply(
                a_actor, ShapeOverlay::PlanFor(a_index, g.current.nodes[a_index]));
            if (!result.available) {
                return;
            }
            spdlog::debug("Shape: '{}' {} -> {:.3f} ({} written, {} cleared).",
                          a_actor && a_actor->GetName() ? a_actor->GetName() : "(unnamed)",
                          kSliders[a_index].id, g.current.nodes[a_index],
                          result.bonesWritten, result.bonesCleared);
        }

        void PushMorph(RE::Actor* a_actor, const std::string& a_name, float a_value) {
            if (a_value == 0.0f) {
                g.current.morphs.erase(a_name);
            } else {
                g.current.morphs[a_name] = a_value;
            }
            const auto result = RaceMenuMorphApi::SetShapeMorph(a_actor, a_name, a_value);
            if (!result.available) {
                return;
            }
            spdlog::debug("Shape: morph '{}' -> {:.3f} on '{}'.", a_name, a_value,
                          a_actor && a_actor->GetName() ? a_actor->GetName() : "(unnamed)");
        }

        void PushAll(RE::Actor* a_actor) {
            for (std::size_t i = 0; i < kSliderCount; ++i) {
                (void)NodeTransformApi::Apply(
                    a_actor, ShapeOverlay::PlanFor(i, g.current.nodes[i]));
            }
            std::vector<RaceMenuMorphApi::MorphValue> values;
            values.reserve(g.current.morphs.size());
            for (const auto& [name, value] : g.current.morphs) {
                values.push_back(RaceMenuMorphApi::MorphValue{ name, value });
            }
            (void)RaceMenuMorphApi::ApplyShape(a_actor, values);
        }

        // ---- loading --------------------------------------------------------

        void EnsureLoaded(RE::Actor* a_actor) {
            if (!g.shapesLoaded) {
                g.shapesLoaded = true;
                BodyMorphPresets::Reload();
            }
            const std::uint32_t owner = a_actor ? a_actor->GetFormID() : 0u;
            if (g.loaded && g.owner == owner) {
                return;
            }
            g.owner  = owner;
            g.loaded = true;
            g.current.nodes = ShapeOverlay::ReadBack(NodeTransformApi::Read(a_actor));
            g.current.morphs.clear();
            g.undo.clear();
            g.redo.clear();
            g.dragOpen = false;
            g.pendingDeleteId.clear();

            const auto preset = ObodyApi::Available()
                                    ? ObodyApi::AssignedPreset(a_actor)
                                    : std::string{};
            auto* const     skin    = REAug::GetActorSkin(a_actor);
            const auto      skinKey = skin ? skin->GetFormID() : 0u;
            const auto      worn    = WornSkinMeshes(a_actor);
            if (preset != g.scannedFor || skinKey != g.scannedSkin ||
                !BodyMorphCatalog::Get()->categoryFilesRead) {
                g.scannedFor  = preset;
                g.scannedSkin = skinKey;
                BodyMorphCatalog::RequestScan(preset, worn);
            }
            g.readGeneration = 0;
            g.saved          = g.current;
        }

        void EnsureMorphsRead(RE::Actor* a_actor) {
            const auto snap = BodyMorphCatalog::Get();
            if (!snap || snap->generation == g.readGeneration) {
                return;
            }
            g.readGeneration = snap->generation;
            g.current.morphs.clear();
            for (const auto& m : RaceMenuMorphApi::ReadShape(a_actor, snap->allNames)) {
                g.current.morphs[m.name] = m.value;
            }
            g.saved = g.current;
            g.undo.clear();
            g.redo.clear();
        }

        void WatchStore(RE::Actor* a_actor) {
            static int  s_tick     = 0;
            static bool s_reported = false;
            if (!g.loaded || !a_actor || g.current.morphs.empty()) {
                return;
            }
            if (++s_tick % 30 != 0) {
                return;
            }
            std::vector<std::string> names;
            names.reserve(g.current.morphs.size());
            for (const auto& [name, value] : g.current.morphs) {
                if (value != 0.0f) {  // a zero is removed from the store by design
                    names.push_back(name);
                }
            }
            if (names.empty()) {
                return;
            }
            std::map<std::string, float> stored;
            for (const auto& m : RaceMenuMorphApi::ReadShape(a_actor, names)) {
                stored[m.name] = m.value;
            }
            const char* lostName  = nullptr;
            float       lostPage  = 0.0f;
            float       lostStore = 0.0f;
            std::size_t lostCount = 0;
            for (const auto& name : names) {
                const float page = g.current.morphs[name];
                const auto  it   = stored.find(name);
                const float have = it == stored.end() ? 0.0f : it->second;
                if (std::abs(page - have) > 0.001f) {
                    if (!lostName) {
                        lostName  = name.c_str();
                        lostPage  = page;
                        lostStore = have;
                    }
                    ++lostCount;
                }
            }
            if (lostCount == 0) {
                s_reported = false;
                return;
            }
            if (!s_reported) {
                s_reported = true;
                spdlog::warn(
                    "Shape: RaceMenu's store lost {} of {} morph(s) on '{}' (first '{}' page {:.3f} store {:.3f}), so "
                    "the shape is pushed again",
                             lostCount, names.size(),
                             a_actor->GetName() ? a_actor->GetName() : "(unnamed)", lostName,
                             lostPage, lostStore);
            }
            PushAll(a_actor);
        }

        // ---- the saved shape library (left pane) -----------------------------

        void WearShape(RE::Actor* a_actor, const BodyMorphPresets::Shape& a_shape) {
            const Edit before = g.current;
            g.current.morphs.clear();
            for (const auto& [name, value] : a_shape.values) {
                if (value != 0.0f) {
                    g.current.morphs[name] = value;
                }
            }
            Remember(before);
            PushAll(a_actor);
            g.saved = g.current;
            spdlog::info("Shape: wore '{}' on '{}' ({} morph(s)).", a_shape.name,
                         a_actor->GetName() ? a_actor->GetName() : "(unnamed)",
                         g.current.morphs.size());
        }

        void DrawLibrary(RE::Actor* a_actor, bool a_narrow) {
            FUCK::TextDisabled("$MFR_Shape_ShapesHeading"_T);
            if (a_narrow && OS::ui::Button("$MFR_Shape_BackToSliders"_T).clicked) {
                g.narrowLibrary = false;
            }
            FUCK::Separator();

            const auto library = BodyMorphPresets::Get();
            FUCK::BeginChild("shape_library_rows", ImVec2(0, 0), false);
            if (!library || library->shapes.empty()) {
                OS::ui::TextDisabledWrapped("$MFR_Shape_NoShapes"_T);
            }
            for (const auto& shape : library ? library->shapes
                                             : std::vector<BodyMorphPresets::Shape>{}) {
                FUCK::PushID(shape.id.c_str());

                const auto trash = std::string(ICON_FA_TRASH);
                const auto share = std::string(ICON_FA_FILE_IMPORT);
                const float spacing = OS::ui::ItemSpacing().x;
                const float trailingGuess = (OS::ui::ButtonHeight() + spacing) * 2.0f;
                const float trailingW =
                    g.rowTrailingW > 0.0f ? g.rowTrailingW : trailingGuess;

                const float rowH  = OS::ui::ButtonHeight();
                const float nameW =
                    std::max(1.0f, FUCK::GetContentRegionAvail().x - trailingW);
                if (FUCK::Selectable(shape.name.c_str(), false, 0, ImVec2(nameW, rowH))) {
                    WearShape(a_actor, shape);
                }
                if (FUCK::IsItemHovered()) {
                    std::string tip = Tr("$MFR_Shape_ApplyTip");
                    tip += "\n";
                    tip += Tr("$MFR_Shape_BuiltFor");
                    tip += ": ";
                    tip += shape.set.empty() ? Tr("$MFR_Shape_UnknownSet") : shape.set;
                    tip += "\n";
                    tip += std::to_string(shape.values.size());
                    tip += " ";
                    tip += Tr("$MFR_Shape_SliderWord");
                    FUCK::SetTooltip(tip.c_str());
                }

                FUCK::SameLine();
                const float trailingX0 = FUCK::GetCursorScreenPos().x;
                const auto  shareBtn   = OS::ui::Button(share.c_str());
                if (shareBtn.clicked) {
                    BodyMorphPresets::SetExported(shape.id, !shape.exported);
                }
                if (shareBtn.hovered) {
                    FUCK::SetTooltip(shape.exported ? "$MFR_Shape_Unexport"_T
                                                    : "$MFR_Shape_Export"_T);
                }

                FUCK::SameLine();
                const auto deleteBtn = OS::ui::Button(trash.c_str());
                // The row's trailing width, which the next frame lays out against
                g.rowTrailingW = (deleteBtn.max.x - trailingX0) + spacing;
                if (deleteBtn.clicked) {
                    g.pendingDeleteId   = shape.id;
                    g.pendingDeleteName = shape.name;
                    g.requestDeletePopup = true;
                }
                if (deleteBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Shape_DeleteTip"_T);
                }
                FUCK::PopID();
            }
            FUCK::EndChild();
        }

        // ---- the editor (right pane) ----------------------------------------

        template <typename Fn>
        void DrawSliderRow(const char* a_id, const char* a_label, const char* a_tip,
                           float* a_value, float a_min, float a_max, float a_default,
                           Fn&& a_onChange) {
            FUCK::PushID(a_id);
            FUCK::TableNextRow();
            FUCK::TableNextColumn();
            FUCK::AlignTextToFramePadding();
            FUCK::TextUnformatted(a_label);
            if (a_tip && *a_tip && FUCK::IsItemHovered()) {
                FUCK::SetTooltip(a_tip);
            }
            FUCK::TableNextColumn();
            FUCK::SetNextItemWidth(-1.0f);
            if (FUCK::SliderFloat("##value", a_value, a_min, a_max, "%.2f")) {
                if (!g.dragOpen) {
                    g.dragBefore = g.current;
                    g.dragOpen   = true;
                    OS::Tutorial::NotifyAction(OS::Tutorial::Action::kMovedShapeSlider);
                }
                a_onChange();
            }
            if (FUCK::IsItemDeactivatedAfterEdit()) {
                a_onChange();
                if (g.dragOpen) {
                    const Edit before = g.dragBefore;
                    g.dragOpen        = false;
                    Remember(before);
                }
            }
            FUCK::TableNextColumn();
            const auto resetBtn =
                OS::ui::Button(ICON_FA_XMARK);
            if (resetBtn.clicked) {
                const Edit before = g.current;
                *a_value          = a_default;
                a_onChange();
                Remember(before);
            }
            if (resetBtn.hovered) {
                FUCK::SetTooltip("$MFR_Shape_ResetSlider"_T);
            }
            FUCK::PopID();
        }

        [[nodiscard]] bool BeginSliderTable(const char* a_id) {
            if (!FUCK::BeginTable(a_id, 3,
                                  FUCK::TableFlags::kRowBg |
                                      FUCK::TableFlags::kBordersInnerH |
                                      FUCK::TableFlags::kSizingStretchProp)) {
                return false;
            }
            FUCK::TableSetupColumn("##name", FUCK::TableColumnFlags::kWidthStretch, 0.42f);
            FUCK::TableSetupColumn("##value", FUCK::TableColumnFlags::kWidthStretch, 0.50f);
            FUCK::TableSetupColumn("##reset", FUCK::TableColumnFlags::kWidthFixed,
                                   OS::ui::FontSize() * 2.0f);
            return true;
        }

        void DrawProportions(RE::Actor* a_actor) {
            auto lastGroup = kSliders[0].group;
            for (std::size_t i = 0; i < kSliderCount; ++i) {
                const bool newGroup = i == 0 || kSliders[i].group != lastGroup;
                if (newGroup) {
                    if (i != 0) {
                        FUCK::EndTable();
                    }
                    lastGroup = kSliders[i].group;
                    FUCK::TextDisabled("%s", FUCK::Translate(ShapeOverlay::GroupLabel(lastGroup)));
                    if (!BeginSliderTable(ShapeOverlay::GroupLabel(lastGroup))) {
                        return;
                    }
                }
                DrawSliderRow(kSliders[i].id, Tr(kSliders[i].key),
                              "$MFR_Shape_SliderTip"_T, &g.current.nodes[i],
                              kSliders[i].minScale, kSliders[i].maxScale,
                              ShapeOverlay::kDefaultScale,
                              [a_actor, i] { PushNode(a_actor, i); });
            }
            FUCK::EndTable();
        }

        void DrawMorphs(RE::Actor* a_actor, const BodyMorphCatalog::Snapshot& a_snap) {
            const bool searching = !g.search.empty();
            for (const auto& cat : a_snap.categories) {
                std::vector<const BodyMorphCatalogParse::SliderEntry*> shown;
                for (const auto& slider : cat.sliders) {
                    if (BodyMorphCatalogParse::Matches(slider, g.search)) {
                        shown.push_back(&slider);
                    }
                }
                if (shown.empty()) {
                    continue;
                }
                const std::string heading =
                    cat.name + "  (" + std::to_string(shown.size()) + ")";

                if (searching) {
                    FUCK::SetNextItemOpen(true);
                }
                const bool open = FUCK::CollapsingHeader(heading.c_str());
                if (!open) {
                    continue;
                }
                if (!BeginSliderTable(("morphs_" + cat.name).c_str())) {
                    continue;
                }
                for (const auto* slider : shown) {
                    const std::string name = slider->name;
                    const auto        it    = g.current.morphs.find(name);
                    float             value = it == g.current.morphs.end() ? 0.0f : it->second;
                    DrawSliderRow(name.c_str(), slider->display.c_str(),
                                  slider->name.c_str(), &value, kMorphMin, kMorphMax,
                                  0.0f, [a_actor, name, &value] {
                                      PushMorph(a_actor, name, value);
                                  });
                }
                FUCK::EndTable();
            }
        }

        void DrawEditor(RE::Actor* a_actor, bool a_narrow) {
            if (a_narrow && OS::ui::Button("$MFR_Shape_ToLibrary"_T).clicked) {
                g.narrowLibrary = true;
            }

            FUCK::SetNextItemWidth(-1.0f);
            FUCK::FilterBox("##morph_search", &g.search);
            if (FUCK::IsItemHovered() && g.search.empty()) {
                FUCK::SetTooltip("$MFR_Shape_Search"_T);
            }
            FUCK::Separator();

            FUCK::BeginChild("shape_slider_rows", ImVec2(0, 0), false);

            FUCK::TextDisabled("$MFR_Shape_BodyHeading"_T);
            if (!RaceMenuMorphApi::Available()) {
                switch (RaceMenuMorphApi::GetStatus()) {
                    case RaceMenuMorphApi::Status::kTooOld:
                        OS::ui::TextDisabledWrapped("$MFR_Shape_MorphsOld"_T);
                        break;
                    case RaceMenuMorphApi::Status::kNoBodyMorph:
                        OS::ui::TextDisabledWrapped("$MFR_Shape_MorphsMissing"_T);
                        break;
                    default:
                        OS::ui::TextDisabledWrapped(
                            FUCK::Translate(NodeTransformApi::UnavailableKey()));
                        break;
                }
            } else {
                const auto snap = BodyMorphCatalog::Get();
                if (BodyMorphCatalog::Scanning() && (!snap || snap->categories.empty())) {
                    OS::ui::TextDisabledWrapped("$MFR_Shape_Scanning"_T);
                } else if (!snap || snap->categories.empty()) {
                    OS::ui::TextDisabledWrapped("$MFR_Shape_NoSliders"_T);
                } else {
                    EnsureMorphsRead(a_actor);
                    if (!snap->Filtered()) {
                        OS::ui::TextDisabledWrapped("$MFR_Shape_Unfiltered"_T);
                    }
                    DrawMorphs(a_actor, *snap);
                }
            }

            if (g.search.empty()) {
                FUCK::Spacing();
                const std::string header =
                    std::string("$MFR_Shape_ProportionsHeading"_T) + "###shape_proportions";
                const bool propsOpen = FUCK::CollapsingHeader(header.c_str());
                if (propsOpen) {
                    DrawProportions(a_actor);
                }
            }

            FUCK::EndChild();
            // The whole slider surface. A single slider would be the wrong
            // target: which one is there depends on the body installed.
            OS::Tutorial::PublishAnchor(OS::Tutorial::Anchor::kShapeSliders,
                                        FUCK::GetItemRectMin(),
                                        FUCK::GetItemRectMax());
        }

        // ---- the transaction bar --------------------------------------------

        void Undo(RE::Actor* a_actor) {
            if (g.undo.empty()) {
                return;
            }
            g.redo.push_back(g.current);
            g.current = g.undo.back();
            g.undo.pop_back();
            PushAll(a_actor);
        }

        void Redo(RE::Actor* a_actor) {
            if (g.redo.empty()) {
                return;
            }
            g.undo.push_back(g.current);
            g.current = g.redo.back();
            g.redo.pop_back();
            PushAll(a_actor);
        }

        void DrawTransactionBar(RE::Actor* a_actor) {
            FUCK::Separator();
            OS::EditorUI::DrawHideOutfitButton();
            FUCK::SameLine();
            const bool dirty = Dirty();

            // Each condition is a local, as some of these bodies change the very thing it tests
            const bool noUndo = g.undo.empty();
            FUCK::BeginDisabled(noUndo);
            const auto undoBtn =
                OS::ui::Button(ICON_FA_ARROW_ROTATE_LEFT, noUndo);
            if (undoBtn.clicked) {
                Undo(a_actor);
            }
            FUCK::EndDisabled();
            if (undoBtn.hovered) {
                FUCK::SetTooltip("$MFR_Shape_Undo"_T);
            }

            FUCK::SameLine();
            const bool noRedo = g.redo.empty();
            FUCK::BeginDisabled(noRedo);
            const auto redoBtn =
                OS::ui::Button(ICON_FA_ARROW_ROTATE_RIGHT, noRedo);
            if (redoBtn.clicked) {
                Redo(a_actor);
            }
            FUCK::EndDisabled();
            if (redoBtn.hovered) {
                FUCK::SetTooltip("$MFR_Shape_Redo"_T);
            }

            FUCK::SameLine();
            FUCK::BeginDisabled(!dirty);
            const auto discardBtn =
                OS::ui::Button("$MFR_Shape_Discard"_T, !dirty);
            if (discardBtn.clicked) {
                g.current = g.saved;
                g.undo.clear();
                g.redo.clear();
                PushAll(a_actor);
            }
            FUCK::EndDisabled();
            if (discardBtn.hovered) {
                FUCK::SetTooltip("$MFR_Shape_DiscardTip"_T);
            }

            // Shapes are body sliders, so with none to save they're left out, as the page already says why
            const auto snap      = BodyMorphCatalog::Get();
            const bool canMorph  = RaceMenuMorphApi::Available() &&
                                   (BodyMorphCatalog::Scanning() || (snap && !snap->categories.empty()));
            const bool noMorphs  = g.current.morphs.empty();
            if (canMorph) {
                FUCK::SameLine();
                FUCK::BeginDisabled(noMorphs);
                const auto createBtn =
                    OS::ui::Button("$MFR_Shape_Create"_T, noMorphs);
                if (createBtn.clicked) {
                    g.newShapeName.clear();
                    OS::ui::OpenModal("create_shape");
                }
                FUCK::EndDisabled();
                if (createBtn.hovered) {
                    FUCK::SetTooltip(noMorphs ? "$MFR_Shape_SaveEmptyTip"_T
                                              : "$MFR_Shape_CreateTip"_T);
                }
            }

            FUCK::SameLine();
            const bool anyNode = ShapeOverlay::AnyAdjusted(g.current.nodes);
            FUCK::BeginDisabled(!anyNode);
            if (OS::ui::Button("$MFR_Shape_Reset"_T, !anyNode).clicked) {
                const Edit before = g.current;
                g.current.nodes   = ShapeOverlay::DefaultValues();
                (void)NodeTransformApi::ClearOwned(a_actor);
                Remember(before);
            }
            FUCK::EndDisabled();

            if (canMorph) {
                FUCK::SameLine();
                FUCK::BeginDisabled(noMorphs);
                if (OS::ui::Button("$MFR_Shape_ResetBody"_T, noMorphs).clicked) {
                    const Edit before = g.current;
                    g.current.morphs.clear();
                    (void)RaceMenuMorphApi::ClearShape(a_actor);
                    Remember(before);
                }
                FUCK::EndDisabled();
            }

            if (g.requestDeletePopup) {
                g.requestDeletePopup = false;
                OS::ui::OpenModal("delete_shape");
            }

            if (OS::ui::BeginModal("create_shape")) {
                FUCK::TextWrapped("$MFR_Shape_CreatePrompt"_T);
                FUCK::SetNextItemWidth(OS::ui::FontSize() * 18.0f);
                FUCK::InputText("##new_shape_name", &g.newShapeName);
                FUCK::Spacing();
                const bool canCreate = !g.newShapeName.empty();
                OS::ui::CentreTwoButtons(Tr("$MFR_Shape_Create"), Tr("$MFR_Cancel"));
                FUCK::BeginDisabled(!canCreate);
                if (OS::ui::Button("$MFR_Shape_Create"_T, !canCreate).clicked) {
                    if (BodyMorphPresets::Save(g.newShapeName,
                                               snap ? snap->resolvedSet : std::string{},
                                               AsPairs(g.current.morphs))) {
                        g.saved = g.current;
                    }
                    g.newShapeName.clear();
                    FUCK::CloseCurrentPopup();
                }
                FUCK::EndDisabled();
                FUCK::SameLine();
                if (OS::ui::Button("$MFR_Cancel"_T).clicked) {
                    g.newShapeName.clear();
                    FUCK::CloseCurrentPopup();
                }
                FUCK::EndPopup();
            }

            if (OS::ui::BeginModal("delete_shape")) {
                std::string prompt = Tr("$MFR_Shape_DeletePrompt");
                prompt += "\n\n";
                prompt += g.pendingDeleteName;
                FUCK::TextWrapped(prompt.c_str());
                FUCK::Spacing();
                OS::ui::CentreTwoButtons(Tr("$MFR_Shape_DeleteConfirm"), Tr("$MFR_Cancel"));
                if (OS::ui::Button("$MFR_Shape_DeleteConfirm"_T).clicked) {
                    BodyMorphPresets::Delete(g.pendingDeleteId);
                    g.pendingDeleteId.clear();
                    g.pendingDeleteName.clear();
                    FUCK::CloseCurrentPopup();
                }
                FUCK::SameLine();
                if (OS::ui::Button("$MFR_Cancel"_T).clicked) {
                    g.pendingDeleteId.clear();
                    g.pendingDeleteName.clear();
                    FUCK::CloseCurrentPopup();
                }
                FUCK::EndPopup();
            }
        }
    }  // namespace

    void OnOpen(RE::Actor* a_actor) {
        g.loaded = false;
        EnsureLoaded(a_actor);
    }

    void OnClose(RE::Actor* a_actor) {
        if (g.loaded && a_actor && Dirty()) {
            g.current = g.saved;
            PushAll(a_actor);
            spdlog::info("Shape: left the page with an uncommitted edit on '{}'; "
                         "put back what the page found.",
                         a_actor->GetName() ? a_actor->GetName() : "(unnamed)");
        }
        g.loaded = false;
        g.undo.clear();
        g.redo.clear();
        g.dragOpen = false;
    }

    bool HasUnsavedChanges() { return g.loaded && Dirty(); }

    void Draw(RE::Actor* a_actor) {
        if (!NodeTransformApi::Available()) {
            OS::ui::TextDisabledWrapped(
                FUCK::Translate(NodeTransformApi::UnavailableKey()));
            return;
        }
        if (!a_actor) {
            OS::ui::TextDisabledWrapped("$MFR_Shape_NoTarget"_T);
            return;
        }
        if (ObodyApi::Present() && !ObodyApi::Available()) {
            OS::ui::TextDisabledWrapped("$MFR_BodyBusy"_T);
        }
        EnsureLoaded(a_actor);
        WatchStore(a_actor);

        const bool narrow = BodyStudioLayout::UseCompact(
            FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad,
            FUCK::GetContentRegionAvail().x, OS::ui::FontSize());
        static OS::ui::FooterFit s_footer;
        const float              footerH = s_footer.Height();
        const float bodyH = std::max(1.0f, FUCK::GetContentRegionAvail().y - footerH);

        if (narrow) {
            FUCK::BeginChild("shape_workbench_compact", ImVec2(0, bodyH), true);
            if (g.narrowLibrary) {
                DrawLibrary(a_actor, true);
            } else {
                DrawEditor(a_actor, true);
            }
            FUCK::EndChild();
        } else {
            const float gap      = OS::ui::ItemSpacing().x;
            const float width    = FUCK::GetContentRegionAvail().x;
            const float libraryW = BodyStudioLayout::LibraryWidth(width, OS::ui::FontSize());
            FUCK::BeginChild("shape_library", ImVec2(libraryW, bodyH), true);
            DrawLibrary(a_actor, false);
            FUCK::EndChild();
            FUCK::SameLine(0.0f, gap);
            FUCK::BeginChild("shape_editor", ImVec2(0, bodyH), true);
            DrawEditor(a_actor, false);
            FUCK::EndChild();
        }
        s_footer.Pin();
        DrawTransactionBar(a_actor);
        s_footer.Fit();

        switch (OS::ui::UndoRedo::Poll()) {
            case OS::ui::UndoRedo::Action::kNone:
                break;
            case OS::ui::UndoRedo::Action::kUndo:
                Undo(a_actor);
                break;
            case OS::ui::UndoRedo::Action::kRedo:
                Redo(a_actor);
                break;
        }
    }
}  // namespace OS::ShapeUI
