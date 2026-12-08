#include "PCH.h"

#include "SettingsUI.h"

#include "BuildChannel.h"
#include "CbpcArmorClass.h"  // SupportState: the bounce slider greys itself
#include "DyeTexture.h"     // BlendFromName and the blends a player may pick
#include "DyeTick.h"
#include "DyeUnlockCard.h"
#include "EditorGate.h"
#include "EditorUI.h"  // ForgetMixedColours, on the playstyle switch
#include "Tutorial.h"  // ResetAll, behind the replay button
#include "EditorWindow.h"
#include "Hotkeys.h"
#include "LoreModule.h"
#include "MenuStudioCompat.h"
#include "FuckCompat.h"    // ui::TextDisabledWrapped, the greyed-out reason line
#include "OutfitSession.h"  // to re-dress on the settings that change what renders
#include "Persistence.h"  // SyncSharedDyeUnlocks, the moment sharing is switched on
#include "PreviewCache.h"      // ForgetAll, the in-memory half of that button
#include "PreviewDiskCache.h"  // RebuildAll, behind the rebuild-previews button
#include "Settings.h"
#include "SharedCollection.h"  // Forget, the gear half of the same button
#include "SharedDyeUnlocks.h"  // Forget, behind the reset-shared-progress button

#include "FUCK/FUCK_API.h"
#include "FUCK/FUCK_Camera.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <iterator>  // std::size

namespace {
    // Unmap's width as last drawn, for its column
    float g_unmapW = 0.0f;

    // A hotkey with its Unmap beside it, a row of the hotkeys' table
    void HotkeyRow(const char* a_label, const char* a_tip, FUCK::ManagedHotkey& a_key) {
        FUCK::TableNextRow();
        FUCK::TableNextColumn();
        FUCK::DrawManagedHotkey(a_label, a_key);
        if (FUCK::IsItemHovered()) {
            FUCK::SetTooltip(a_tip);
        }
        FUCK::TableNextColumn();
        FUCK::PushID(a_label);
        FUCK::BeginDisabled(a_key.isBinding || !OS::Hotkeys::Bound(a_key));
        if (FUCK::Button("$MFR_Unmap"_T)) {
            a_key.Clear();
            OS::Hotkeys::Save();
        }
        FUCK::EndDisabled();
        FUCK::PopID();
        g_unmapW = FUCK::GetItemRectSize().x;
    }

    // Insets a settings tab's content by a margin on every side, as the tab bar runs to the panel's edges. With no background of
    // its own, so the margin is measured from the panel's
    bool BeginPage(const char* a_label) {
        if (!FUCK::BeginTabItem(a_label)) {
            return false;
        }
        // From the font, as the host draws its tabs with no window padding
        const float  margin = OS::ui::FontSize() * 0.6f;
        const ImVec2 avail  = FUCK::GetContentRegionAvail();
        const ImVec2 at     = FUCK::GetCursorPos();
        FUCK::SetCursorPos(ImVec2(at.x + margin, at.y + margin));
        FUCK::BeginChild("##page", ImVec2(std::max(1.0f, avail.x - margin * 2.0f), std::max(1.0f, avail.y - margin * 2.0f)), false,
                         ImGuiWindowFlags_NoBackground);
        return true;
    }

    void EndPage() {
        FUCK::EndChild();
        FUCK::EndTabItem();
    }
}  // namespace

