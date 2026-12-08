#pragma once
#include "PCH.h"

// OS::CostMode / CostModeFrom, split out so a test can reach them.
#include "CostMode.h"
#include "PagePolicy.h"  // Visibility: which pages the player asked for

#include <string>

namespace OS {
    // Runtime settings, kept in FLICK's Data\FUCKs\Fitting Room\settings.ini
    // with the player's changes in settings_user.ini.
    struct Settings {
        static constexpr float kUiScaleMin     = 0.5f;
        static constexpr float kUiScaleMax     = 0.8f;
        // Picture-card side in font-size units
        static constexpr float kCardScaleMin     = 1.5f;
        static constexpr float kCardScaleMax     = 14.0f;
        static constexpr float kCardScaleDefault = 5.0f;
        static constexpr float kUiScaleDefault = 0.63f;

        static Settings& GetSingleton();

        void Load();  // kDataLoaded
        void Save();  // on change from the settings UI

        bool enabled{ true };    // [General] bEnabled
        bool debugLog{ false };  // [General] bDebugLog - the working detail in the log too, set from the Setup tab
        bool menuHint{ true };   // [General] bMenuHint - the editor's key as a hint in the inventory and magic menus' bottom bars
        bool sceneKick{ true };  // [Advanced] bSceneKick - paused-menu render kick
        // The cost and the Seamstone requirement, split out of the old bLoreMode toggle, which is migrated into both on
        // load
        CostMode costMode{ CostMode::kFree };  // [General] iCostMode (was bUseGold)
        bool requireSeamstone{ false };
        bool collectionOnly{ true };  // [General] bCollectionOnly - browser shows owned looks
        // [General] bCollectionShared: looks found by any character are offered to all of them, through
        // collection-shared.json beside the INI
        bool collectionShared{ false };
        // [General] bOutfitsShared: a new character starts with the outfits in outfits.json instead of an empty list
        bool outfitsShared{ false };
        // [General] bDyeUnlocks: a colour has to be earned before it can be chosen
        bool dyeUnlocks{ true };

        // [General] bDyeUnlocksShared: colours earned on any character are offered to all of them, through one file
        // beside this INI
        bool dyeUnlocksShared{ false };

        // [General] bRequireWornForStyles: a style only renders when real gear is equipped under some part of it
        bool requireWornForStyles{ false };
        // A preset stages wholesale, so slots it does not name fall through to real worn gear and an import can arrive
        // wearing a helmet it does not contain
        bool hideEquippedOnImport{ true };  // [General] bHideEquippedOnImport
        // [General] bStayInEditorAfterApply: keep the editor open when a look is applied, re-staging it in place
        // instead of closing it
        bool stayInEditorAfterApply{ true };

        // What a look does not carry: leave it, or take it off
        bool replaceOnLookApply{ false };

        PagePolicy::Visibility pages{};  // [Pages] bStyles, bPresets, bDye, ...

        // Declining the tour turns this off rather than marking every tutorial seen
        bool tutorialsOn{ true };          // [Tutorial] bEnabled

        bool tutorialWelcome{ false };     // [Tutorial] bWelcome
        bool tutorialOutfits{ false };     // [Tutorial] bOutfits
        bool tutorialDye{ false };         // [Tutorial] bDye
        bool tutorialPresets{ false };     // [Tutorial] bPresets
        bool tutorialRules{ false };       // [Tutorial] bRules
        bool tutorialShape{ false };       // [Tutorial] bShape
        bool tutorialBodyStudio{ false };  // [Tutorial] bBodyStudio
        bool tutorialOverlays{ false };    // [Tutorial] bOverlays
        bool tutorialLooks{ false };       // [Tutorial] bLooks
        bool tutorialClosing{ false };     // [Tutorial] bClosing

        bool dumpBiped{ false };  // [Debug] bDumpBiped - biped dump logging
        // Development-channel-only kill switch for the disposable Body Studio ownership proof
        bool bodyStudioProof{ false };  // [Debug] bBodyStudioProof

        // Logs from inside NpcHair's PublishHead, on the game thread, which is what makes it safe to leave in: it
        // measures a pass that already runs rather than adding a traversal of its own
        bool hairFaceDump{ false };  // [Debug] bHairFaceDump - dump the face node each publish

        // Dye material census, temporary: delete with the Census block in OutfitDye.cpp
        bool dyeCensus{ false };  // [Debug] bDyeCensus - census the shapes the dye walk sees

