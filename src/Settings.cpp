#include "Settings.h"

#include "BuildChannel.h"

#include "FUCK/FUCK_API.h"

#include <algorithm>

namespace OS {
    namespace {
        using Fields = FUCK::INI::Fields<Settings>;

        // One table per INI section, each key named once with what it fills
        const std::vector<Fields>& AllFields() {
            static const std::vector<Fields> tables{
                { "General", {
                    { "bEnabled",                &Settings::enabled },
                    { "bDebugLog",               &Settings::debugLog },
                    { "bMenuHint",               &Settings::menuHint },
                    { "bStayInEditorAfterApply", &Settings::stayInEditorAfterApply },
                    { "iCostMode",               &Settings::costMode },
                    { "bRequireSeamstone",       &Settings::requireSeamstone },
                    { "bCollectionOnly",         &Settings::collectionOnly },
                    { "bReplaceOnLookApply",     &Settings::replaceOnLookApply },
                    { "bCollectionShared",       &Settings::collectionShared },
                    { "bOutfitsShared",          &Settings::outfitsShared },
                    { "bDyeUnlocks",             &Settings::dyeUnlocks },
                    { "bDyeUnlocksShared",       &Settings::dyeUnlocksShared },
                    { "bRequireWornForStyles",   &Settings::requireWornForStyles },
                    { "bHideEquippedOnImport",   &Settings::hideEquippedOnImport },
                } },
                { "Tutorial", {
                    { "bEnabled",    &Settings::tutorialsOn },
                    { "bWelcome",    &Settings::tutorialWelcome },
                    { "bOutfits",    &Settings::tutorialOutfits },
                    { "bDye",        &Settings::tutorialDye },
                    { "bPresets",    &Settings::tutorialPresets },
                    { "bRules",      &Settings::tutorialRules },
                    { "bShape",      &Settings::tutorialShape },
                    { "bBodyStudio", &Settings::tutorialBodyStudio },
                    { "bOverlays",   &Settings::tutorialOverlays },
                    { "bLooks",      &Settings::tutorialLooks },
                    { "bClosing",    &Settings::tutorialClosing },
                } },
                { "Advanced", {
                    { "bSceneKick",     &Settings::sceneKick },
                    { "uSlotBlocklist", &Settings::slotBlocklist },
                } },
                { "Debug", {
                    { "bDumpBiped",             &Settings::dumpBiped },
                    { "bHairFaceDump",          &Settings::hairFaceDump },
                    { "bDyeCensus",             &Settings::dyeCensus },
                    { "bPrivateFaceTint",       &Settings::privateFaceTint },
                    { "bEyeDyeSpike",           &Settings::eyeDyeSpike },
                    { "sEyeDyeSpikeHex",        &Settings::eyeDyeSpikeHex },
                    { "bEyeDyeSkipRepick",      &Settings::eyeDyeSkipRepick },
                    { "bEyeDyeNegativeControl", &Settings::eyeDyeNegativeControl },
                    { "iDyeEyeCapPx",           &Settings::eyeDyeCapPx },
                    { "iDyeSpikeRung",          &Settings::dyeSpikeRung },
                    { "fDyeEnvScale",           &Settings::dyeEnvScale },
                    { "bDyeTintReflection",     &Settings::dyeTintReflection },
                    { "iDyeTextureBudgetMiB",   &Settings::dyeTextureBudgetMiB },
                    { "iDyePreviewCapPx",       &Settings::dyePreviewCapPx },
                    { "iDyeCommitCapPx",        &Settings::dyeCommitCapPx },
                    { "iDyeSettleMs",           &Settings::dyeSettleMs },
                    { "iOverlayBakeCapPx",      &Settings::overlayBakeCapPx },
                    { "iOverlayBakeCacheMiB",   &Settings::overlayBakeCacheMiB },
                    { "bPaintScrape",           &Settings::paintScrape },
                    { "bDyeEmissiveProbe",      &Settings::dyeEmissiveProbe },
                    { "iItemCardType",          &Settings::itemCardType },
                    { "iItemCardShape",         &Settings::itemCardShape },
                    { "sDiagnosePlugin",        &Settings::diagnosePlugin },
                } },
                { "Lore", {
                    { "iGoldPerSlot",           &Settings::goldPerSlot },
                    { "iDyeCost",               &Settings::dyeCost },
                    { "iGoldPerDye",            &Settings::goldPerDye },
                    { "iChargePerDye",          &Settings::chargePerDye },
                    { "iChargePerSlot",         &Settings::chargePerSlot },
                    { "iGoldPerLook",           &Settings::goldPerLook },
                    { "iChargePerLook",         &Settings::chargePerLook },
                    { "iGoldPerLooksMenu",      &Settings::goldPerLooksMenu },
                    { "iChargePerLooksMenu",    &Settings::chargePerLooksMenu },
                    { "sChargeSpendSound",      &Settings::chargeSpendSound },
                    { "sChargeFillSound",       &Settings::chargeFillSound },
                    { "sGoldSpendSound",        &Settings::goldSpendSound },
                    { "fEnchantingXpPerCharge", &Settings::enchantingXpPerCharge },
                    { "iSeamstoneCapacity",     &Settings::seamstoneCapacity },
                } },
                { "UI", {
                    { "fFontSize",          &Settings::menuFontSize },
                    { "fUiScale",           &Settings::uiScale },
                    { "bHoverPreview",      &Settings::hoverPreview },
                    { "bHoverPreviewCards", &Settings::hoverPreviewCards },
                    { "bPreviewGrid",       &Settings::previewGrid },
                    { "bBrowserShowClass",  &Settings::browserShowClass },
                    { "bBrowserShowPlugin", &Settings::browserShowPlugin },
                    { "bBrowserHideUnfit",  &Settings::browserHideUnfit },
                    { "fPreviewCardScale",  &Settings::previewCardScale },
                    { "bPreviewDiskCache",  &Settings::previewDiskCache },
                    { "iPreviewThumbPx",    &Settings::previewThumbPx },
                    { "iPreviewCacheMiB",   &Settings::previewCacheMiB },
                    { "bBodyFitFilter",     &Settings::bodyFitFilter },
                    { "bSfwBodyCards",      &Settings::sfwBodyCards },
                    { "bShowRaceMenuButton", &Settings::showRaceMenuButton },
                    { "bLockLayout",        &Settings::lockLayout },
                    { "fWidth",             &Settings::uiWidth },
                } },
                { "Scene", {
                    { "bSceneCompat",   &Settings::sceneCompat },
                    { "sSuspendEvents", &Settings::sceneSuspendEvents },
                    { "sResumeEvents",  &Settings::sceneResumeEvents },
                } },
                { "Undress", {
                    { "bFollowUndress", &Settings::followUndress },
                } },
                { "Physics", {
                    { "iBouncePercent", &Settings::cbpcBouncePercent },
                } },
                { "Compat", {
                    { "sSamMenuName",             &Settings::samMenuName },
                    { "bBlockInputWhileOpen",     &Settings::blockInputWhileOpen },
                    { "bCameraFrameTarget",       &Settings::cameraFrameTarget },
                    { "bReassertAppearance",      &Settings::reassertAppearance },
                    { "bKeepColoursAfterRebuild", &Settings::keepColoursAfterRebuild },
                    { "bGridInventoryHide",       &Settings::gridInventoryHide },
                    { "bLooksRaceMenu",           &Settings::looksRaceMenu },
                    { "bRestoreLostSculpt",       &Settings::restoreLostSculpt },
                } },
                { "Dye", {
                    { "bDyeKeepShine",          &Settings::dyeKeepShine },
                    { "bDyePbrOnPbrPath",       &Settings::dyePbrOnPbrPath },
                    { "bDyePbrPearl",           &Settings::dyePbrPearl },
                    { "fDyePbrPearlSheenMax",   &Settings::dyePbrPearlSheenMax },
                    { "bDyeReflective",         &Settings::dyeReflective },
                    { "bDyeSortByHue",          &Settings::dyeSortByHue },
                    { "sDyeBlend",              &Settings::dyeBlendName },
                    { "sDyePbrBlend",           &Settings::dyePbrBlendName },
                    { "bDyeUnlockCards",        &Settings::dyeUnlockCards },
                    { "fDyeCardDwell",          &Settings::dyeCardDwell },
                    { "iDyeCardMax",            &Settings::dyeCardMax },
                    { "sDyeCardSound",          &Settings::dyeCardSound },
                    { "iDyeCardBurst",          &Settings::dyeCardBurst },
                    { "bSeamstoneCharging",     &Settings::seamstoneCharging },
                    { "iDyeTickSeconds",        &Settings::dyeTickSeconds },
                    { "bEyeAdvancedColour",     &Settings::eyeAdvancedColour },
                    { "fDyeRampDiffuseLo",      &Settings::dyeRampDiffuseLo },
                    { "fDyeRampDiffuseHi",      &Settings::dyeRampDiffuseHi },
                    { "fDyeRampReflectionLo",   &Settings::dyeRampReflectionLo },
                    { "fDyeRampReflectionHi",   &Settings::dyeRampReflectionHi },
                    { "iDyeRampReflectionAxis", &Settings::dyeRampReflectionAxis },
                    { "fDyeRampSheen",          &Settings::dyeRampSheen },
                    { "bDyeRampSpectral",       &Settings::dyeRampSpectral },
                    { "bDyeRampAutoWindow",     &Settings::dyeRampAutoWindow },
                    { "fDyeRampAutoLo",         &Settings::dyeRampAutoLo },
                    { "fDyeRampAutoHi",         &Settings::dyeRampAutoHi },
                    { "fDyeEyeMaskLo",          &Settings::dyeEyeMaskLo },
                    { "fDyeEyeMaskHi",          &Settings::dyeEyeMaskHi },
                    { "fDyeEyeMaskBroad",       &Settings::dyeEyeMaskBroad },
                    { "fDyeMetalMaskFeather",   &Settings::dyeMetalMaskFeather },
                    { "fDyeMetalMaskGap",       &Settings::dyeMetalMaskGap },
                    { "fDyeEyeIrisRadius",      &Settings::dyeEyeIrisRadius },
                    { "fDyeEyeIrisSoft",        &Settings::dyeEyeIrisSoft },
                } },
                { "Requip", {
                    { "bRequipFlourish",     &Settings::requipFlourish },
                    { "bRequipAura",         &Settings::requipAura },
                    { "bRequipSoundOn",      &Settings::requipSoundOn },
                    { "sRequipSoundId",      &Settings::requipSoundId },
                    { "bRequipFlashAllGear", &Settings::requipFlashAll },
                    { "fRequipSpeed",        &Settings::requipSpeed },
                    { "sRequipColour",       &Settings::requipColour },
                    { "sRequipArtForm",      &Settings::requipArtForm },
                    { "sRequipSlotArtForm",  &Settings::requipSlotArtForm },
                    { "sRequipShaderForm",   &Settings::requipShaderForm },
                } },
                { "Overlays", {
                    { "bOverlayShowAllArt", &Settings::overlayShowAllArt },
                    { "bOverlayKeepOffset", &Settings::overlayKeepOffset },
                } },
                { "Targets", {
                    { "bEditOtherNpcs", &Settings::editOtherNpcs },
                } },
                { "Camera", {
                    { "bFramePart", &Settings::cameraFramePart },
                } },
                { "Rules", {
                    { "fHeartbeatSeconds", &Settings::heartbeatSeconds },
                    { "fMinDwellSeconds",  &Settings::minDwellSeconds },
                    { "fCastHoldSeconds",  &Settings::castHoldSeconds },
                } },
            };
            return tables;
        }