namespace OS::SettingsUI {
    void DrawPanel() {
        auto& cfg   = OS::Settings::GetSingleton();
        bool  dirty = false;
        const bool requiredSeamstone = cfg.requireSeamstone;
        const ImVec4 kWarn{ 0.95f, 0.75f, 0.25f, 1.0f };

        if (FUCK::BeginTabBar("##FittingRoom", ImGuiTabBarFlags_NoTooltip)) {
            if (BeginPage("$MFR_Set_Playstyle"_T)) {
                const bool wornBefore = cfg.requireWornForStyles;
                const auto loreBtn = OS::ui::Button("$MFR_Set_PlaystyleLore"_T);
                if (loreBtn.clicked) {
                    cfg.costMode = OS::EditorGate::LorePresetCostMode(
                        OS::LoreModule::Available());
                    cfg.requireSeamstone = true;
                    cfg.collectionOnly   = true;  // earn the look before you can wear it
                    cfg.dyeUnlocks       = true;  // and earn the colour before you can pick it
                    cfg.requireWornForStyles = true;
                    OS::EditorUI::ForgetMixedColours();
                    dirty                = true;
                }
                if (loreBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Set_PlaystyleLoreTip"_T);
                }
                FUCK::SameLine(0.0f, 8.0f);
                const auto freeBtn = OS::ui::Button("$MFR_Set_PlaystyleFree"_T);
                if (freeBtn.clicked) {
                    cfg.costMode         = OS::CostMode::kFree;
                    cfg.requireSeamstone = false;
                    cfg.collectionOnly   = false;  // everything installed is available
                    cfg.dyeUnlocks       = false;
                    cfg.requireWornForStyles = false;
                    OS::EditorUI::ForgetMixedColours();
                    dirty                = true;
                }
                if (freeBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Set_PlaystyleFreeTip"_T);
                }
                if (cfg.requireWornForStyles != wornBefore) {
                    OutfitSession::RequestRefresh();
                    OutfitSession::RequestRefreshLoadedNpcs();
                }
                OS::ui::TextDisabledWrapped("$MFR_Set_PlaystyleNote"_T);
                if (!OS::LoreModule::Available()) {
                    FUCK::TextColoredWrapped(kWarn, "%s", "$MFR_Set_PlaystyleNoStone"_T);
                }

                const auto replayBtn = OS::ui::Button("$MFR_Set_TutorialReplay"_T);
                if (replayBtn.clicked) {
                    OS::Tutorial::ResetAll();
                }
                if (replayBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Set_TutorialReplayTip"_T);
                }
                if (FUCK::Checkbox("$MFR_Set_TutorialsOn"_T, &cfg.tutorialsOn)) {
                    dirty = true;
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_TutorialsOnTip"_T);
                }

                FUCK::SeparatorText("$MFR_Set_SharedHdr"_T);
                OS::ui::TextDisabledWrapped("$MFR_Set_SharedNote"_T);
                {
                    const bool sharedWas = cfg.dyeUnlocksShared;
                    dirty |= FUCK::Checkbox("$MFR_Set_DyeUnlocksShared"_T, &cfg.dyeUnlocksShared);
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Set_DyeUnlocksSharedTip"_T);
                    }
                    if (!sharedWas && cfg.dyeUnlocksShared) {
                        if (auto* task = SKSE::GetTaskInterface()) {
                            task->AddTask([] {
                                OS::Persistence::SyncSharedDyeUnlocks("the setting being "
                                                                      "switched on");
                            });
                        }
                    }
                }

                {
                    const bool sharedWas = cfg.collectionShared;
                    dirty |= FUCK::Checkbox("$MFR_Set_CollectionShared"_T, &cfg.collectionShared);
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Set_CollectionSharedTip"_T);
                    }
                    if (!sharedWas && cfg.collectionShared) {
                        if (auto* task = SKSE::GetTaskInterface()) {
                            task->AddTask([] {
                                OS::Persistence::SyncSharedCollection("the setting being "
                                                                      "switched on");
                            });
                        }
                    }
                }

                dirty |= FUCK::Checkbox("$MFR_Set_OutfitsShared"_T, &cfg.outfitsShared);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_OutfitsSharedTip"_T);
                }