        // [Debug] bPrivateFaceTint: after every face retint, and once a second for a face chargen left on the shared
        // tint render target, give the face its own copy of its tint composite
        bool privateFaceTint{ true };  // [Debug] bPrivateFaceTint

        // Eye dye spike, temporary: delete with SpikeEyeDye in OutfitDye.cpp
        bool        eyeDyeSpike{ false };            // [Debug] bEyeDyeSpike
        // Green, because the earlier test colours each looked like a failure
        std::string eyeDyeSpikeHex{ "00B000" };      // [Debug] sEyeDyeSpikeHex

        // The longest side a dyed eye texture may have, in pixels; 0 lets the install's own caps decide
        std::uint32_t eyeDyeCapPx{ 512 };            // [Debug] iDyeEyeCapPx

        // Negative control: run the whole swap with the texture store skipped
        bool eyeDyeNegativeControl{ false };         // [Debug] bEyeDyeNegativeControl

        // Swap the eye's material without asking the engine to rebuild the property's render pass list
        bool eyeDyeSkipRepick{ false };              // [Debug] bEyeDyeSkipRepick

        std::uint32_t dyeSpikeRung{ 0 };  // [Debug] iDyeSpikeRung

        float dyeEnvScale{ -1.0f };  // [Debug] fDyeEnvScale

        // Give the reflection the dye's colour by tinting the envmap mask rather than the cubemap
        bool dyeTintReflection{ false };  // [Debug] bDyeTintReflection

        // How much VRAM the tinted-texture cache may hold before it frees what nothing is rendering from
        std::uint32_t dyeTextureBudgetMiB{ 512 };  // [Debug] iDyeTextureBudgetMiB

        // The longest side a preview build may have, in pixels
        std::uint32_t dyePreviewCapPx{ 512 };  // [Debug] iDyePreviewCapPx

        // The longest side a committed build may have, in pixels
        std::uint32_t dyeCommitCapPx{ 0 };  // [Debug] iDyeCommitCapPx

        std::uint32_t dyeSettleMs{ 250 };  // [Debug] iDyeSettleMs

        // The longest side an overlay bake (the Position sliders on the Overlays page) may have, in pixels. 0 is the
        // source's own size
        std::uint32_t overlayBakeCapPx{ 2048 };  // [Debug] iOverlayBakeCapPx

        // How much textures\FittingRoom\baked may hold before the oldest bakes are deleted, in MiB. 0 never deletes
        std::uint32_t overlayBakeCacheMiB{ 1024 };  // [Debug] iOverlayBakeCacheMiB

        // The GPU diffuse dye spike

        // Rung 2's blocking question, and only that
        bool dyeEmissiveProbe{ false };  // [Debug] bDyeEmissiveProbe

        // [Debug] bPaintScrape: the PaintScrape wrap of RaceMenu's five RSM_Add*Paints functions
        bool paintScrape{ true };

        // [Dye] bSeamstoneCharging: charge the Seamstone from the inventory the way you recharge an enchanted weapon,
        // with a meter on its item card and T Charge opening the vanilla soul gem list
        bool seamstoneCharging{ true };  // [Dye] bSeamstoneCharging

        // What to claim the Seamstone card's "type" is, which decides how the card lays itself out and so whether a
        // charge meter is drawn at all
        std::int32_t itemCardType{ 2 };  // [Debug] iItemCardType

        // How much of a real enchanted weapon's card to imitate, so the skin's charge meter can be bisected from the
        // INI
        std::int32_t itemCardShape{ 2 };  // [Debug] iItemCardShape

        std::string diagnosePlugin{};

        std::uint32_t goldPerSlot{ 100 };    // [Lore] iGoldPerSlot
        std::uint32_t dyeCost{ 250 };        // [Lore] iDyeCost

        // What one changed dye channel costs on Apply
        std::uint32_t goldPerDye{ 0 };       // [Lore] iGoldPerDye
        std::uint32_t chargePerDye{ 50 };    // [Lore] iChargePerDye

        // One appearance dimension: a body preset, hair visibility, hair colour, hair style, eyes, or brows
        std::uint32_t goldPerLook{ 100 };    // [Lore] iGoldPerLook
        std::uint32_t chargePerLook{ 100 };  // [Lore] iChargePerLook

        // The door fee for the character editor itself (RaceMenu), taken once as it opens
        std::uint32_t goldPerLooksMenu{ 250 };    // [Lore] iGoldPerLooksMenu
        std::uint32_t chargePerLooksMenu{ 250 };  // [Lore] iChargePerLooksMenu