        const FUCK::INI::Fields<PagePolicy::Visibility> kPages{ "Pages", {
            { "bStyles",   &PagePolicy::Visibility::styles },
            { "bPresets",  &PagePolicy::Visibility::presets },
            { "bDye",      &PagePolicy::Visibility::dye },
            { "bRules",    &PagePolicy::Visibility::rules },
            { "bBodies",   &PagePolicy::Visibility::bodies },
            { "bShape",    &PagePolicy::Visibility::shape },
            { "bOverlays", &PagePolicy::Visibility::overlays },
            { "bLooks",    &PagePolicy::Visibility::looks },
        } };

        // The Bodies workbench is only offered by the Body Studio builds
        const Fields kBodyStudio{ "Debug", {
            { "bBodyStudioProof", &Settings::bodyStudioProof },
        } };

        void Read(const CSimpleIniA& a_ini, Settings& a_values, const Settings& a_defaults) {
            for (const auto& fields : AllFields()) {
                fields.Load(a_ini, a_values, a_defaults);
            }
            kPages.Load(a_ini, a_values.pages, a_defaults.pages);
            if constexpr (BuildChannel::kBodyStudio) {
                kBodyStudio.Load(a_ini, a_values, a_defaults);
            }
        }

        const Settings& Defaults() {
            static const Settings shipped = [] {
                Settings out;
                const Settings code;
                FUCK::PluginSettings{}.LoadDefaults([&](CSimpleIniA& a_ini) { Read(a_ini, out, code); });
                return out;
            }();
            return shipped;
        }
    }  // namespace