                {
                    static bool s_armed = false;
                    if (!s_armed) {
                        const auto armBtn = OS::ui::Button("$MFR_Set_ForgetShared"_T);
                        if (armBtn.clicked) {
                            s_armed = true;
                        }
                        if (armBtn.hovered) {
                            FUCK::SetTooltip("$MFR_Set_ForgetSharedTip"_T);
                        }
                    } else {
                        const auto confirmBtn =
                            OS::ui::Button("$MFR_Set_ForgetSharedConfirm"_T);
                        if (confirmBtn.clicked) {
                            s_armed = false;
                            // Marshalled for the sync's reason: the latch this clears is main-thread state
                            if (auto* task = SKSE::GetTaskInterface()) {
                                task->AddTask([] {
                                    const bool dyes  = OS::SharedDyeUnlocks::Forget();
                                    const bool looks = OS::SharedCollection::Forget();
                                    if (dyes && looks) {
                                        spdlog::info(
                                            "Shared progress: both files are gone, so a new character starts from "
                                            "nothing");
                                    } else {
                                        spdlog::error("Shared progress: could not delete {}{}{}. "
                                                      "What is left is still on disk and still "
                                                      "being shared.",
                                                      dyes ? "" : "the colour file",
                                                      (!dyes && !looks) ? " and " : "",
                                                      looks ? "" : "the look file");
                                    }
                                });
                            }
                        }
                        if (confirmBtn.hovered) {
                            FUCK::SetTooltip("$MFR_Set_ForgetSharedConfirmTip"_T);
                        }
                        FUCK::SameLine();
                        if (OS::ui::Button("$MFR_Set_ForgetSharedCancel"_T).clicked) {
                            s_armed = false;
                        }
                    }
                }