        // The two Seamstone cues, as sound-descriptor editor IDs
        std::string chargeSpendSound{ "UIEnchantingItemCreate" };  // [Lore] sChargeSpendSound
        std::string chargeFillSound{ "UIEnchantRecharge" };        // [Lore] sChargeFillSound

        std::string goldSpendSound{ "ITMGoldDown" };  // [Lore] sGoldSpendSound

        // Enchanting experience for putting a soul into the Seamstone, per point of charge that actually lands. 0 turns
        // it off
        static constexpr float kEnchantingXpDefault = 0.00006f;
        static_assert(kEnchantingXpDefault * 1000.0f * 900.0f < 514.0f,
                      "one common soul would train more than a whole level of "
                      "Enchanting at skill 20: the engine multiplies this rate "
                      "by AVEnchanting's UseMult of 900");
        float enchantingXpPerCharge{ kEnchantingXpDefault };  // [Lore] fEnchantingXpPerCharge

        // The charge economy, read only while costMode is kCharge
        std::uint32_t chargePerSlot{ 100 };  // [Lore] iChargePerSlot

        // What the stone holds when full
        std::uint32_t seamstoneCapacity{ 5000 };  // [Lore] iSeamstoneCapacity
        std::uint32_t slotBlocklist{ 0 };    // [Advanced] uSlotBlocklist
        float         menuFontSize{ 26.0f }; // [UI] fFontSize (px)
        float         uiScale{ kUiScaleDefault };  // [UI] fUiScale - complete editor scale
        bool          hoverPreview{ true };   // [UI] bHoverPreview - preview styles on hover
        bool          hoverPreviewCards{ false };
        // On, because without it a fresh install browsing weapons saw a two-column name table, and the only way to the
        // cards was a checkbox that hides while nothing is selected
        bool          previewGrid{ true };       // [UI] bPreviewGrid - weapon browser shows picture cards
        // The style browser's two optional columns and its unfit filter.
        // Persisted, so turning a column off keeps it off.
        bool          browserShowClass{ true };   // [UI] bBrowserShowClass
        bool          browserShowPlugin{ true };  // [UI] bBrowserShowPlugin
        bool          browserHideUnfit{ true };   // [UI] bBrowserHideUnfit
        float         previewCardScale{ kCardScaleDefault };  // [UI] fPreviewCardScale - card side in font-size units
        std::uint32_t previewThumbPx{ 256 };     // [UI] iPreviewThumbPx - thumbnail texture size
        bool          previewDiskCache{ true };  // [UI] bPreviewDiskCache - keep thumbnails between sessions
        std::uint32_t previewCacheMiB{ 512 };    // [UI] iPreviewCacheMiB - on-disk thumbnail budget
        // [UI] bBodyFitFilter: the body pickers offer only presets that suit the body this character actually wears
        bool          bodyFitFilter{ true };
        // [UI] bSfwBodyCards: body preview cards are built from the body mod's own covered slider set where one is
        // installed
        bool          sfwBodyCards{ true };
        bool          showRaceMenuButton{ true };
        bool          lockLayout{ false };    // [UI] bLockLayout - lock window size (gear unlocks the right edge)
        // The window's width in pixels once the player has dragged its right edge, or 0 for the computed default
        float         uiWidth{ 0.0f };        // [UI] fWidth - 0 = the computed default

        // [Scene] scene-framework coexistence (OStim, SexLab and the like): while a scene runs, suspend the transmog
        // override (the player shows real or undressed gear) and block the editor
        bool        sceneCompat{ true };  // [Scene] bSceneCompat
        // [Scene] sSuspendEvents
        std::string sceneSuspendEvents{
            "ostim_start,AnimationStarting,OutfitSlots_SuspendTransmog"
        };
        // [Scene] sResumeEvents
        std::string sceneResumeEvents{
            "ostim_end,AnimationEnding,AnimationEnd,OutfitSlots_ResumeTransmog"
        };

        bool followUndress{ true };  // [Undress] bFollowUndress

        // [Physics] How strongly a shown outfit's chest piece takes the breast bounce read off the worn armour
        int cbpcBouncePercent{ 100 };  // [Physics] iBouncePercent

        // [Compat] Screen Archer Menu integration: the registered menu name we treat as "SAM is open" (so the editor
        // hotkey works while posing)
        std::string samMenuName{ "ScreenArcherMenu" };  // [Compat] sSamMenuName