    Settings& Settings::GetSingleton() {
        static Settings instance;
        return instance;
    }

    void Settings::Load() {
        const Settings& d = Defaults();
        FUCK::PluginSettings{}.Load([&](CSimpleIniA& a_ini) { Read(a_ini, *this, d); });

        // Kept in range, as the files can be edited by hand
        costMode = CostModeFrom(static_cast<long>(costMode));
        enchantingXpPerCharge = std::max(enchantingXpPerCharge, 0.0f);
        uiScale = std::clamp(uiScale, kUiScaleMin, kUiScaleMax);
        previewCardScale = std::clamp(previewCardScale, kCardScaleMin, kCardScaleMax);
        uiWidth = std::max(uiWidth, 0.0f);
        cbpcBouncePercent = std::clamp(cbpcBouncePercent, 0, 100);
        requipSpeed = std::clamp(requipSpeed, 0.25f, 4.0f);
        for (auto member : { &Settings::sceneSuspendEvents, &Settings::sceneResumeEvents, &Settings::samMenuName }) {
            if ((this->*member).empty()) {
                this->*member = d.*member;
            }
        }
        if (PagePolicy::EnsureAtLeastOne(pages)) {
            spdlog::warn("Settings: every page was off, so Styles is back on.");
        }
        if constexpr (!BuildChannel::kBodyStudio) {
            bodyStudioProof = false;
        }
        spdlog::info("Settings loaded (iCostMode={}, bRequireSeamstone={}, bRequireWornForStyles={}, bDyeUnlocks={}).",
                     static_cast<long>(costMode), requireSeamstone, requireWornForStyles, dyeUnlocks);
    }

    void Settings::Save() {
        const Settings& d = Defaults();
        FUCK::PluginSettings{}.Save([&](CSimpleIniA& a_ini) {
            for (const auto& fields : AllFields()) {
                fields.Save(a_ini, *this, d);
            }
            kPages.Save(a_ini, pages, d.pages);
            if constexpr (BuildChannel::kBodyStudio) {
                kBodyStudio.Save(a_ini, *this, d);
            }
        });
    }
}  // namespace OS