                EndPage();
            }
            if (BeginPage("$MFR_Set_Lore"_T)) {
                dirty |= FUCK::Checkbox("$MFR_Set_Flourish"_T, &cfg.requipFlourish);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_FlourishTip"_T);
                }
                if (cfg.requipFlourish) {
                    dirty |= FUCK::Checkbox("$MFR_Set_FlashAll"_T, &cfg.requipFlashAll);
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Set_FlashAllTip"_T);
                    }
                    dirty |= FUCK::Checkbox("$MFR_Set_Aura"_T, &cfg.requipAura);
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Set_AuraTip"_T);
                    }
                    dirty |= FUCK::Checkbox("$MFR_Set_FlourishSound"_T, &cfg.requipSoundOn);
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Set_FlourishSoundTip"_T);
                    }
                }
                {
                    static const char* const kCostLabels[] = { "$MFR_Set_CostNothing"_T, "$MFR_Set_CostGold"_T,
                                                               "$MFR_Set_CostCharge"_T };
                    static_assert(static_cast<int>(OS::CostMode::kFree) == 0);
                    static_assert(static_cast<int>(OS::CostMode::kGold) == 1);
                    static_assert(static_cast<int>(OS::CostMode::kCharge) == 2);
                    int m = static_cast<int>(cfg.costMode);
                    if (FUCK::Combo("$MFR_Set_CostMode"_T, &m, kCostLabels,
                                    IM_ARRAYSIZE(kCostLabels))) {
                        cfg.costMode = OS::CostModeFrom(static_cast<long>(m));
                        dirty        = true;
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Set_CostModeTip"_T);
                    }

                    // Only the selected mode's rate, so the panel never shows a number
                    // that is doing nothing.
                    if (cfg.costMode == OS::CostMode::kGold) {
                        int gold = static_cast<int>(cfg.goldPerSlot);
                        if (FUCK::SliderInt("$MFR_Set_GoldPerSlot"_T, &gold, 0, 500)) {
                            cfg.goldPerSlot = static_cast<std::uint32_t>(gold < 0 ? 0 : gold);
                            dirty           = true;
                        }
                        int goldDye = static_cast<int>(cfg.goldPerDye);
                        if (FUCK::SliderInt("$MFR_Set_GoldPerDye"_T, &goldDye, 0, 500)) {
                            cfg.goldPerDye = static_cast<std::uint32_t>(goldDye < 0 ? 0 : goldDye);
                            dirty          = true;
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Set_GoldPerDyeTip"_T);
                        }
                    } else if (cfg.costMode == OS::CostMode::kCharge) {
                        int per = static_cast<int>(cfg.chargePerSlot);
                        if (FUCK::SliderInt("$MFR_Set_ChargePerSlot"_T, &per, 0, 500)) {
                            cfg.chargePerSlot = static_cast<std::uint32_t>(per < 0 ? 0 : per);
                            dirty             = true;
                        }
                        int perDye = static_cast<int>(cfg.chargePerDye);
                        if (FUCK::SliderInt("$MFR_Set_ChargePerDye"_T, &perDye, 0, 500)) {
                            cfg.chargePerDye = static_cast<std::uint32_t>(perDye < 0 ? 0 : perDye);
                            dirty            = true;
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Set_ChargePerDyeTip"_T);
                        }
                        int cap = static_cast<int>(cfg.seamstoneCapacity);
                        if (FUCK::SliderInt("$MFR_Set_Capacity"_T, &cap, 100, 20000)) {
                            cfg.seamstoneCapacity = static_cast<std::uint32_t>(cap < 1 ? 1 : cap);
                            dirty                 = true;
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Set_CapacityTip"_T);
                        }
                    }
                }
                if (FUCK::Checkbox("$MFR_Set_RequireWorn"_T,
                                   &cfg.requireWornForStyles)) {
                    dirty = true;
                    OutfitSession::RequestRefresh();
                    OutfitSession::RequestRefreshLoadedNpcs();
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_RequireWornTip"_T);
                }

                dirty |= FUCK::Checkbox("$MFR_Set_HideOnImport"_T,
                                        &cfg.hideEquippedOnImport);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_HideOnImportTip"_T);
                }

                dirty |= FUCK::Checkbox("$MFR_Set_RequireSeamstone"_T,
                                        &cfg.requireSeamstone);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_RequireSeamstoneTip"_T);
                }
                if (cfg.requireSeamstone && !OS::LoreModule::Available()) {
                    FUCK::TextColoredWrapped(kWarn, "%s", "$MFR_Set_SeamstoneMissing"_T);
                }

                EndPage();
            }
            if (BeginPage("$MFR_Set_Editor"_T)) {
                dirty |= FUCK::Checkbox("$MFR_Set_HoverPreview"_T, &cfg.hoverPreview);
                dirty |= FUCK::Checkbox("$MFR_Set_HoverPreviewCards"_T, &cfg.hoverPreviewCards);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_HoverPreviewCardsTip"_T);
                }
                const auto rebuildBtn = OS::ui::Button("$MFR_Set_RebuildPreviews"_T);
                if (rebuildBtn.clicked) {
                    OS::PreviewDiskCache::RebuildAll();
                    OS::PreviewCache::ForgetAll();
                }
                if (rebuildBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Set_RebuildPreviewsTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_GridView"_T, &cfg.previewGrid);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_GridViewTip"_T);
                }
                if (FUCK::SliderFloat("$MFR_Set_CardSize"_T, &cfg.previewCardScale,
                                      OS::Settings::kCardScaleMin,
                                      OS::Settings::kCardScaleMax, "%.1f")) {
                    dirty = true;
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_CardSizeTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_BodyFitFilter"_T, &cfg.bodyFitFilter);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_BodyFitFilterTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_SfwBodyCards"_T, &cfg.sfwBodyCards);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_SfwBodyCardsTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_OverlayShowAll"_T, &cfg.overlayShowAllArt);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_OverlayShowAllTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_EditOtherNpcs"_T, &cfg.editOtherNpcs);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_EditOtherNpcsTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_ShowRaceMenuButton"_T, &cfg.showRaceMenuButton);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_ShowRaceMenuButtonTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_MenuHint"_T, &cfg.menuHint);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_MenuHintTip"_T);
                }
                EndPage();
            }
            if (BeginPage("$MFR_Set_Pages"_T)) {
                FUCK::TextWrapped("%s", "$MFR_Set_PagesHelp"_T);
                bool changed = false;
                changed |= FUCK::Checkbox("$MFR_Page_Styles"_T, &cfg.pages.styles);
                changed |= FUCK::Checkbox("$MFR_Page_Dye"_T, &cfg.pages.dye);
                changed |= FUCK::Checkbox("$MFR_Page_Bodies"_T, &cfg.pages.bodies);
                changed |= FUCK::Checkbox("$MFR_Page_Shape"_T, &cfg.pages.shape);
                changed |= FUCK::Checkbox("$MFR_Page_Overlays"_T, &cfg.pages.overlays);
                changed |= FUCK::Checkbox("$MFR_Page_Presets"_T, &cfg.pages.presets);
                changed |= FUCK::Checkbox("$MFR_Page_Looks"_T, &cfg.pages.looks);
                changed |= FUCK::Checkbox("$MFR_Page_Rules"_T, &cfg.pages.rules);
                if (changed) {
                    OS::PagePolicy::EnsureAtLeastOne(cfg.pages);
                    dirty = true;
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_PagesTip"_T);
                }
                EndPage();
            }

            if (BeginPage("$MFR_Set_Dye"_T)) {
                dirty |= FUCK::Checkbox("$MFR_Set_DyeUnlocks"_T, &cfg.dyeUnlocks);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_DyeUnlocksTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_DyeCards"_T, &cfg.dyeUnlockCards);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_DyeCardsTip"_T);
                }
                const auto cardBtn = OS::ui::Button("$MFR_Set_DyeCardsPreview"_T);
                if (cardBtn.clicked) {
                    OS::DyeUnlockCard::Preview();
                }
                if (cardBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Set_DyeCardsPreviewTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_DyeKeepShine"_T, &cfg.dyeKeepShine);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_DyeKeepShineTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_DyeReflective"_T, &cfg.dyeReflective);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_DyeReflectiveTip"_T);
                }

                dirty |= FUCK::Checkbox("$MFR_Set_DyeSortHue"_T, &cfg.dyeSortByHue);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_DyeSortHueTip"_T);
                }

                {
                    const auto& names   = DyeTexture::kSelectableBlendNames;
                    const auto  current = DyeTexture::BlendFromName(cfg.dyeBlendName);
                    int         sel     = 0;
                    for (int i = 0; i < static_cast<int>(std::size(names)); ++i) {
                        if (DyeTexture::BlendFromName(names[i]) == current) {
                            sel = i;
                            break;
                        }
                    }
                    const char* const kBlendLabels[] = {
                        "$MFR_Set_DyeBlendSoftLight"_T, "$MFR_Set_DyeBlendMultiply"_T,
                        "$MFR_Set_DyeBlendScreen"_T,    "$MFR_Set_DyeBlendOverlay"_T,
                        "$MFR_Set_DyeBlendColour"_T,    "$MFR_Set_DyeBlendLuminosity"_T,
                    };
                    static_assert(std::size(kBlendLabels) ==
                                      std::size(DyeTexture::kSelectableBlendNames),
                                  "every selectable blend needs a label and the two arrays are "
                                  "indexed together");
                    if (FUCK::Combo("$MFR_Set_DyeBlend"_T, &sel, kBlendLabels,
                                    IM_ARRAYSIZE(kBlendLabels))) {
                        cfg.dyeBlendName = std::string{ names[sel] };
                        dirty            = true;
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Set_DyeBlendTip"_T);
                    }
                }

                dirty |= FUCK::Checkbox("$MFR_Set_EyeAdvanced"_T, &cfg.eyeAdvancedColour);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_EyeAdvancedTip"_T);
                }

                EndPage();
            }
            if (BeginPage("$MFR_Set_Setup"_T)) {
                FUCK::SeparatorText("$MFR_Set_StyleList"_T);
                dirty |= FUCK::Checkbox("$MFR_ColClass"_T, &cfg.browserShowClass);
                dirty |= FUCK::Checkbox("$MFR_ColPlugin"_T, &cfg.browserShowPlugin);
                dirty |= FUCK::Checkbox("$MFR_HideUnfit"_T, &cfg.browserHideUnfit);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_HideUnfitTip"_T);
                }

                const auto rescanBtn = OS::ui::Button("$MFR_Rescan"_T);
                if (rescanBtn.clicked) {
                    OS::EditorUI::RequestSourceRescan();
                }
                if (rescanBtn.hovered) {
                    FUCK::SetTooltip(OS::EditorUI::SourceRescanTip());
                }

                // ---- physics ------------------------------------------
                FUCK::SeparatorText("$MFR_Set_Physics"_T);
                {
                    const bool noCbpc = OS::CbpcArmorClass::SupportState() ==
                                        OS::CbpcArmorClass::Support::kAbsent;
                    FUCK::BeginDisabled(noCbpc);
                    int bounce = cfg.cbpcBouncePercent;
                    if (FUCK::SliderInt("$MFR_Set_BouncePercent"_T, &bounce, 0, 100)) {
                        cfg.cbpcBouncePercent = bounce;
                        dirty                 = true;
                    }
                    FUCK::EndDisabled();
                    if (noCbpc) {
                        OS::ui::TextDisabledWrapped("$MFR_Set_BounceNoCbpc"_T);
                    } else {
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Set_BouncePercentTip"_T);
                        }
                    }
                }

                FUCK::SeparatorText("$MFR_Set_Compatibility"_T);
                dirty |= FUCK::Checkbox("$MFR_Set_SuspendScenes"_T,
                                        &cfg.sceneCompat);
                dirty |= FUCK::Checkbox("$MFR_Set_FollowUndress"_T,
                                        &cfg.followUndress);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_FollowUndressTip"_T);
                }
                dirty |= FUCK::Checkbox("$MFR_Set_GridInventoryHide"_T,
                                        &cfg.gridInventoryHide);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_GridInventoryHideTip"_T);
                }

                FUCK::SeparatorText("$MFR_Set_Camera"_T);
                dirty |= FUCK::Checkbox("$MFR_Set_FramePart"_T, &cfg.cameraFramePart);
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_FramePartTip"_T);
                }
                FUCK::DrawCameraSettings(FUCK::CameraSettingsFlags::kSpeeds);

                // The editor's key opens it from a host menu, the other two act
                // outside menus
                FUCK::SeparatorText("$MFR_Set_Controls"_T);
                if (FUCK::BeginTable("##hotkeys", 2, FUCK::TableFlags::kNone)) {
                    FUCK::TableSetupColumn("", FUCK::TableColumnFlags::kWidthStretch);
                    FUCK::TableSetupColumn("", FUCK::TableColumnFlags::kWidthFixed, g_unmapW);
                    HotkeyRow("$MFR_Set_Hotkey"_T, "$MFR_Set_HotkeyTip"_T, OS::Hotkeys::Editor());
                    HotkeyRow("$MFR_Set_NextOutfit"_T, "$MFR_Set_NextOutfitTip"_T, OS::Hotkeys::NextOutfit());
                    HotkeyRow("$MFR_Set_DirectEntry"_T, "$MFR_Set_DirectEntryTip"_T, OS::Hotkeys::DirectEntry());
                    FUCK::EndTable();
                }

                // The log's working detail, for a bug report, taking effect at once
                FUCK::SeparatorText("$MFR_Set_Troubleshooting"_T);
                if (FUCK::Checkbox("$MFR_Set_DebugLog"_T, &cfg.debugLog)) {
                    spdlog::set_level(cfg.debugLog ? spdlog::level::debug : spdlog::level::info);
                    spdlog::flush_on(cfg.debugLog ? spdlog::level::debug : spdlog::level::warn);
                    dirty = true;
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Set_DebugLogTip"_T);
                }

                EndPage();
            }
            FUCK::EndTabBar();
        }

        if (dirty) {
            cfg.Save();
            if (cfg.requireSeamstone != requiredSeamstone) {
                if (auto* task = SKSE::GetTaskInterface()) {
                    task->AddTask([] { OS::MenuStudioCompat::RefreshVisibility(); });
                }
            }
            OS::DyeUnlockCard::ApplySettings();
            OS::DyeTick::ApplySettings();
        }
    }
}  // namespace OS::SettingsUI