        // [Compat] While the editor is open, block all input from the game and other mods (Screen Archer Menu's scroll
        // to FOV, Wheeler's wheel) through the input-dispatch hook
        bool blockInputWhileOpen{ true };  // [Compat] bBlockInputWhileOpen

        // [Dye] bDyeReflective: whether paste and apply-a-scheme reach reflective channels (MapColoursToSlotSkipping)
        bool dyeReflective{ true };

        // ---- the requip transition ----

        // [Requip] bRequipFlourish: the whole transition, on or off
        bool requipFlourish{ true };

        // [Requip] bRequipAura: the borrowed magic effect that washes over the body during the transition
        bool requipAura{ true };

        // [Requip] bRequipSoundOn and sRequipSoundId: a magic sound of our own over the swap
        bool        requipSoundOn{ true };
        std::string requipSoundId{ "MAGMysticismSoulTrapCaptureShader" };

        // [Requip] bRequipFlashAllGear: whether the flourish lights everything worn or only the pieces that changed
        bool requipFlashAll{ true };

        // [Requip] fRequipSpeed: a multiplier over both halves of the curve
        float requipSpeed{ 1.0f };

        // [Requip] sRequipColour. The light the garments burn into, as "R,G,B"
        // in 0-255. Defaults to the Seamstone violet.
        std::string requipColour{ "150,90,220" };

        // [Requip] sRequipArtForm and sRequipShaderForm: where the aura comes from, as "Plugin.esm|0xFORMID"
        std::string requipArtForm{ "Skyrim.esm|0x000506D6" };
        // A shader can carry a looping sound, and it is not a subrecord
        std::string requipShaderForm{ "Skyrim.esm|0x00103129" };

        // [Requip] sRequipSlotArtForm: art played once per changed garment, hung on that garment's own node rather than
        // once on the actor
        std::string requipSlotArtForm{ "" };

        // [Dye] bDyeSortByHue: how the swatches are ordered inside a group
        bool dyeSortByHue{ true };

        // [Dye] bDyeKeepShine: dye by rewriting the diffuse on the GPU and leaving the material at its own feature, so
        // a reflective piece keeps its cubemap instead of going matte
        bool dyeKeepShine{ true };

        // ---- dyeing a True PBR shape without taking it off the PBR path ----
        bool dyePbrOnPbrPath{ true };

        // ---- a pearl's second colour on a True PBR piece ----
        bool dyePbrPearl{ true };

        // [Dye] fDyePbrPearlSheenMax: the most a pearl may lift a piece's fuzz weight to, at full strength
        float dyePbrPearlSheenMax{ 0.5f };

        // ---- telling the player a colour just unlocked ----
        bool dyeUnlockCards{ true };

        // [Dye] fDyeCardDwell. How long a card holds before it fades, in
        // seconds. Clamped to 2..20 where it is read.
        float dyeCardDwell{ 6.0f };

        std::int32_t dyeCardMax{ 5 };

        // [Dye] sDyeCardSound: played once when a batch of cards starts arriving
        std::string dyeCardSound{ "UIAlchemyLearnEffect" };

        // [Dye] iDyeCardBurst: past this many queued, the rest collapse into a single "and N more" tail
        std::int32_t dyeCardBurst{ 6 };

        std::int32_t dyeTickSeconds{ 30 };

        // ---- the two-stop ramp's luminance window ----
        float dyeRampDiffuseLo{ 0.00f };     // [Dye] fDyeRampDiffuseLo
        float dyeRampDiffuseHi{ 0.12f };     // [Dye] fDyeRampDiffuseHi
        // Broad, because the input here is an angular sweep already spread across 0 to 1
        float dyeRampReflectionLo{ 0.15f };  // [Dye] fDyeRampReflectionLo
        float dyeRampReflectionHi{ 0.85f };  // [Dye] fDyeRampReflectionHi

        std::uint32_t dyeRampReflectionAxis{ 0 };  // [Dye] iDyeRampReflectionAxis

        float dyeRampSheen{ 1.0f };  // [Dye] fDyeRampSheen

        // Whether a special dye travels round the colour wheel between its two stops instead of straight through RGB
        bool dyeRampSpectral{ true };  // [Dye] bDyeRampSpectral

        // The luminance window scales off each texture's own average instead of one absolute pair; off falls back to
        // the absolute keys
        bool  dyeRampAutoWindow{ true };  // [Dye] bDyeRampAutoWindow
        float dyeRampAutoLo{ 0.35f };     // [Dye] fDyeRampAutoLo (x mean)
        float dyeRampAutoHi{ 2.20f };     // [Dye] fDyeRampAutoHi (x mean)

        std::string dyeBlendName{ "softlight" };  // [Dye] sDyeBlend

        std::string dyePbrBlendName{ "multiply" };  // [Dye] sDyePbrBlend

        // Offer the eye's second colour, which is experimental
        bool eyeAdvancedColour{ false };          // [Dye] bEyeAdvancedColour

        float dyeEyeMaskLo{ 1.5f };  // [Dye] fDyeEyeMaskLo (x mean)
        float dyeEyeMaskHi{ 2.5f };  // [Dye] fDyeEyeMaskHi (x mean)

        float dyeEyeIrisRadius{ 0.24f };  // [Dye] fDyeEyeIrisRadius (x region)
        // The feather, as a fraction either side of the radius. An eye is a few
        // dozen pixels on screen and a hard edge reads as a ring.
        float dyeEyeIrisSoft{ 0.25f };  // [Dye] fDyeEyeIrisSoft
        // How much of the texture a mask has to cover before it is treated as an eye REGION rather than an iris
        float dyeEyeMaskBroad{ 0.25f };  // [Dye] fDyeEyeMaskBroad (coverage)

        float dyeMetalMaskFeather{ 0.5f };  // [Dye] fDyeMetalMaskFeather (x class gap)
        // The floor: a map whose two classes sit closer than this is one material and takes one side whole, by its mean
        float dyeMetalMaskGap{ 0.12f };  // [Dye] fDyeMetalMaskGap (absolute)

        [[nodiscard]] std::uint32_t EffectiveDyeRung() const {
            return dyeSpikeRung != 0 ? dyeSpikeRung : (dyeKeepShine ? 5u : 0u);
        }

        // Whether the reflection takes the dye's colour as well as the diffuse
        [[nodiscard]] bool TintsReflection() const {
            return dyeSpikeRung != 0 ? dyeTintReflection : dyeKeepShine;
        }

        // Have Show Player In Inventory show the follower being edited in the
        // player's place. Off leaves the camera on the player.
        bool cameraFrameTarget{ true };  // [Compat] bCameraFrameTarget

        // The camera frames the part being edited, the head for a helmet, the
        // feet for boots, and goes back to the whole shot with nothing picked
        bool cameraFramePart{ true };  // [Camera] bFramePart

        // [Compat] bReassertAppearance: put a look's head parts back after something else overwrites them
        bool reassertAppearance{ true };  // [Compat] bReassertAppearance

        // [Compat] bKeepColoursAfterRebuild: put the colours we painted back after the engine rebuilds a head over
        // them: the skin tone the mod holds and the hair colour an outfit drives
        bool keepColoursAfterRebuild{ true };  // [Compat] bKeepColoursAfterRebuild

        // [Compat] bLooksRaceMenu: whether applying a look may load its RaceMenu preset and switch race and sex, the
        // character and face steps in ProfilePlan
        bool looksRaceMenu{ true };  // [Compat] bLooksRaceMenu

        // [Compat] bGridInventoryHide: an experiment, written up at SuppressGridInventory in EditorWindow.cpp
        bool gridInventoryHide{ false };  // [Compat] bGridInventoryHide

        // [Compat] bRestoreLostSculpt: when a look's face lands without its sculpt, lay the look's own sculpt on from
        // its jslot
        bool restoreLostSculpt{ true };  // [Compat] bRestoreLostSculpt

        // [Overlays] Off switch for the Overlays picker's filter
        bool overlayShowAllArt{ false };  // [Overlays] bOverlayShowAllArt

        // [Overlays] Carry the Position transform across a change of art instead of resetting it
        bool overlayKeepOffset{ false };  // [Overlays] bOverlayKeepOffset

        // [Targets] Everyone loaded around the player in the "Editing:" roster, not only followers
        bool editOtherNpcs{ false };  // [Targets] bEditOtherNpcs

        // [Rules] Rules::RuleEngine tunables (auto-switching)
        float heartbeatSeconds{ 2.0f };  // [Rules] fHeartbeatSeconds

        // [Rules] fCastHoldSeconds: how long the "when casting" condition stays true after you stop casting
        float castHoldSeconds{ 2.0f };
        float minDwellSeconds{ 5.0f };   // [Rules] fMinDwellSeconds
    };
}  // namespace OS