namespace {
    class SettingsWindow final : public FUCK::IWindow {
    public:
        const char* Id() const override { return "FittingRoomSettings"; }
        const char* Title() const override { return "$MFR_SettingsWindow"_T; }

        bool IsOpen() const override {
            return open_.load() && OS::EditorWindow::IsOpen();
        }

        void SetOpen(bool a_open) override {
            const bool wasOpen = open_.exchange(a_open);
            if (wasOpen == a_open) {
                return;
            }
            FUCK::SetGamepadNavBlocked(!a_open && OS::EditorWindow::IsOpen());
            if (!a_open) {
                OS::Hotkeys::AbortBinding();
            }
        }

        ImVec2 GetDefaultSize() const override {
            const auto screen = FUCK::GetDisplaySize();
            return ImVec2(std::min(FUCK::Scale(800.0f), screen.x * 0.92f),
                          std::min(FUCK::Scale(680.0f), screen.y * 0.85f));
        }

        ImVec2 GetDefaultPos() const override {
            const auto screen = FUCK::GetDisplaySize();
            const auto size = GetDefaultSize();
            return ImVec2((screen.x - size.x) * 0.5f, (screen.y - size.y) * 0.5f);
        }

        FUCK::WindowFlags GetFlags() const override {
            return FUCK::WindowFlags::kNoDecoration | FUCK::WindowFlags::kNoResize |
                   FUCK::WindowFlags::kNoMove | FUCK::WindowFlags::kExtendBorder |
                   FUCK::WindowFlags::kCloseOnEsc;
        }

        void Draw() override {
            if (FUCK::IsWindowAppearing()) {
                FUCK::SetWindowFocus();
            }
            const auto pos = FUCK::GetWindowPos();
            const auto size = FUCK::GetWindowSize();
            auto bg = OS::ui::StyleColor(ImGuiCol_WindowBg);
            bg.w = 1.0f;
            FUCK::DrawThemedRectFilled(ImVec2(std::floor(pos.x), std::floor(pos.y)),
                ImVec2(std::floor(pos.x + size.x), std::floor(pos.y + size.y)), bg,
                FUCK::GetStyleVar(ImGuiStyleVar_WindowRounding));

            if (FUCK::Button("$MFR_SettingsClose"_T)) {
                SetOpen(false);
                return;
            }
            FUCK::SameLine();
            FUCK::AlignTextToFramePadding();
            FUCK::TextUnformatted(Title());
            FUCK::Separator();
            OS::SettingsUI::DrawPanel();
        }

    private:
        std::atomic_bool open_{ false };
    };

    SettingsWindow g_settingsWindow;

    // The settings page in FLICK's sidebar
    class SettingsTool : public FUCK::ITool {
    public:
        const char* Name() const override {
            static const auto name = OS::BuildChannel::Label();
            return name.c_str();
        }
        void Draw() override { OS::SettingsUI::DrawPanel(); }

        bool OnAsyncInput(const void* a_events) override {
            if (OS::Hotkeys::UpdateBinding(a_events)) {
                return true;
            }
            if (!FUCK::IsMenuOpen() && !OS::EditorWindow::IsOpen()) {
                OS::Hotkeys::Handle(a_events);
            }
            return false;
        }
        void OnClose() override { OS::Hotkeys::AbortBinding(); }
    };

    SettingsTool g_settingsTool;  // process-lifetime; the registered pointer stays valid
}

namespace OS::SettingsUI {
    void SetWindowOpen(bool a_open) { g_settingsWindow.SetOpen(a_open); }
    bool IsWindowOpen() { return g_settingsWindow.IsOpen(); }

    void Register() {
        if (!FUCK::Connect("Fitting Room")) {
            return;  // Connect logs why
        }
        OS::Hotkeys::Load();
        FUCK::RegisterTool(&g_settingsTool);
        FUCK::RegisterWindow(&g_settingsWindow);

        // A tab in Menu Studio's panel too, so the two are set up in one place
        if (const HMODULE ms = ::GetModuleHandleW(L"MenuStudio.dll")) {
            using AddPage_t = void (*)(const char*, void (*)(void*), void*);
            if (const auto add = reinterpret_cast<AddPage_t>(::GetProcAddress(ms, "MenuStudio_AddSettingsPage"))) {
                add("$MFR_SettingsPage", [](void*) { OS::SettingsUI::DrawPanel(); }, nullptr);
            }
        }
    }
}  // namespace OS::SettingsUI
