#include "EditorUI.h"

#include "AutoPresets.h"
#include "Collection.h"
#include "CrashGuard.h"
#include "DwellAck.h"    // the "you have looked at this" dwell, over DyePreview::Decide
#include "DyeGrid.h"
#include "DyeHistory.h"  // the hand-picked colours, captured on Apply
#include "DyePalette.h"
#include "DyePreview.h"       // the hover preview's debounce and teardown reasons
#include "DyePromotion.h"     // CanUseDye - the gate on choosing a colour
#include "DyeBlend.h"         // Choice, for the Special section's blend stepper
#include "DyeRamp.h"          // Mode, for the Special section's stepper
#include "MyDyes.h"           // the write side of the My Dyes pack
#include "PreviewCache.h"
#include "BodyMorphSource.h"
#include "BodyStudioLayout.h"  // the list width every page shares
#include "ControllerSupport.h"  // the pad bindings and their hint line
#include "PreviewCardUI.h"     // the grid's cards ask it for their pictures
#include "PreviewGrid.h"      // the grid's layout and paging arithmetic
#include "PresetScene.h"      // a preset's pieces merged into one scene
#include "WeaponPreview.h"    // the sheathed weapon-on-character preview
#include "Mannequin.h"        // a body card borrows its head, hands and feet
#include "BodyCardScene.h"    // one preset -> the scene that photographs it
#include "DyeRequirements.h"  // what a locked swatch says it takes
#include "DyeRules.h"
#include "DyeSchemes.h"
#include "DyeStatDeed.h"  // "stat:" tells a Skyrim counter from one of ours
#include "DyeStrength.h"  // the strength slider's byte <-> per cent conversion
#include "DyeTick.h"      // Poke: the deed just moved, so a pass runs as the editor closes
#include "DyeUnlocks.h"   // the "channelsDyed" deed, bumped on Apply
#include "DyeWorld.h"     // the tooltip's "yours is N" readings, gathered at open
#include "EditTargetLabel.h"
#include "EditorGate.h"
#include "PagePolicy.h"  // Wanted / Correction: which pages the player asked for
#include "EditorStyle.h"
#include "Favorites.h"
#include "FooterNotice.h"
#include "FsmpBridge.h"  // The physics decline tooltip asks it at draw time
#include "HairColor.h"
#include "HairStyle.h"
#include "HeadPart.h"  // eyes and brows ride the generalised player-side swap
#include "HeadShotPlan.h"  // what the camera frames while a head part is browsed
#include "NpcHair.h"   // the follower half; a different mechanism, not a scoping variant
#include "GameIcons.h"
#include "FUCK/IconsFontAwesome6.h"
#include "ScrollReset.h"
#include "SettingsUI.h"  // the gear popup shows the same panel as the FLICK sidebar
#include "EditorWindow.h"
#include "CameraFrame.h"    // the editor's camera, framing the part edited
#include "LoreModule.h"
#include "MenuStudioApi.h"  // keep a follower target visible through the bubble's culls
#include "MenuStudioCompat.h"  // repaint the strip tile's charge meter when the charge moves
#include "NodeTransformApi.h"  // whether the Shape page has anything on it to teach
#include "OverlayApi.h"        // and whether the Overlays page has
#include "OverlaysUI.h"        // layered textures on the character; every channel
#include "ProfilesUI.h"        // the Looks page (W2): saved whole-character profiles
#include "NpcAssignments.h"
#include "Persistence.h"  // the shared-file take, on every editor open
#include "NpcIdentity.h"
#include "ObodyApi.h"
#include "OutfitDye.h"
#include "OutfitSession.h"
#include "OutfitTabs.h"
#include "PresetPreviewPolicy.h"
#include "PresetStore.h"
#include "PresetTooltip.h"  // the Presets hover; it replaced the detail column
#include "REAugments.h"  // WeaponParentNodeName, for the weapon shot
#include "RuleStore.h"
#include "RulesUI.h"
#include "SeamstoneCharge.h"  // the price list; the charge itself is DyeUnlocks'
#include "Settings.h"
#include "ShapeUI.h"  // per-character node scales; ships on every channel
#include "SoulGems.h"  // what the stone is refilled with
#include "ShowcaseTabs.h"
#include "SlotClaims.h"
#include "SlotMask.h"
#include "StyleCatalog.h"
#include "StyleCoverage.h"
#include "StyleRef.h"
#include "Tutorial.h"  // the onboarding cards; drawn at window scope with the modals
#include "UndoRedoKeys.h"  // Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y, shared with every other page
#include "WeaponSlots.h"
#include "WorldWatch.h"

#if defined(FR_BODY_STUDIO)
#include "BodyMeshPath.h"
#include "BodyPresetStore.h"
#include "BodyMorphPlan.h"  // HasPushUpRecipe: the row exists only where the recipe does
#include "BodySlideCatalog.h"
#include "BodyStudioUI.h"
#include "BodyStudioProof.h"
#include "BodyWeight.h"
#include "DefaultBody.h"
#include "RaceMenuMorphApi.h"
#endif

#include "DefaultLook.h"
#include "HeadPartLadder.h"  // Choose, so the browser marks what the push wears
#include "FUCK/FUCK_ColorPalette.h"  // the Recent swatches
#include "FUCK/IconsFontAwesome6.h"  // the + on the add-outfit tab
#include "FuckCompat.h"  // FUCK:: wrapper + OS::ui:: bridges for the ImGui deltas

#include <imgui.h>
#include <imgui_internal.h>  // PushItemFlag(FUCK::ItemFlags::kNoNav) - one nav stop per slot row
#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <span>
#include <atomic>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Thread contract: Draw runs on the Present-hook (render) thread

namespace OS::EditorUI {
    namespace {
        enum class SlotRegion : std::uint8_t { kHead, kTorso, kArms, kLegs, kOther };

        struct SlotRow {
            std::uint32_t bit;
            const char* icon;   // Font Awesome glyph shown in place of the slot number
            const char*   label;  // English source (reference)
            const char*   key;    // translation key; shown via FUCK::Translate(row.key)
            SlotRegion    region;
        };

        constexpr SlotRow kSlots[] = {
            { 0, ICON_FA_MASK, "Head", "$MFR_Slot_Head", SlotRegion::kHead },
            { 1, ICON_FA_HELMET_SAFETY, "Helmet", "$MFR_Slot_Hair", SlotRegion::kHead },
            { 2, ICON_FA_SHIRT, "Body", "$MFR_Slot_Body", SlotRegion::kTorso },
            { 3, ICON_FA_MITTEN, "Hands", "$MFR_Slot_Hands", SlotRegion::kArms },
            { 4, ICON_FA_HAND_BACK_FIST, "Forearms", "$MFR_Slot_Forearms", SlotRegion::kArms },
            { 5, ICON_FA_GEM, "Amulet", "$MFR_Slot_Amulet", SlotRegion::kTorso },
            { 6, ICON_FA_RING, "Ring", "$MFR_Slot_Ring", SlotRegion::kArms },
            { 7, ICON_FA_SHOE_PRINTS, "Feet", "$MFR_Slot_Feet", SlotRegion::kLegs },
            { 8, ICON_FA_SOCKS, "Calves", "$MFR_Slot_Calves", SlotRegion::kLegs },
            // Shield's region is never read: the Weapons & Shields accordion
            // draws it by name and every region loop filters it out first.
            { 9, ICON_FA_SHIELD_HALVED, "Shield", "$MFR_Slot_Shield", SlotRegion::kOther },
            { 10, ICON_FA_FEATHER_POINTED, "Tail", "$MFR_Slot_Tail", SlotRegion::kOther },
            { 11, ICON_FA_USER, "Long Hair", "$MFR_Slot_LongHair", SlotRegion::kHead },
            { 12, ICON_FA_CROWN, "Circlet", "$MFR_Slot_Circlet", SlotRegion::kHead },
            { 13, ICON_FA_EAR_LISTEN, "Ears", "$MFR_Slot_Ears", SlotRegion::kHead },
            { 14, ICON_FA_FACE_SMILE, "Face / Mouth", "$MFR_Slot_Face", SlotRegion::kHead },
            { 15, ICON_FA_RIBBON, "Neck", "$MFR_Slot_Neck", SlotRegion::kTorso },
            { 16, ICON_FA_VEST, "Chest (outer)", "$MFR_Slot_ChestOuter", SlotRegion::kTorso },
            { 17, ICON_FA_PERSON_HIKING, "Back", "$MFR_Slot_Back", SlotRegion::kTorso },
            { 18, ICON_FA_BOX, "Misc", "$MFR_Slot_Misc", SlotRegion::kOther },
            { 19, ICON_FA_CUBE, "Pelvis (outer)", "$MFR_Slot_PelvisOuter", SlotRegion::kLegs },
            { 20, ICON_FA_SKULL, "Decapitated Head", "$MFR_Slot_DecapHead", SlotRegion::kOther },
            { 21, ICON_FA_SKULL_CROSSBONES, "Decapitate", "$MFR_Slot_Decapitate", SlotRegion::kOther },
            { 22, ICON_FA_CUBE, "Pelvis (under)", "$MFR_Slot_PelvisUnder", SlotRegion::kLegs },
            { 23, ICON_FA_CUBE, "Leg (right)", "$MFR_Slot_LegR", SlotRegion::kLegs },
            { 24, ICON_FA_CUBE, "Leg (left)", "$MFR_Slot_LegL", SlotRegion::kLegs },
            { 25, ICON_FA_FACE_SMILE, "Face (alt)", "$MFR_Slot_FaceAlt", SlotRegion::kHead },
            { 26, ICON_FA_SHIRT, "Chest (under)", "$MFR_Slot_ChestUnder", SlotRegion::kTorso },
            { 27, ICON_FA_CUBE, "Shoulder", "$MFR_Slot_Shoulder", SlotRegion::kTorso },
            { 28, ICON_FA_HAND_BACK_FIST, "Arm (left)", "$MFR_Slot_ArmL", SlotRegion::kArms },
            { 29, ICON_FA_HAND_BACK_FIST, "Arm (right)", "$MFR_Slot_ArmR", SlotRegion::kArms },
            { 30, ICON_FA_CUBES, "Misc 2", "$MFR_Slot_Misc2", SlotRegion::kOther },
            { 31, ICON_FA_WAND_MAGIC, "FX", "$MFR_Slot_FX", SlotRegion::kOther },
        };

        [[nodiscard]] std::uint32_t EditableHideMask() {
            const std::uint32_t forbidden =
                kNeverHideMask | Settings::GetSingleton().slotBlocklist;
            std::uint32_t bits = 0;
            for (const auto& row : kSlots) {
                if (!((forbidden >> row.bit) & 1u)) {
                    bits |= 1u << row.bit;
                }
            }
            return bits;
        }

        Outfit        g_staged;
        EditHistory   g_history;
        std::uint32_t g_selectedBit   = kBitBody;
        std::optional<WeaponClass> g_selectedWeapon;
        WeaponHand                 g_selectedWeaponHand = WeaponHand::Both;
        bool                       g_selectedHair = false;
        bool                       g_selectedBody = false;
        bool                       g_hideOutfit = false;
        bool                       g_hideOutfitBefore = false;  // as it was before a body page hid it, to put back on leaving
        bool                       g_autoHidden       = false;  // a body page hid it, rather than the player
        float                      g_hideOutfitX = 0.0f;      // where Hide Outfit starts, so the save state can sit left of it
        double                     g_savedAt     = -100.0;    // when the last change was saved, as Saved shows only a moment after
        bool                       g_showEmpty   = false;     // slots with nothing to pick listed too
        bool                       g_showMoreWeapons = false;
        bool                       g_selectionEmpty = true;
        std::string                g_bodyHoverName;
        std::string                g_bodyHoverPending;
        double                     g_bodyHoverPendingSince = 0.0;
        StyleRefKey                g_hairHoverKey;
        StyleRefKey                g_hairHoverPending;
        double                     g_hairHoverPendingSince = 0.0;
        // Enumerating hair walks every BGSHeadPart in the load order, so the
        // result is cached and rebuilt only when the subject changes.
        std::vector<HairStyle::Entry> g_hairStyles;
        std::vector<std::string>      g_hairSources;
        int                           g_hairSourceSel = -1;
        HeadPart::OfferKey            g_hairStylesFor{};
        struct HeadPartPane {
            std::vector<HeadPart::Entry> parts;
            HeadPart::OfferKey           partsFor{};
            std::vector<std::string>     sources;
            int                          sourceSel{ -1 };
            RE::BGSHeadPart*             hoverShown{ nullptr };
            RE::BGSHeadPart*             hoverPending{ nullptr };
            double                       hoverPendingSince{ 0.0 };
        };
        HeadPartPane g_eyesPane;
        HeadPartPane g_browsPane;
        HeadPartPane g_facialPane;
        std::map<HeadPart::Slot, HeadPartPane> g_slotPanes;
        bool         g_selectedEyes   = false;
        bool         g_selectedBrows  = false;
        bool         g_selectedFacial = false;

        std::optional<HeadPart::Slot> g_selectedSlot;

        [[nodiscard]] std::optional<HeadPart::Kind> SelectedHeadPartKind() {
            if (g_selectedHair) {
                return HeadPart::Kind::kHair;
            }
            if (g_selectedEyes) {
                return HeadPart::Kind::kEyes;
            }
            if (g_selectedBrows) {
                return HeadPart::Kind::kBrows;
            }
            if (g_selectedFacial) {
                return HeadPart::Kind::kFacialHair;
            }
            return std::nullopt;
        }

        [[nodiscard]] bool AnyHeadPartSelected() {
            return SelectedHeadPartKind().has_value();
        }

        [[nodiscard]] HeadShotPlan::Selection CurrentHeadSelection() {
            return { SelectedHeadPartKind(), g_selectedSlot };
        }

        [[nodiscard]] HeadPartPane* HeadPartPaneFor(HeadPart::Kind a_kind) {
            switch (a_kind) {
                case HeadPart::Kind::kHair:       return nullptr;
                case HeadPart::Kind::kEyes:       return &g_eyesPane;
                case HeadPart::Kind::kBrows:      return &g_browsPane;
                case HeadPart::Kind::kFacialHair: return &g_facialPane;
            }
            return nullptr;
        }

        [[nodiscard]] std::optional<HeadPartPlan::Reject> SkippedDefaultReason(
            RE::Actor* a_actor, HeadPart::Kind a_kind) {
            if (!a_actor) {
                return std::nullopt;
            }
            const auto key = DefaultLook::For(a_actor, DefaultLook::PartFor(a_kind));
            if (key.Empty()) {
                return std::nullopt;
            }
            auto* const dh = RE::TESDataHandler::GetSingleton();
            auto* const part =
                dh ? dh->LookupForm<RE::BGSHeadPart>(key.localFormID, key.modName)
                   : nullptr;
            if (!part) {
                return std::nullopt;  // a missing plugin is a different sentence
            }
            const auto why = HeadPart::WhyNotFor(a_actor, a_kind, part);
            if (!why || *why == HeadPartPlan::Reject::kNone) {
                return std::nullopt;
            }
            return why;
        }

        [[nodiscard]] PreviewGrid::SceneKind SceneKindFor(HeadPart::Kind a_kind) {
            switch (a_kind) {
                case HeadPart::Kind::kHair:       return PreviewGrid::SceneKind::kHair;
                case HeadPart::Kind::kEyes:       return PreviewGrid::SceneKind::kEyes;
                case HeadPart::Kind::kBrows:      return PreviewGrid::SceneKind::kBrows;
                case HeadPart::Kind::kFacialHair: return PreviewGrid::SceneKind::kFacialHair;
            }
            return PreviewGrid::SceneKind::kHair;  // unreachable, see StagedHeadPartKey
        }
        char          g_search[128]   = {};
        bool          g_dirty         = false;
        bool          g_favoritesOnly = false;  // browser filter: only starred looks (session-local)
        int           g_armorType     = -1;     // browser filter: -1 any, 0 light, 1 heavy, 2 clothing
        float         g_uiScale       = Settings::kUiScaleDefault;  // complete editor
        bool          g_hoverPreview  = true;   // preview a style just by hovering its row (from Settings)
        bool          g_hoverPreviewCards = false;  // the same for the card views (from Settings)
        StyleRefKey   g_hoverKey;               // style currently hover-previewed (empty = none)
        StyleRefKey   g_hoverPending;           // debounced hover candidate
        double        g_hoverPendingSince = 0.0;
        DwellAck<StyleRefKey> g_lookMarkDwell;
        [[nodiscard]] bool HoverPreviewOn() {
            return Settings::GetSingleton().previewGrid ? g_hoverPreviewCards
                                                        : g_hoverPreview;
        }

        std::uint32_t g_wornMask      = 0;      // worn-at-open, for empty-slot dimming
        std::uint32_t g_engineWeaponMask = 0;
        bool          g_shieldObjectFree = false;
        bool          g_shieldRowWas = false;
        std::uint32_t g_matchMask     = 0;      // slots with search hits (highlight)
        std::string   g_lastMatchQuery;
        bool          g_lastMatchCollected = true;
        int           g_lastMatchArmorType = -1;
        bool          g_lastMatchFavorites = false;
        bool          g_lastMatchHideUnfit = true;
        int           g_forceSelect = OutfitTabs::kNoForcedSelection;
        bool          g_renaming           = false;
        bool          g_justOpened         = false;  // suppress tab-activate on the open frame
        std::uint64_t g_gold               = 0;   // player gold at open (input is modal)

        std::uint64_t g_charge             = 0;

        std::vector<SoulGems::Held> g_soulGems;

        std::vector<std::string> g_bodyPresets;

        std::array<std::uint32_t, Outfit::kBitCount> g_stagedCoverage{};
        std::array<std::uint32_t, Outfit::kBitCount> g_stagedClaimCoverage{};
        SlotClaims                                   g_stagedClaims{};

        void RefreshStagedClaims() {
            g_stagedCoverage.fill(0);
            g_stagedClaimCoverage.fill(0);
            g_staged.ForEachStyle([&](std::uint32_t a_bit, const StyleRefKey& a_key) {
                auto* const armo             = StyleRef::Resolve(a_key);
                g_stagedCoverage[a_bit]      = StyleCoverageOf(armo);
                g_stagedClaimCoverage[a_bit] = StyleClaimCoverageOf(armo, a_bit);
            });
            g_stagedClaims = ComputeSlotClaims(g_staged.StyleMask(), g_stagedClaimCoverage);
        }

        std::uint32_t                                g_showcaseStyleMask = 0;
        std::array<std::uint32_t, Outfit::kBitCount> g_showcaseCoverage{};

        void RefreshShowcaseCoverage(const Outfit& a_tried) {
            g_showcaseCoverage.fill(0);
            g_showcaseStyleMask = a_tried.StyleMask();
            a_tried.ForEachStyle([&](std::uint32_t a_bit, const StyleRefKey& a_key) {
                g_showcaseCoverage[a_bit] = StyleCoverageOf(StyleRef::Resolve(a_key));
            });
        }

        struct PresetOwnership {
            int owned{ 0 };
            int total{ 0 };
            [[nodiscard]] bool Complete() const { return owned == total; }
        };

        [[nodiscard]] PresetOwnership OwnedPieces(const Outfit& a_outfit) {
            PresetOwnership   r;
            const auto&       catalog = StyleCatalog::GetSingleton();
            const auto        tally = [&](const StyleRefKey& a_key) {
                ++r.total;
                if (auto* f = StyleRef::ResolveAny(a_key);
                    f && catalog.IsLookCollected(f->GetFormID())) {
                    ++r.owned;
                }
            };
            a_outfit.ForEachStyle([&](std::uint32_t, const StyleRefKey& a_key) { tally(a_key); });
            a_outfit.ForEachWeaponStyle([&](WeaponClass, const StyleRefKey& a_key) { tally(a_key); });
            return r;
        }

        std::mutex      g_openOnMutex;
        RE::ActorHandle g_openOnActor;

        struct EditTarget {
            std::optional<NpcKey> npc;                       // nullopt == the player
            RE::ActorHandle       handle;                    // player / NPC handle; empty for "(away)"
            std::string           label;                     // dropdown display text (may carry " (away)" / " (far)")
            std::string           displayName;               // name only, no suffix (footer hints)
            bool                  loaded{ true };            // false == "(away)" (not currently high-process)
            bool                  inShot{ true };
            bool                  framed{ false };
            RE::TESRace*          race{ nullptr };           // for RefreshFitFor on switch
            int                   sexIdx{ RE::SEXES::kMale };// for RefreshFitFor on switch
            std::uint32_t         baseFormID{ 0 };
            Outfit                equippedPreview;           // live worn armor, mannequin only
        };

        EditTarget g_target;         // current target (default = player)
        int        g_targetIndex = 0;  // index into g_targetList of g_target

        OutfitLibrary g_targetLibrary;

        // The dropdown roster, built on the main thread at open (ForEachHighActor must not run on the FUCK present
        // thread)
        std::atomic<std::shared_ptr<const std::vector<EditTarget>>> g_targetList;

        std::atomic<bool> g_fitReady{ true };

        std::atomic<RE::TESRace*> g_autoPresetRace{ nullptr };
        std::atomic<int>          g_autoPresetSex{ -1 };
        std::atomic<bool>         g_autoPresetValid{ false };

        void RegenerateAutoPresetsFor(RE::TESRace* a_race, int a_sexIdx) {
            if (g_autoPresetValid.load(std::memory_order_acquire) &&
                g_autoPresetRace.load(std::memory_order_acquire) == a_race &&
                g_autoPresetSex.load(std::memory_order_acquire) == a_sexIdx) {
                return;
            }
            g_autoPresetRace.store(a_race, std::memory_order_release);
            g_autoPresetSex.store(a_sexIdx, std::memory_order_release);
            g_autoPresetValid.store(true, std::memory_order_release);
            AutoPresets::GetSingleton().Generate();
        }

        using PaneMode = OS::EditorGate::PaneMode;
        PaneMode    g_paneMode       = PaneMode::kStyles;
        bool        g_rulesModeApplied = false;
        int         g_pendingDelete  = -1;   // outfit index whose delete is being confirmed
        int         g_tabMenuOutfit  = -1;
        PaneMode    g_pendingPaneMode{ PaneMode::kStyles };
        const char* g_pendingPaneSound{ "UIMenuFocus" };
        bool        g_requestLeaveWarn{ false };
        bool        g_presetPickUnsaved{ false };
        bool        g_requestPresetLeave{ false };
        bool        g_presetLeaveCloses{ false };
        std::atomic<bool> g_closePresetPick{ false };
        std::string g_presetSavedName;
        // The outfit tab a click asked for while an uncommitted edit was in
        // hand, held until the player answers for it.
        int         g_pendingOutfitTab{ -1 };
        bool        g_requestOutfitWarn{ false };
        std::atomic<bool> g_closeWouldLose{ false };
        std::atomic<bool> g_closeUnaffordable{ false };
        bool              g_requestCloseWarn{ false };
        bool              g_closeForRaceMenu{ false };
        // The dye pane's scheme controls: the name being typed into Save, and
        // the row picked in the scheme list. Both session-local.
        std::string g_schemeName;
        int         g_schemeSel = -1;

        std::string g_myDyeName;
        std::string g_dyeMenuId;
        std::string g_dyeMenuName;
        bool        g_dyeMenuCustom{ false };
        bool        g_dyeMenuFavourite{ false };
        std::atomic<bool> g_paletteDirty{ false };
        DyeChannel g_dyeClipboard;
        bool       g_dyeClipboardSet = false;

        // A palette dye dragged onto a stripe, carried whole so its finish lands too
        constexpr const char* kDyeDragType = "MFR_DYE";
        static_assert(std::is_trivially_copyable_v<DyeChannel>, "a drag payload is copied as bytes");

        constexpr const char* kWeaponIcon[kWeaponClassCount] = {
            ICON_FA_SKULL_CROSSBONES,          // Sword: no blade glyph; closest is
                                     // the "lethal weapon" association of skull-crossbones
            ICON_FA_HAND_BACK_FIST,            // Dagger: the "hand weapon"/fist glyph
            ICON_FA_SKULL,           // WarAxe: the beheading sense (echoes the
                                     // existing Decapitate slot's use of the sibling glyph)
            ICON_FA_CUBE,            // Mace: no thematic glyph; the documented
                                     // generic fallback
            ICON_FA_CUBE,            // Greatsword: same, no thematic glyph
            ICON_FA_HAMMER,          // BattleaxeWarhammer: a literal hammer
            ICON_FA_BULLSEYE,        // Bow: an archery target
            ICON_FA_CROSSHAIRS,      // Crossbow: precision aim
            ICON_FA_WAND_MAGIC,           // Staff: a magic staff
            ICON_FA_LOCATION_ARROW,   // Arrows: an arrow shape
            ICON_FA_BOLT,            // Bolts: a lightning bolt, by wordplay
        };
        static_assert([] {
            for (auto glyph : kWeaponIcon) {
                if (!glyph || !*glyph) {
                    return false;
                }
            }
            return true;
        }(), "kWeaponIcon is missing a glyph for a WeaponClass");

        struct DyeSel {
            DyeTarget     target{ DyeTarget::kArmour };
            std::uint32_t bit{ 0 };                     // kArmour
            WeaponClass   cls{ WeaponClass::Sword };    // kWeapon
            WeaponHand    hand{ WeaponHand::Both };     // kWeapon
            std::uint32_t headSlot{ 0 };
            StyleRefKey   headPart;
            HeadGroup headGroup{ HeadGroup::kNone };
            bool          handSplit{ false };
            int           channel{ -1 };                // -1 = nothing selected

            [[nodiscard]] bool Valid() const { return channel >= 0; }
            friend bool operator==(const DyeSel&, const DyeSel&) = default;
        };
        DyeSel g_dyeSel;

        float           g_dyeSelFlash     = 0.0f;
        constexpr float kDyeSelFlashSecs  = 0.55f;
        float           g_dyeSelBlockH    = 0.0f;

        DyeFlash::Key g_charFlashKey{};
        bool          g_charFlashArmed = false;
        double        g_charFlashUntil = 0.0;
        double        g_charFlashStart = 0.0;
        int           g_charFlashPulses = DyeFlash::kBurstPulses;
        float         g_charFlashLastMult = -1.0f;
        double        g_charFlashNoteUntil = 0.0;

        bool          g_dyeHoverArmed = false;
        std::string   g_dyeHoverId;              // armed swatch id
        DyeFlash::Key g_dyeHoverKey{};           // armed stripe
        std::string   g_dyeHoverPendingId;
        DyeFlash::Key g_dyeHoverPendingKey{};
        double        g_dyeHoverPendingSince = 0.0;
        DwellAck<std::string> g_dyeMarkDwell;

        // A two-tone swatch's second colour: the half of a rounded square below its diagonal, fanned from the centre
        void DrawLowerRightHalf(const ImVec2& a_min, const ImVec2& a_max, float a_round, const ImVec4& a_col) {
            if (a_round < 0.5f) {
                FUCK::DrawTriangleFilled(ImVec2(a_max.x, a_min.y), a_max, ImVec2(a_min.x, a_max.y), a_col);
                return;
            }
            constexpr int   kSteps = 6;
            constexpr float kPi    = 3.14159265f;
            std::array<ImVec2, 3 * (kSteps + 1)> pts{};
            std::size_t n = 0;
            const auto arc = [&](ImVec2 a_centre, float a_from, float a_to) {
                for (int i = 0; i <= kSteps; ++i) {
                    const float t = a_from + (a_to - a_from) * static_cast<float>(i) / kSteps;
                    pts[n++] = ImVec2(a_centre.x + a_round * std::cos(t), a_centre.y + a_round * std::sin(t));
                }
            };
            arc(ImVec2(a_max.x - a_round, a_min.y + a_round), -kPi * 0.25f, 0.0f);
            arc(ImVec2(a_max.x - a_round, a_max.y - a_round), 0.0f, kPi * 0.5f);
            arc(ImVec2(a_min.x + a_round, a_max.y - a_round), kPi * 0.5f, kPi * 0.75f);
            const ImVec2 centre((a_min.x + a_max.x) * 0.5f, (a_min.y + a_max.y) * 0.5f);
            // Solid pieces underneath first, so the fan's soft seams sit on its own colour rather than the first one
            const float k = a_round * (1.0f - 0.70710678f);
            FUCK::DrawTriangleFilled(ImVec2(a_max.x - k, a_min.y + k), ImVec2(a_max.x - k, a_max.y - k), ImVec2(a_min.x + k, a_max.y - k), a_col);
            FUCK::DrawRectFilled(ImVec2(a_max.x - a_round, a_min.y + a_round), ImVec2(a_max.x, a_max.y - a_round), a_col);
            FUCK::DrawRectFilled(ImVec2(a_min.x + a_round, a_max.y - a_round), ImVec2(a_max.x - a_round, a_max.y), a_col);
            for (std::size_t i = 0; i + 1 < n; ++i) {
                FUCK::DrawTriangleFilled(centre, pts[i], pts[i + 1], a_col);
            }
        }

        // What a dragged dye shows beside the cursor: its swatch, then its name
        void DrawDragSwatch(const DyeChannel& a_c, const char* a_label) {
            const float  s = OS::ui::FontSize() * 1.6f;
            FUCK::Dummy(ImVec2(s, s));
            const ImVec2 mn    = FUCK::GetItemRectMin();
            const ImVec2 mx    = FUCK::GetItemRectMax();
            const float  round = std::clamp(OS::ui::FrameRounding(), 0.0f, s * 0.5f);
            OS::ui::RectFilled(mn, mx, OS::ui::Col(ImVec4{ a_c.r / 255.0f, a_c.g / 255.0f, a_c.b / 255.0f, 1.0f }),
                               round);
            if (a_c.secondSet) {
                DrawLowerRightHalf(mn, mx, round, ImVec4{ a_c.r2 / 255.0f, a_c.g2 / 255.0f, a_c.b2 / 255.0f, 1.0f });
            }
            FUCK::DrawRect(mn, mx, OS::ui::StyleColor(ImGuiCol_Border), round,
                           std::max(1.0f, FUCK::GetResolutionScale()));
            if (a_label && *a_label) {
                FUCK::SameLine();
                FUCK::SetCursorPosY(FUCK::GetCursorPos().y + (s - OS::ui::FontSize()) * 0.5f);
                FUCK::TextUnformatted(a_label);
            }
        }

        [[nodiscard]] ImVec4 DyeSwatchFill(ImVec4 a_base, bool a_hot, bool a_held,
                                           bool a_paintable, bool a_locked) {
            const auto shade = [](ImVec4 c, float mul) {
                c.x = std::min(c.x * mul, 1.0f);
                c.y = std::min(c.y * mul, 1.0f);
                c.z = std::min(c.z * mul, 1.0f);
                return c;
            };
            // A locked swatch does not brighten or press: a colour that lights up under the cursor is claiming it will
            // do something when clicked, and that one will not
            ImVec4 fill = a_locked  ? a_base
                          : a_held  ? shade(a_base, 0.85f)
                          : a_hot   ? shade(a_base, 1.15f)
                                    : a_base;
            if (!a_paintable) {
                fill.w *= 0.5f;
            }
            // Locked fades too but stays a recognisable colour: the point of
            // leaving it in the grid is seeing what is ahead of you.
            if (a_locked) {
                fill.w *= 0.45f;
            }
            return fill;
        }

        [[nodiscard]] std::string HeadPartStripeName(const DyeStripe& a_stripe) {
            auto slot = HeadPart::SlotName(a_stripe.headSlot);
            if (a_stripe.label.empty() || a_stripe.label == slot) {
                return slot;
            }
            return slot + ": " + a_stripe.label;
        }

        [[nodiscard]] bool CountsAsGarmentTile(DyeTarget a_target) {
            switch (a_target) {
                case DyeTarget::kArmour:
                case DyeTarget::kWeapon:
                    return true;
                case DyeTarget::kEyes:
                case DyeTarget::kHair:
                case DyeTarget::kHeadPart:
                    return false;
            }
            return true;  // unreachable while every case returns
        }

        // Does the selection point at this tile? Compares the key, never the
        // channel, so it answers "is this the selected tile".
        [[nodiscard]] bool DyeSelOnTile(const DyeTile& a_tile) {
            if (!g_dyeSel.Valid()) {
                return false;
            }
            if (a_tile.headGroup != HeadGroup::kNone) {
                return g_dyeSel.headGroup == a_tile.headGroup;
            }
            if (g_dyeSel.target != a_tile.target) {
                return false;
            }
            switch (a_tile.target) {
                case DyeTarget::kArmour:
                    return g_dyeSel.bit == a_tile.bit;
                case DyeTarget::kWeapon:
                    return g_dyeSel.cls == a_tile.weaponClass &&
                           g_dyeSel.hand == a_tile.weaponHand;
                case DyeTarget::kHeadPart:
                    return false;
                case DyeTarget::kEyes:
                case DyeTarget::kHair:
                    return true;
            }
            return false;  // unreachable while every case returns
        }

        [[nodiscard]] std::array<bool, kDyeChannelCount> SelectedReflectiveMask(
            const std::vector<DyeTile>& a_tiles) {
            for (const auto& t : a_tiles) {
                if (DyeSelOnTile(t)) {
                    return DyeGrid::ReflectiveMask(t);
                }
            }
            return {};
        }

        [[nodiscard]] std::array<bool, kDyeChannelCount> ArmourReflectiveMask(
            const std::vector<DyeTile>& a_tiles, std::uint32_t a_bit) {
            for (const auto& t : a_tiles) {
                if (t.target == DyeTarget::kArmour && t.bit == a_bit) {
                    return DyeGrid::ReflectiveMask(t);
                }
            }
            return {};
        }

        void Push();

        template <typename E>
        void DrawEnumStepperRow(const char* a_label, E* a_value,
                                const std::vector<std::string>& a_keys,
                                const std::vector<std::string>& a_blanks,
                                const char* a_tipKey, bool a_pushOnChange = true,
                                const std::vector<std::string>* a_valueTips = nullptr) {
            if (FUCK::EnumStepper(a_label, a_value, a_blanks, false) && a_pushOnChange) {
                Push();
            }
            const int cur = std::clamp(static_cast<int>(*a_value), 0,
                                       static_cast<int>(a_keys.size()) - 1);
            const char* text =
                FUCK::Translate(a_keys[static_cast<std::size_t>(cur)].c_str());
            const bool   hovered = FUCK::IsItemHovered();
            const ImVec2 mn      = FUCK::GetItemRectMin();
            const ImVec2 mx      = FUCK::GetItemRectMax();
            const ImVec2 sz      = FUCK::CalcTextSize(text);
            OS::ui::TextAt(ImVec2(std::floor(mn.x + (mx.x - mn.x - sz.x) * 0.5f),
                                  std::floor(mn.y + (mx.y - mn.y - sz.y) * 0.5f)),
                           OS::ui::Col(ImGuiCol_Text), text);
            if (hovered) {
                const char* tip =
                    a_valueTips && static_cast<std::size_t>(cur) < a_valueTips->size()
                        ? FUCK::Translate(
                              (*a_valueTips)[static_cast<std::size_t>(cur)].c_str())
                        : a_tipKey;
                if (tip) {
                    OS::ui::SetTooltipF(tip);
                }
            }
        }

        inline const std::vector<std::string> kHairKeys{ "$MFR_HairAuto", "$MFR_HairShow",
                                                         "$MFR_HairHide" };
        inline const std::vector<std::string> kORefitKeys{ "$MFR_BodyORefitDefault",
                                                           "$MFR_BodyORefitOn",
                                                           "$MFR_BodyORefitOff",
                                                           "$MFR_BodyORefitFollow" };
        inline const std::vector<std::string> kPushUpKeys{ "$MFR_BodyPushUpNone",
                                                          "$MFR_BodyPushUpSubtle",
                                                          "$MFR_BodyPushUpFull" };
        inline const std::vector<std::string> kHandKeys{ "$MFR_HandBoth", "$MFR_HandRight",
                                                         "$MFR_HandLeft" };
        inline const std::vector<std::string> kBlank3(3);
        inline const std::vector<std::string> kBlank4(4);
        inline const std::vector<std::string> kBlank6(6);
        inline const std::vector<std::string> kBlank7(7);

        [[nodiscard]] bool ArmourDimensionLive() {
            return !g_selectionEmpty && !g_selectedWeapon && !g_selectedBody &&
                   !AnyHeadPartSelected();
        }

        void ClearBrowseDimensions() {
            g_selectedWeapon     = std::nullopt;
            g_selectedHair       = false;
            g_selectedBody       = false;
            g_selectedEyes       = false;
            g_selectedBrows      = false;
            g_selectedFacial     = false;
            g_selectedSlot       = std::nullopt;
            g_selectedWeaponHand = WeaponHand::Both;
            g_selectionEmpty = false;
        }

        // A plugin's name for a tooltip, without .esp, .esm or .esl, as the extension says nothing a player needs
        [[nodiscard]] std::string PluginName(const std::string& a_file) {
            if (a_file.size() > 4) {
                std::string ext = a_file.substr(a_file.size() - 4);
                std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (ext == ".esp" || ext == ".esm" || ext == ".esl") {
                    return a_file.substr(0, a_file.size() - 4);
                }
            }
            return a_file;
        }

        struct ShotFocus {
            std::string node;
            float       closeness{ -1.0f };
            bool        attachment{ false };
            bool        sideView{ false };
        };

        [[nodiscard]] ShotFocus ShotFocusForRegion(SlotRegion a_region) {
            switch (a_region) {
                // Far enough back to see a helmet whole, and the hair round it
                case SlotRegion::kHead:
                    return { "NPC Head [Head]", 0.72f };
                case SlotRegion::kTorso:
                    return { "NPC Spine2 [Spn2]", 0.45f };
                case SlotRegion::kArms:
                    return { "NPC R Hand [RHnd]", 0.8f, false, true };
                case SlotRegion::kLegs:
                    return { "NPC L Calf [LClf]", 0.7f, false, true };
                case SlotRegion::kOther:
                    return {};
            }
            return {};
        }

        // Feet from the knee down to the soles, wider than the legs' framing, which cut boots off at the ankle
        [[nodiscard]] ShotFocus ShotFocusForRow(const SlotRow& a_row) {
            constexpr std::uint32_t kFeetBit = 7;  // biped slot 37
            if (a_row.bit == kFeetBit) {
                return { "NPC L Calf [LClf]", 0.46f, false, true };
            }
            return ShotFocusForRegion(a_row.region);
        }

        // Defined with the rest of the target plumbing further down; the shot
        // code is the first thing in the file that needs the actor.
        [[nodiscard]] RE::Actor* CurrentTargetActor();

        [[nodiscard]] ShotFocus WeaponShotFocus(WeaponClass a_class, WeaponHand a_hand) {
            std::string node =
                REAug::WeaponParentNodeName(CurrentTargetActor(), a_class, a_hand);
            if (node.empty()) {
                return {};
            }
            return ShotFocus{ std::move(node), 0.6f, /*attachment*/ true, /*sideView*/ true };
        }

        [[nodiscard]] ShotFocus CurrentShotFocus() {
            if (g_paneMode == PaneMode::kOverlays) {
                const char* node = OverlaysUI::ShotNode();
                if (!node || node[0] == '\0') {
                    return {};
                }
                return ShotFocus{ node, OverlaysUI::ShotCloseness() };
            }
            if (g_paneMode == PaneMode::kDye && g_dyeSel.Valid()) {
                switch (g_dyeSel.target) {
                    case DyeTarget::kEyes:
                    case DyeTarget::kHair:
                        return { "NPC Head [Head]", 0.72f };
                    case DyeTarget::kWeapon: {
                        const WeaponHand hand =
                            g_dyeSel.handSplit ? g_dyeSel.hand : WeaponHand::Both;
                        return WeaponShotFocus(g_dyeSel.cls, hand);
                    }
                    case DyeTarget::kArmour:
                        for (const auto& row : kSlots) {
                            if (row.bit == g_dyeSel.bit) {
                                return ShotFocusForRow(row);
                            }
                        }
                        break;
                    case DyeTarget::kHeadPart:
                        break;
                }
                return {};
            }
            if (const auto head = HeadShotPlan::ShotFor(CurrentHeadSelection()); head.Valid()) {
                return { head.node, head.closeness };
            }
            if (g_selectedBody) {
                return { "NPC Spine2 [Spn2]", 0.15f };
            }
            if (g_selectedWeapon) {
                return WeaponShotFocus(*g_selectedWeapon, g_selectedWeaponHand);
            }
            for (const auto& row : kSlots) {
                if (row.bit == g_selectedBit) {
                    return ShotFocusForRow(row);
                }
            }
            return {};
        }

        // The row describing a biped slot bit, or null for a bit kSlots does not
        // list.
        [[nodiscard]] const SlotRow* SlotRowFor(std::uint32_t a_bit) {
            for (const auto& row : kSlots) {
                if (row.bit == a_bit) {
                    return &row;
                }
            }
            return nullptr;
        }

        [[nodiscard]] std::optional<SlotRegion> CurrentFocusRegion() {
            if (g_paneMode == PaneMode::kDye && g_dyeSel.Valid()) {
                switch (g_dyeSel.target) {
                    case DyeTarget::kEyes:
                    case DyeTarget::kHair:
                        return SlotRegion::kHead;
                    case DyeTarget::kWeapon:
                        return SlotRegion::kArms;
                    case DyeTarget::kArmour:
                        for (const auto& row : kSlots) {
                            if (row.bit == g_dyeSel.bit) {
                                return row.region;
                            }
                        }
                        break;
                    case DyeTarget::kHeadPart:
                        break;
                }
                return std::nullopt;
            }
            if (AnyHeadPartSelected()) {
                return SlotRegion::kHead;
            }
            if (g_selectedBody) {
                return SlotRegion::kTorso;
            }
            if (g_selectedWeapon) {
                return SlotRegion::kArms;
            }
            if (g_selectionEmpty) {
                return std::nullopt;
            }
            for (const auto& row : kSlots) {
                if (row.bit == g_selectedBit) {
                    return row.region;
                }
            }
            return std::nullopt;
        }

        // The selection the camera last framed, so it moves on a change only
        std::string g_shotSelKey;
        // A weapon row picked before its slot holds a node is framed again once it does
        bool g_shotWeaponEmpty = false;

        // On the way to the Dye page while zoomed, the region that was framed,
        // so the pane opens on a piece of it rather than wherever it seeds
        std::atomic<int>  g_carryRegion{ -1 };      // SlotRegion, or -1 for nothing
        std::atomic<bool> g_carryPanned{ false };   // zoomed as the page changed
        std::atomic<bool> g_carryPending{ false };  // the arriving pane still to seed

        [[nodiscard]] std::string SelectionKey() {
            // Overlays keys on its selection: the styles selection underneath
            // is stale while this page is live.
            if (g_paneMode == PaneMode::kOverlays) {
                return OverlaysUI::ShotSelectionKey();
            }
            if (g_paneMode == PaneMode::kDye) {
                if (!g_dyeSel.Valid()) {
                    return "dye:none";
                }
                return "dye:" + std::to_string(static_cast<int>(g_dyeSel.target)) + ":" +
                       std::to_string(g_dyeSel.bit) + ":" +
                       std::to_string(static_cast<int>(g_dyeSel.cls)) + ":" +
                       std::to_string(static_cast<int>(g_dyeSel.hand));
            }
            if (g_selectionEmpty) {
                return "none";
            }
            if (const auto key = HeadShotPlan::KeyFor(CurrentHeadSelection()); !key.empty()) {
                return key;
            }
            if (g_selectedBody) {
                return "body";
            }
            if (g_selectedWeapon) {
                return "w" + std::to_string(static_cast<int>(*g_selectedWeapon)) + ":" +
                       std::to_string(static_cast<int>(g_selectedWeaponHand));
            }
            return "s" + std::to_string(g_selectedBit);
        }

        // The editor opens on SPII's shot, held until the selection changes, as
        // the page's default focus would otherwise move it as it opens
        void RequestWholeBodyShot() {
            g_shotSelKey      = SelectionKey();
            g_shotWeaponEmpty = false;
        }

        void RequestPageChangeShot(std::optional<SlotRegion> a_from, PaneMode a_to) {
            const bool zoomed = OS::CameraFrame::FramingPart();
            g_carryRegion.store(zoomed && a_from ? static_cast<int>(*a_from) : -1, std::memory_order_relaxed);
            g_carryPanned.store(zoomed, std::memory_order_relaxed);
            g_carryPending.store(a_to == PaneMode::kDye, std::memory_order_relaxed);
            g_shotSelKey = SelectionKey();
            g_shotWeaponEmpty = false;
            // Back to the whole body, unless the Dye page carries the part on
            if (!(zoomed && a_to == PaneMode::kDye)) {
                OS::CameraFrame::SetPart({}, 0.0f);
            }
        }

        // The arriving pane has picked its own default, which is taken as the
        // shot as it is, so only a pick of the player's moves the camera
        void ResolvePageShot() {
            g_carryPending.store(false, std::memory_order_relaxed);
            g_shotSelKey = SelectionKey();
            g_shotWeaponEmpty = false;
        }

        void ArmOverlayFlash(std::string a_node) {
            if (a_node.empty()) {
                return;
            }
            const bool            isPlayer = !g_target.npc.has_value();
            const RE::ActorHandle handle   = g_target.handle;
            g_charFlashArmed    = true;
            g_charFlashStart    = FUCK::GetTime();
            g_charFlashPulses   = DyeFlash::kSinglePulse;
            g_charFlashUntil    = g_charFlashStart + DyeFlash::kOnePulseSeconds;
            g_charFlashLastMult = -1.0f;
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([isPlayer, handle, node = std::move(a_node)] {
                    auto* const actor = isPlayer ? RE::PlayerCharacter::GetSingleton()
                                                 : handle.get().get();
                    OutfitDye::FlashNode(actor, node.c_str());
                });
            }
        }

        // The part of the character the selection is on, framed. On a change
        // only, so the player's own zoom isn't taken back each frame
        void UpdateShotFocus() {
            const std::string key = SelectionKey();
            const bool        retry = key == g_shotSelKey && g_shotWeaponEmpty && g_selectedWeapon;
            if ((key == g_shotSelKey && !retry) || g_carryPending.load(std::memory_order_relaxed)) {
                return;
            }
            const ShotFocus focus = CurrentShotFocus();
            if (retry && focus.node.empty()) {
                return;
            }
            g_shotSelKey = key;
            g_shotWeaponEmpty = g_selectedWeapon.has_value() && focus.node.empty();
            const float size = focus.node.empty() || focus.attachment
                                   ? 0.0f
                                   : std::clamp(140.0f * (1.0f - focus.closeness), 20.0f, 140.0f);
            OS::CameraFrame::SetPart(focus.node, size, focus.sideView);
        }

        void ReleaseShotFocus() {
            g_carryPending.store(false, std::memory_order_relaxed);
            g_carryRegion.store(-1, std::memory_order_relaxed);
            g_shotSelKey.clear();
        }

        [[nodiscard]] DyeSel DyeSelFor(const DyeTile& a_tile, const DyeStripe& a_stripe) {
            DyeSel sel;
            sel.target    = a_stripe.target;
            sel.bit       = a_tile.bit;
            sel.cls       = a_tile.weaponClass;
            sel.hand      = a_tile.weaponHand;
            sel.handSplit = a_tile.handSplit;
            sel.headSlot  = a_stripe.headSlot;
            sel.headPart  = a_stripe.headPart;
            sel.headGroup = a_tile.headGroup;
            sel.channel   = static_cast<int>(a_stripe.channel);
            return sel;
        }

        [[nodiscard]] bool SameStripe(const DyeSel& a_sel, const DyeTile& a_tile,
                                      const DyeStripe& a_stripe) {
            return a_sel.Valid() && a_sel == DyeSelFor(a_tile, a_stripe);
        }

        void SelectDyeStripe(const DyeTile& a_tile, const DyeStripe& a_stripe) {
            g_dyeSel = DyeSelFor(a_tile, a_stripe);
        }

        void EndCharFlash(DyeFlash::Teardown a_why) {
            if (!g_charFlashArmed) {
                return;
            }
            g_charFlashArmed = false;
            g_charFlashUntil = 0.0;
            spdlog::debug("DyeFlash: taking the stripe flash down, reason {}.",
                          static_cast<int>(a_why));
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] { OutfitDye::EndFlash(); });
            }
        }

        void EndDyeHoverPreview(DyePreview::Teardown a_why) {
            g_dyeHoverPendingId.clear();
            g_dyeHoverPendingKey = DyeFlash::Key{};
            if (!g_dyeHoverArmed) {
                return;
            }
            g_dyeHoverArmed = false;
            g_dyeHoverId.clear();
            g_dyeHoverKey = DyeFlash::Key{};
            spdlog::debug("DyePreview: editor clearing, reason {}", static_cast<int>(a_why));
            const bool            isPlayer = !g_target.npc.has_value();
            const RE::ActorHandle handle   = g_target.handle;
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([isPlayer, handle] {
                    OutfitDye::ClearDyePreview();
                    auto* const actor = isPlayer ? RE::PlayerCharacter::GetSingleton()
                                                 : handle.get().get();
                    if (actor) {
                        OutfitDye::QueueRepaint(actor->GetHandle());
                    }
                });
            }
        }

        void ReloadPaletteAfterMyDyes() {
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] {
                    const auto report =
                        DyePalette::Load(Settings::GetSingleton().dyeCost);
                    spdlog::info("MyDyes: palette reloaded, {} dye(s) from {} file(s).",
                                 report.dyesAccepted, report.filesScanned);
                    g_paletteDirty.store(true, std::memory_order_release);
                });
            }
        }

        void PumpCharFlash() {
            const double now = FUCK::GetTime();
            const auto   why =
                DyeFlash::Classify(g_charFlashArmed, true, true, false, now, g_charFlashUntil);
            if (DyeFlash::EndsIt(why)) {
                EndCharFlash(why);
                return;
            }
            if (why != DyeFlash::Teardown::kHold) {
                return;  // nothing armed
            }
            const float raw = DyeFlash::BurstMultAt(now - g_charFlashStart,
                                                    g_charFlashUntil - g_charFlashStart,
                                                    g_charFlashPulses);
            const float mult =
                std::round(raw * 64.0f / DyeFlash::kLitEmissiveMult) *
                (DyeFlash::kLitEmissiveMult / 64.0f);
            if (mult == g_charFlashLastMult) {
                return;
            }
            g_charFlashLastMult = mult;
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([mult] { OutfitDye::PulseFlash(mult); });
            }
        }

        [[nodiscard]] DyeChannel StagedDyeChannel(const DyeSel& a_sel) {
            if (!a_sel.Valid()) {
                return {};
            }
            const auto c = static_cast<std::size_t>(a_sel.channel);
            switch (a_sel.target) {
                case DyeTarget::kArmour:
                    return g_staged.DyeFor(a_sel.bit).channels[c];
                case DyeTarget::kWeapon:
                    return g_staged.ResolvedWeaponDyeFor(a_sel.cls, a_sel.hand).channels[c];
                case DyeTarget::kHeadPart:
                    return g_staged.HeadPartDyeFor(a_sel.headSlot, a_sel.headPart)
                        .channels[c];
                case DyeTarget::kHair:
                    return DyeChannel{ g_staged.hairTint.set, g_staged.hairTint.r,
                                       g_staged.hairTint.g, g_staged.hairTint.b };
                case DyeTarget::kEyes:
                    if (a_sel.channel == 0) {
                        DyeChannel iris{ g_staged.eyeTint.set, g_staged.eyeTint.r,
                                         g_staged.eyeTint.g, g_staged.eyeTint.b };
                        iris.blend = g_staged.eyeBlend;
                        return iris;
                    }
                    if (a_sel.channel == 1) {
                        DyeChannel white{ g_staged.scleraTint.set, g_staged.scleraTint.r,
                                          g_staged.scleraTint.g, g_staged.scleraTint.b };
                        white.blend = g_staged.eyeBlend;
                        return white;
                    }
                    if (a_sel.channel == 2) {
                        DyeChannel second{ g_staged.eyeTint2.set, g_staged.eyeTint2.r,
                                           g_staged.eyeTint2.g, g_staged.eyeTint2.b };
                        second.blend = g_staged.eyeBlend;
                        return second;
                    }
                    return {};
            }
            return {};  // unreachable while every case returns
        }

        void SetStagedDyeChannel(const DyeSel& a_sel, const DyeChannel& a_value) {
            if (!a_sel.Valid()) {
                return;
            }
            const auto ch = static_cast<DyeChannelId>(a_sel.channel);
            switch (a_sel.target) {
                case DyeTarget::kArmour:
                    g_staged.SetDye(a_sel.bit, ch, a_value);
                    break;
                case DyeTarget::kWeapon:
                    g_staged.SetWeaponDye(a_sel.cls, ch, a_value,
                                          a_sel.handSplit ? a_sel.hand : WeaponHand::Both);
                    break;
                case DyeTarget::kHair:
                    g_staged.hairTint.set = a_value.set;
                    g_staged.hairTint.r   = a_value.r;
                    g_staged.hairTint.g   = a_value.g;
                    g_staged.hairTint.b   = a_value.b;
                    break;
                case DyeTarget::kEyes:
                    if (a_sel.channel == 0) {
                        g_staged.eyeTint.set = a_value.set;
                        g_staged.eyeTint.r   = a_value.r;
                        g_staged.eyeTint.g   = a_value.g;
                        g_staged.eyeTint.b   = a_value.b;
                    } else if (a_sel.channel == 1) {
                        g_staged.scleraTint.set = a_value.set;
                        g_staged.scleraTint.r   = a_value.r;
                        g_staged.scleraTint.g   = a_value.g;
                        g_staged.scleraTint.b   = a_value.b;
                    } else if (a_sel.channel == 2) {
                        g_staged.eyeTint2.set = a_value.set;
                        g_staged.eyeTint2.r   = a_value.r;
                        g_staged.eyeTint2.g   = a_value.g;
                        g_staged.eyeTint2.b   = a_value.b;
                    }
                    if (a_value.blend != 0) {
                        g_staged.eyeBlend = a_value.blend;
                    }
                    break;
                case DyeTarget::kHeadPart:
                    g_staged.SetHeadPartDye(a_sel.headSlot, a_sel.headPart,
                                            static_cast<DyeChannelId>(a_sel.channel),
                                            a_value);
                    break;
            }
        }

        // Every colour on the selected tile, which is what Reset piece clears.
        void ClearStagedDyeTile(const DyeSel& a_sel) {
            if (!a_sel.Valid()) {
                return;
            }
            switch (a_sel.target) {
                case DyeTarget::kArmour:
                    g_staged.ClearDye(a_sel.bit);
                    break;
                case DyeTarget::kWeapon:
                    g_staged.ClearWeaponDye(
                        a_sel.cls, a_sel.handSplit ? a_sel.hand : WeaponHand::Both);
                    break;
                case DyeTarget::kHair:
                    g_staged.hairTint = HairTint{};
                    break;
                case DyeTarget::kEyes:
                    g_staged.eyeTint    = HairTint{};
                    g_staged.scleraTint = HairTint{};
                    g_staged.eyeTint2   = HairTint{};
                    g_staged.eyeBlend   = 0;
                    break;
                case DyeTarget::kHeadPart:
                    g_staged.ClearHeadPartDye(a_sel.headSlot, a_sel.headPart);
                    break;
            }
        }
        DyeChannel g_pendingPick{};
        std::vector<Dye> g_paletteCache;
        std::vector<DyeHistoryEntry> g_historyCache;
        std::atomic<bool>            g_historyDirty{ false };

        bool          g_dyeUnlocksOn    = true;   // Settings bDyeUnlocks, read at open
        bool          g_dyeRulesHealthy = false;  // false: no requirements
        DyeRuleSet    g_dyeRules;
        DyeWorldState g_dyeWorld;
        DyeUnlockSet  g_dyeUnlocked;
        // What each quest and location a rule names is actually called, so a locked swatch can say "Finish Hail
        // Sithis!" rather than "Finish a quest in Skyrim.esm"
        std::map<QuestRef, std::string> g_dyeRefNames;
        std::unordered_set<std::string> g_dyeUnreadable;

        bool g_dyeCloseSpecialFold = false;

        int         g_showcaseSel    = -1;   // index into this frame's Snapshot()
        int         g_showcaseHover  = -1;   // transiently previewed row, never a saved selection
        int         g_showcaseHoverPending = -1;
        double      g_showcaseHoverSince = 0.0;
        int         g_showcaseMenuPreset = -1;
        bool        g_showcaseMenuAsk    = false;
        ShowcaseTabs::State g_showcaseTabs;  // defaults to Discovered
        char        g_showcaseSearch[128] = {};
        std::string g_footNote;              // transient footer note (e.g. export path)
        double      g_footNoteUntil = 0.0;
        std::string g_pendingExportDelete;   // plain filename from the Exported source

        struct PresetCardScene {
            PreviewGrid::SceneIdentity id;
            std::size_t resolved{ 0 };
            std::size_t missing{ 0 };

            [[nodiscard]] bool Ok() const { return resolved != 0; }
        };
        PresetScene::CacheKey        g_presetSceneKey;
        std::vector<PresetCardScene> g_presetScenes;  // parallel to the frame's preset list

        // May-not-fit rows: muted blood red, readable on the near-black panel,
        // unmistakably "broken" next to parchment and gold.
        constexpr ImVec4 kUnfitText{ 0.80f, 0.34f, 0.27f, 1.0f };

        [[nodiscard]] std::string DyeChannelFallbackName(std::size_t a_channel) {
            static constexpr const char* kNamed[3] = {
                "$MFR_Dye_Primary", "$MFR_Dye_Secondary", "$MFR_Dye_Accent"
            };
            if (a_channel < 3) {
                return FUCK::Translate(kNamed[a_channel]);
            }
            char buf[64]{};
            std::snprintf(buf, sizeof(buf), "$MFR_Dye_PieceN"_T,
                          static_cast<int>(a_channel) + 1);
            return buf;
        }

        // Journal gold, for highlights on text and icons only: search hits, favourite stars, the new badge and the
        // Apply cost
        constexpr ImVec4 kGold{ 1.0f, 0.82f, 0.2f, 1.0f };

        constexpr ImVec4 kChargeCol{ 0.66f, 0.56f, 0.94f, 1.0f };

        constexpr ImVec4 kCoveredText{ 0.45f, 0.68f, 0.78f, 1.0f };

        // What the right pane shows before anything is picked. Defined beside
        // the other two browsers it stands in for.
        void DrawNoSelectionHint();
        void DrawCentredNotice(const std::vector<std::string>& a_paragraphs);
        void DrawHairTable();
        struct HeadPartDim;
        void DrawHeadPartTable(const HeadPartDim& a_dim);  // eyes, brows, and invented slots
        void DrawBodyTable();
        void DrawBodyFixedControls();
        void DrawHairFixedControls();

        void DrawHideOutfitButtonImpl();

        void RestoreStagedBody(RE::Actor* a_actor);

        void ForceBodyBaselineCapture(RE::Actor* a_actor);

        [[nodiscard]] inline StyleRefKey KeyOfHeadPart(RE::BGSHeadPart* a_part) {
            if (!a_part) {
                return {};
            }
            auto* const file = a_part->GetFile(0);
            if (!file) {
                return {};
            }
            return StyleRefKey{ std::string{ file->GetFilename() },
                                a_part->GetLocalFormID() };
        }

        void ApplyHairStyleTo(RE::Actor* a_actor, RE::BGSHeadPart* a_part);
        void RestoreHairStyleOf(RE::Actor* a_actor);

        inline void RestoreStagedHairStyle(RE::Actor* a_actor) {
            if (!a_actor) {
                return;
            }
            if (g_staged.hairStyle.Empty()) {
                RestoreHairStyleOf(a_actor);
                return;
            }
            auto* const dh = RE::TESDataHandler::GetSingleton();
            auto* const part =
                dh ? dh->LookupForm<RE::BGSHeadPart>(g_staged.hairStyle.localFormID,
                                                     g_staged.hairStyle.modName)
                   : nullptr;
            if (part) {
                ApplyHairStyleTo(a_actor, part);
            } else {
                RestoreHairStyleOf(a_actor);
            }
        }

        [[nodiscard]] inline RE::BGSHeadPart* StagedHairStylePart() {
            if (g_staged.hairStyle.Empty()) {
                return nullptr;
            }
            auto* const dh = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupForm<RE::BGSHeadPart>(g_staged.hairStyle.localFormID,
                                                        g_staged.hairStyle.modName)
                      : nullptr;
        }

        [[nodiscard]] inline StyleRefKey& StagedHeadPartKey(HeadPart::Kind a_kind) {
            switch (a_kind) {
                case HeadPart::Kind::kHair:       return g_staged.hairStyle;
                case HeadPart::Kind::kEyes:       return g_staged.eyes;
                case HeadPart::Kind::kBrows:      return g_staged.brows;
                case HeadPart::Kind::kFacialHair: return g_staged.facialHair;
            }
            return g_staged.hairStyle;
        }

        [[nodiscard]] inline RE::BGSHeadPart* StagedHeadPart(HeadPart::Kind a_kind) {
            const auto& key = StagedHeadPartKey(a_kind);
            if (key.Empty()) {
                return nullptr;
            }
            auto* const dh = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupForm<RE::BGSHeadPart>(key.localFormID, key.modName)
                      : nullptr;
        }

        inline void RestoreStagedHeadPart(RE::Actor* a_actor, HeadPart::Kind a_kind) {
            if (!a_actor) {
                return;
            }
            if (auto* const part = StagedHeadPart(a_kind)) {
                HeadPart::Apply(a_actor, a_kind, part);
            } else {
                HeadPart::Restore(a_actor, a_kind);
            }
        }

        [[nodiscard]] inline bool CanEditHeadPartKind(RE::Actor* a_actor, HeadPart::Kind a_kind) {
            if (!a_actor) {
                return false;
            }
            return HeadPart::CanEdit(a_actor) || NpcHair::Handles(a_kind);
        }

        // Whether this (actor, kind) goes through NpcHair rather than HeadPart.
        [[nodiscard]] inline bool NpcHeadPartRoute(RE::Actor* a_actor, HeadPart::Kind a_kind) {
            return a_actor && !HeadPart::CanEdit(a_actor) && NpcHair::Handles(a_kind);
        }

        // The follower twin of RestoreStagedHeadPart: staged part on, else her
        // own back. Same shape RestoreStagedHairStyle takes for her hair.
        inline void RestoreStagedNpcHeadPart(RE::Actor* a_actor, HeadPart::Kind a_kind) {
            if (!a_actor) {
                return;
            }
            if (auto* const part = StagedHeadPart(a_kind)) {
                NpcHair::Apply(a_actor, part);
            } else {
                NpcHair::Restore(a_actor, a_kind);
            }
        }

        [[nodiscard]] inline RE::BGSHeadPart* ResolveStyleRefHeadPart(const StyleRefKey& a_key) {
            if (a_key.Empty()) {
                return nullptr;
            }
            auto* const dh = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupForm<RE::BGSHeadPart>(a_key.localFormID, a_key.modName)
                      : nullptr;
        }

        [[nodiscard]] inline std::string ElideToWidth(const std::string& a_text, float a_w,
                                                      bool& a_cut) {
            a_cut = false;
            if (a_text.empty() || a_w <= 0.0f ||
                FUCK::CalcTextSize(a_text.c_str()).x <= a_w) {
                return a_text;
            }
            a_cut                         = true;
            static constexpr char kDots[] = "...";
            const float           dotsW   = FUCK::CalcTextSize(kDots).x;
            if (dotsW > a_w) {
                return {};  // narrower than the marker; anything here clips anyway
            }
            const auto snap = [&](std::size_t i) {
                while (i > 0 && (static_cast<unsigned char>(a_text[i]) & 0xC0) == 0x80) {
                    --i;
                }
                return i;
            };
            const auto nextCp = [&](std::size_t i) {
                for (++i; i < a_text.size() &&
                          (static_cast<unsigned char>(a_text[i]) & 0xC0) == 0x80;
                     ++i) {
                }
                return i;
            };
            std::size_t lo = 0;
            std::size_t hi = a_text.size();
            for (;;) {
                std::size_t mid = snap((lo + hi) / 2);
                if (mid <= lo) {
                    mid = nextCp(lo);  // no boundary strictly between the bounds
                }
                if (mid >= hi) {
                    break;
                }
                if (FUCK::CalcTextSize(a_text.c_str(), a_text.c_str() + mid).x + dotsW <= a_w) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
            return a_text.substr(0, lo) + kDots;
        }

        inline constexpr float kElideTailShare = 0.45f;

        [[nodiscard]] inline std::string ElideMiddleToWidth(const std::string& a_text,
                                                            float a_w, bool& a_cut) {
            a_cut = false;
            if (a_text.empty() || a_w <= 0.0f ||
                FUCK::CalcTextSize(a_text.c_str()).x <= a_w) {
                return a_text;
            }
            static constexpr char kDots[] = "...";
            const float           dotsW   = FUCK::CalcTextSize(kDots).x;
            if (dotsW > a_w) {
                return ElideToWidth(a_text, a_w, a_cut);
            }
            const char* const b      = a_text.c_str();
            const std::size_t n      = a_text.size();
            const float       budget = a_w - dotsW;
            const auto boundary = [&](std::size_t i) {
                return i >= n || (static_cast<unsigned char>(a_text[i]) & 0xC0) != 0x80;
            };
            const auto snapBack = [&](std::size_t i) {
                while (i > 0 && !boundary(i)) {
                    --i;
                }
                return i;
            };
            std::size_t tLo = 0;  // may not fit
            std::size_t tHi = n;  // fits, being empty
            while (tLo + 1 < tHi) {
                const std::size_t mid = snapBack((tLo + tHi) / 2);
                if (mid <= tLo) {
                    break;
                }
                if (FUCK::CalcTextSize(b + mid, b + n).x <= budget * kElideTailShare) {
                    tHi = mid;
                } else {
                    tLo = mid;
                }
            }
            const std::size_t tail  = tHi;
            const float       tailW = FUCK::CalcTextSize(b + tail, b + n).x;
            // Then the head takes everything the tail did not.
            std::size_t hLo = 0;
            std::size_t hHi = tail;
            while (hLo + 1 < hHi) {
                const std::size_t mid = snapBack((hLo + hHi) / 2);
                if (mid <= hLo) {
                    break;
                }
                if (FUCK::CalcTextSize(b, b + mid).x + tailW <= budget) {
                    hLo = mid;
                } else {
                    hHi = mid;
                }
            }
            if (hLo == 0 || tail >= n || hLo >= tail) {
                // Nothing worth keeping at one end, so this is the plain cut.
                return ElideToWidth(a_text, a_w, a_cut);
            }
            a_cut = true;
            return a_text.substr(0, hLo) + kDots + a_text.substr(tail);
        }

        struct PluginFilterLabels {
            std::vector<std::string> text;
            std::vector<const char*> ptrs;
            float                    width{ 0.0f };
        };

        [[nodiscard]] inline PluginFilterLabels BuildPluginFilterLabels(
            const std::vector<std::string>& a_sources, float a_width) {
            PluginFilterLabels out;
            out.text.reserve(a_sources.size() + 1);
            out.text.emplace_back("$MFR_HairSourceAll"_T);
            for (const auto& s : a_sources) {
                out.text.push_back(s);
            }
            out.width = a_width;
            // What ImGui spends around the text: the frame padding on each side
            // plus the arrow button, which is one frame height square.
            const float furniture =
                OS::ui::FramePadding().x * 2.0f + FUCK::GetFrameHeight();
            const float textW = out.width - furniture;
            for (auto& t : out.text) {
                bool cut = false;
                t        = ElideMiddleToWidth(t, textW, cut);
            }
            out.ptrs.reserve(out.text.size());
            for (const auto& t : out.text) {
                out.ptrs.push_back(t.c_str());
            }
            return out;
        }

        [[nodiscard]] inline float FilterRowSpare() {
            const float square   = FUCK::GetFrameHeight() + OS::ui::ItemSpacing().x;
            const float reserved = (SelectedHeadPartKind().has_value() ? square : 0.0f) +
                                   square + OS::ui::FramePadding().x;
            return FUCK::GetContentRegionAvail().x - reserved;
        }

        inline constexpr float kFilterComboEm = 10.0f;

        [[nodiscard]] inline float FilterComboWidth() {
            const float want   = OS::ui::FontSize() * kFilterComboEm;
            const float floorW = OS::ui::FontSize() * 6.5f;
            return std::max(floorW, std::min(want, FilterRowSpare()));
        }

        [[nodiscard]] inline std::string PluginFilterTip(
            const char* a_base, const std::vector<std::string>& a_sources, int a_sel,
            const PluginFilterLabels& a_labels) {
            std::string tip = a_base ? a_base : "";
            if (a_sel < 0 || a_sel >= static_cast<int>(a_sources.size())) {
                return tip;
            }
            const auto row = static_cast<std::size_t>(a_sel) + 1;  // "All" is row 0
            if (row < a_labels.text.size() && a_labels.text[row] != a_sources[a_sel]) {
                tip += "\n";
                tip += a_sources[static_cast<std::size_t>(a_sel)];
            }
            return tip;
        }

        struct DefaultMark {
            RE::BGSHeadPart* part{ nullptr };  // null when they have no default
            bool             worn{ false };    // the ladder chose it
        };

        [[nodiscard]] inline DefaultMark DefaultMarkFor(RE::Actor*         a_actor,
                                                        HeadPart::Kind     a_kind,
                                                        const StyleRefKey& a_stagedKey) {
            DefaultMark out;
            if (!a_actor) {
                return out;
            }
            out.part = ResolveStyleRefHeadPart(
                DefaultLook::For(a_actor, DefaultLook::PartFor(a_kind)));
            auto* const outfitPart = ResolveStyleRefHeadPart(a_stagedKey);
            out.worn =
                HeadPartLadder::Choose(
                    { outfitPart != nullptr,
                      outfitPart != nullptr &&
                          HeadPart::IsValidFor(a_actor, a_kind, outfitPart),
                      out.part != nullptr,
                      out.part != nullptr &&
                          HeadPart::IsValidFor(a_actor, a_kind, out.part) })
                    .wear == HeadPartLadder::Wear::kDefault;
            return out;
        }

        [[nodiscard]] inline DefaultMark DefaultMarkForSlot(RE::Actor*         a_actor,
                                                            HeadPart::Slot     a_slot,
                                                            const StyleRefKey& a_stagedKey) {
            DefaultMark out;
            if (!a_actor) {
                return out;
            }
            out.part = ResolveStyleRefHeadPart(DefaultLook::ForSlot(a_actor, a_slot));
            out.worn = a_stagedKey.Empty() && out.part != nullptr &&
                       HeadPart::IsValidForSlot(a_actor, a_slot, out.part);
            return out;
        }

        inline void RestoreStagedHeadPartSlot(RE::Actor* a_actor, HeadPart::Slot a_slot) {
            if (!a_actor) {
                return;
            }
            if (auto* const part = ResolveStyleRefHeadPart(g_staged.CustomHeadPart(a_slot))) {
                HeadPart::ApplySlot(a_actor, a_slot, part);
            } else {
                HeadPart::RestoreSlot(a_actor, a_slot);
            }
        }

        // Case-insensitive substring find, for the in-row match highlight.
        std::size_t FindCI(std::string_view a_hay, std::string_view a_needle) {
            if (a_needle.empty() || a_needle.size() > a_hay.size()) {
                return std::string_view::npos;
            }
            const auto lower = [](char a_c) {
                return std::tolower(static_cast<unsigned char>(a_c));
            };
            for (std::size_t i = 0; i + a_needle.size() <= a_hay.size(); ++i) {
                std::size_t j = 0;
                while (j < a_needle.size() && lower(a_hay[i + j]) == lower(a_needle[j])) {
                    ++j;
                }
                if (j == a_needle.size()) {
                    return i;
                }
            }
            return std::string_view::npos;
        }

        bool HeadListEntryPasses(const HeadPart::Entry&          a_entry,
                                 int                             a_sourceSel,
                                 const std::vector<std::string>& a_sources) {
            if (g_favoritesOnly && !Favorites::IsFavorite(KeyOfHeadPart(a_entry.part))) {
                return false;
            }
            if (a_sourceSel >= 0 && a_sourceSel < static_cast<int>(a_sources.size()) &&
                a_entry.source != a_sources[static_cast<std::size_t>(a_sourceSel)]) {
                return false;
            }
            return g_search[0] == '\0' ||
                   FindCI(a_entry.name, g_search) != std::string_view::npos ||
                   FindCI(a_entry.source, g_search) != std::string_view::npos;
        }

        bool HeadListHasSearchHit(const std::vector<HeadPart::Entry>& a_entries,
                                  int                                 a_sourceSel,
                                  const std::vector<std::string>&     a_sources) {
            if (g_search[0] == '\0') {
                return false;
            }
            return std::ranges::any_of(a_entries, [&](const HeadPart::Entry& a_e) {
                return HeadListEntryPasses(a_e, a_sourceSel, a_sources);
            });
        }

        bool BodyNamePasses(std::string_view a_name, std::string_view a_favoriteKey) {
            if (g_favoritesOnly &&
                !Favorites::IsFavoriteLine(Favorites::BodyKey(a_favoriteKey))) {
                return false;
            }
            return g_search[0] == '\0' || FindCI(a_name, g_search) != std::string_view::npos;
        }

        void DrawStyleSearchBar() {
            FUCK::SetNextItemWidth(-OS::ui::EdgeClearance());
            FUCK::FilterBox("##search", nullptr, g_search, sizeof(g_search));
            FUCK::Spacing();
        }

#if defined(FR_BODY_STUDIO)
        std::string g_builtBodyMesh;

        struct BodyFitFilter {
            BuiltBody   built;
            bool        active{ false };
            std::size_t hidden{ 0 };
        };

        struct BodyFitFilterCache {
            bool          valid{ false };
            std::uint64_t generation{ 0 };
            std::string   mesh;
            std::size_t   customCount{ 0 };
            bool          female{ false };
            BodyFitFilter value;
        };
        BodyFitFilterCache g_bodyFitCache;

        const BodyFitFilter g_bodyFitOff;

        const BodyFitFilter& BodyFitFilterNow(const BodySlideCatalogSnapshot* a_catalog,
                                              const std::vector<BodyPreset>&  a_custom) {
            if (!Settings::GetSingleton().bodyFitFilter) {
                return g_bodyFitOff;
            }
            const std::uint64_t generation  = a_catalog ? a_catalog->generation : 0ull;
            const bool          actorFemale = g_target.sexIdx == RE::SEXES::kFemale;
            if (g_bodyFitCache.valid && g_bodyFitCache.generation == generation &&
                g_bodyFitCache.female == actorFemale &&
                g_bodyFitCache.customCount == a_custom.size() &&
                g_bodyFitCache.mesh == g_builtBodyMesh) {
                return g_bodyFitCache.value;
            }
            g_bodyFitCache.valid       = true;
            g_bodyFitCache.generation  = generation;
            g_bodyFitCache.female      = actorFemale;
            g_bodyFitCache.customCount = a_custom.size();
            g_bodyFitCache.mesh        = g_builtBodyMesh;
            g_bodyFitCache.value       = {};

            auto& out         = g_bodyFitCache.value;
            out.built.meshKey = g_builtBodyMesh;
            if (a_catalog) {
                out.built.family = a_catalog->FamilyForMesh(g_builtBodyMesh);
                out.built.sourceSet =
                    std::string{ a_catalog->SetForMesh(g_builtBodyMesh) };
            }
            if (a_catalog && out.built.Known()) {
                std::size_t kept = 0;
                for (const auto& name : g_bodyPresets) {
                    const auto* entry = a_catalog->Find(name);
                    if (!entry) {
                        ++kept;  // unclassified names are shown, so they are rows
                        continue;
                    }
                    if (!BodySexCompatible(entry->seed.sex, actorFemale)) {
                        continue;  // gone already, and not this filter's doing
                    }
                    if (BodyFitCompatible(entry->seed, entry->outputMesh,
                                          out.built)) {
                        ++kept;
                    } else {
                        ++out.hidden;
                    }
                }
                for (const auto& preset : a_custom) {
                    if (!BodySexCompatible(preset.sex, actorFemale)) {
                        continue;
                    }
                    if (BodyFitCompatible(preset,
                                          a_catalog->MeshForSet(preset.sourceSet),
                                          out.built)) {
                        ++kept;
                    } else {
                        ++out.hidden;
                    }
                }
                out.active = !(kept == 0 || out.hidden == 0);
                if (!out.active) {
                    out.hidden = 0;
                }
            }
            spdlog::info("Body row: body mesh '{}'; filter {}, {} hidden.",
                         g_builtBodyMesh.empty() ? "(unknown)" : g_builtBodyMesh,
                         out.active ? "ON" : "off", out.hidden);
            return out;
        }

        // The race is part of the capture
        void RecaptureBuiltBody(RE::Actor* a_subject) {
            if (!Settings::GetSingleton().bodyFitFilter) {
                return;  // no filter, so nothing to keep current for it
            }
            auto mesh = BuiltBodyMeshKey(a_subject);
            if (mesh == g_builtBodyMesh) {
                return;
            }
            spdlog::info("Body row: the subject's body mesh changed, '{}' -> '{}'.",
                         g_builtBodyMesh.empty() ? "(unknown)" : g_builtBodyMesh,
                         mesh.empty() ? "(unknown)" : mesh);
            g_builtBodyMesh = std::move(mesh);
            g_bodyFitCache  = {};
        }

        bool BodyInstalledFits(const BodySlideCatalogSnapshot* a_catalog,
                               const BodyFitFilter& a_fit, const std::string& a_name,
                               bool a_actorFemale) {
            if (!a_catalog) {
                return true;
            }
            const auto* entry = a_catalog->Find(a_name);
            if (!entry) {
                return true;  // unclassified, so not ours to hide
            }
            if (entry->seed.sex == BodySex::kUnknown &&
                entry->seed.family == BodyFamily::kUnknown &&
                entry->seed.sliders.empty()) {
                return true;
            }
            return BodySexCompatible(entry->seed.sex, a_actorFemale) &&
                   (!a_fit.active ||
                    BodyFitCompatible(entry->seed, entry->outputMesh, a_fit.built));
        }
#endif

#if defined(FR_BODY_STUDIO)
        bool BodyListHasSearchHit(const std::vector<BodyPreset>& a_custom) {
#else
        bool BodyListHasSearchHit() {
#endif
            if (g_search[0] == '\0') {
                return false;
            }
#if defined(FR_BODY_STUDIO)
            const auto  catalog     = BodySlideCatalog::GetSingleton().Snapshot();
            const bool  actorFemale = g_target.sexIdx == RE::SEXES::kFemale;
            const auto& fit         = BodyFitFilterNow(catalog.get(), a_custom);
#endif
            for (const auto& p : g_bodyPresets) {
#if defined(FR_BODY_STUDIO)
                if (!BodyInstalledFits(catalog.get(), fit, p, actorFemale)) {
                    continue;
                }
#endif
                if (BodyNamePasses(p, p)) {
                    return true;
                }
            }
#if defined(FR_BODY_STUDIO)
            for (const auto& p : a_custom) {
                if (fit.active && !BodyFitCompatible(
                                      p, catalog->MeshForSet(p.sourceSet), fit.built)) {
                    continue;
                }
                if (BodySexCompatible(p.sex, actorFemale) &&
                    BodyNamePasses(p.name, "custom/" + p.id)) {
                    return true;
                }
            }
#endif
            return false;
        }

        float TextWithSearchMatch(ImVec2 a_pos, std::string_view a_name,
                                  std::string_view a_needle, ImU32 a_col) {
            float      x       = a_pos.x;
            const auto drawSeg = [&](std::string_view a_seg, ImU32 a_c) {
                if (!a_seg.empty()) {
                    OS::ui::TextAt(ImVec2(x, a_pos.y), a_c, a_seg.data(),
                                   a_seg.data() + a_seg.size(), false);
                    x += FUCK::CalcTextSize(a_seg.data(), a_seg.data() + a_seg.size()).x;
                }
            };
            const auto pos =
                a_needle.empty() ? std::string_view::npos : FindCI(a_name, a_needle);
            if (pos == std::string_view::npos) {
                drawSeg(a_name, a_col);
            } else {
                drawSeg(a_name.substr(0, pos), a_col);
                drawSeg(a_name.substr(pos, a_needle.size()), OS::ui::Col(kGold));
                drawSeg(a_name.substr(pos + a_needle.size()), a_col);
            }
            return x;
        }

        // The slots everyone actually uses; Advanced reveals the rest. Slots
        // with an active Style/Hide entry always show regardless.
        constexpr std::uint32_t kDefaultSlotMask =
            MaskForEditorSlot(30) | MaskForEditorSlot(31) | MaskForEditorSlot(32) |
            MaskForEditorSlot(33) | MaskForEditorSlot(35) | MaskForEditorSlot(36) |
            MaskForEditorSlot(37) | MaskForEditorSlot(42) | MaskForEditorSlot(46) |
            MaskForEditorSlot(47);

        // A drag is one undo step: its first change adds the step and the
        // rest of the gesture amends it, so live controls don't flood history
        bool g_dragStepOpen = false;

        void Push() {
            OutfitSession::GetSingleton().UpdateStaging(g_staged);
            g_dirty = true;
            g_history.Record(g_staged, g_dragStepOpen);
            g_dragStepOpen = FUCK::IsAnyItemActive();
            RefreshStagedClaims();
        }

        void ApplyHistory(OutfitSession& a_session, const Outfit& a_state) {
            const std::string keepName = g_staged.name;
            g_staged      = a_state;
            g_staged.name = keepName;
            RefreshStagedClaims();  // undo/redo bypasses Push() by design; refresh explicitly
            CrashGuard::ClearPreviewing();
            g_hoverKey     = StyleRefKey{};
            g_hoverPending = StyleRefKey{};
            a_session.UpdateStaging(g_staged);
            g_dirty = true;  // reconciled against ChangedSlotCount in the footer
            EditorStyle::PlayUISound("UIMenuFocus");
        }

        void NoteClearedCoveredSlots(std::uint32_t a_cleared) {
            if (a_cleared == 0) {
                return;
            }
            char buf[96];
            std::snprintf(buf, sizeof(buf), "$MFR_ClearedCoveredSlots"_T,
                          std::popcount(a_cleared));
            g_footNote      = buf;
            g_footNoteUntil = FUCK::GetTime() + 4.0;
        }

        void TakePayment(OS::CostMode a_mode, std::uint64_t a_goldCost,
                         std::uint32_t a_chargeCost) {
            switch (a_mode) {
                case OS::CostMode::kFree:
                    break;  // every rate is 0 in this mode, so both bills are too
                case OS::CostMode::kGold: {
                    if (a_goldCost == 0) {
                        break;
                    }
                    // Whichever purse it is, it is always the player's, NPC
                    // edits included: the player is the curator paying the tab.
                    g_gold -= std::min<std::uint64_t>(a_goldCost, g_gold);
                    const auto& payCfg = Settings::GetSingleton();
                    if (!payCfg.goldSpendSound.empty()) {
                        EditorStyle::PlayUISound(payCfg.goldSpendSound.c_str());
                    }
                    const auto amount = static_cast<std::int32_t>(
                        std::min<std::uint64_t>(a_goldCost, INT32_MAX));
                    if (auto* task = SKSE::GetTaskInterface()) {
                        task->AddTask([amount] {  // inventory mutation: main thread
                            auto* player = RE::PlayerCharacter::GetSingleton();
                            auto* gold =
                                RE::TESForm::LookupByID<RE::TESBoundObject>(0x0000000F);
                            if (player && gold) {
                                player->RemoveItem(gold, amount,
                                                   RE::ITEM_REMOVE_REASON::kRemove, nullptr,
                                                   nullptr);
                            }
                        });
                    }
                    break;
                }
                case OS::CostMode::kCharge: {
                    if (a_chargeCost == 0) {
                        break;
                    }
                    g_charge -= std::min<std::uint64_t>(a_chargeCost, g_charge);
                    // The stone giving something up. Only when it actually gave:
                    // a zero bill takes nothing and a cue for it would be a lie.
                    const auto& cfg = Settings::GetSingleton();
                    if (!cfg.chargeSpendSound.empty()) {
                        EditorStyle::PlayUISound(cfg.chargeSpendSound.c_str());
                    }
                    if (auto* task = SKSE::GetTaskInterface()) {
                        const auto price = a_chargeCost;
                        task->AddTask([price] {
                            bool paid = false;
                            DyeUnlocks::With([&](DyeUnlockSet& a_set) {
                                paid = a_set.SpendCharge(price);
                            });
                            if (!paid) {
                                spdlog::warn("Seamstone: a charge spend of {} was refused, so "
                                             "the shown charge was stale and the edit was free.",
                                             price);
                            }
                            OS::MenuStudioCompat::RefreshCharge();
                        });
                    }
                    break;
                }
            }
        }

        struct LookBill {
            OS::CostMode  mode{ OS::CostMode::kFree };
            std::uint64_t gold{ 0 };
            std::uint32_t charge{ 0 };
            bool          charging{ false };   // is any of this actually billed
            bool          affordable{ true };
        };

        [[nodiscard]] LookBill OneLookBill() {
            const auto& cfg = Settings::GetSingleton();
            LookBill    b;
            b.mode = cfg.costMode;
            std::uint32_t rate = 0;
            switch (b.mode) {
                case OS::CostMode::kFree:   rate = 0; break;
                case OS::CostMode::kGold:   rate = cfg.goldPerLook; break;
                case OS::CostMode::kCharge: rate = cfg.chargePerLook; break;
            }
            b.charging = rate > 0;
            if (!b.charging) {
                return b;
            }
            b.gold = rate;
            b.charge = SeamstoneCharge::CostFor({ 0, 0, rate }, 0, 0, 1);
            b.affordable = b.mode == OS::CostMode::kCharge ? g_charge >= b.charge
                                                           : g_gold >= b.gold;
            return b;
        }

        [[nodiscard]] std::string DefaultLookPriceLine(const LookBill& a_bill,
                                                       bool            a_cantAfford) {
            const bool charge = a_bill.mode == OS::CostMode::kCharge;
            const auto amount = charge ? static_cast<std::uint64_t>(a_bill.charge)
                                       : a_bill.gold;
            char       buf[128];
            if (a_cantAfford) {
                // No full stop on the last sentence. A tooltip never ends in
                // one; the internal one between the two sentences stays.
                std::snprintf(buf, sizeof(buf),
                              charge ? "$MFR_CostChargeShort"_T : "$MFR_CostGoldShort"_T,
                              static_cast<unsigned long long>(amount));
            } else {
                std::snprintf(buf, sizeof(buf),
                              charge ? "$MFR_CostChargeSame"_T : "$MFR_CostGoldSame"_T,
                              static_cast<unsigned long long>(amount));
            }
            return buf;
        }

        const char* KindLabel(const SlotEntry& a_entry) {
            switch (a_entry.kind) {
                case SlotEntry::Kind::kHide:
                    return "$MFR_StateHidden"_T;
                case SlotEntry::Kind::kStyle:
                    return "$MFR_StateStyled"_T;
                default:
                    return "$MFR_StateEquipped"_T;
            }
        }

        const char* SlotLabelForBit(std::uint32_t a_bit) {
            for (const auto& row : kSlots) {
                if (row.bit == a_bit) {
                    return FUCK::Translate(row.key);
                }
            }
            return nullptr;  // unknown/reserved biped bit
        }

        void EnsureActiveOutfit(OutfitSession& a_session) {
            a_session.WithLibrary([&](OutfitLibrary& a_lib) {
                if (a_lib.ActiveIndex() < 0) {
                    const int idx = a_lib.Create(g_staged.name);
                    if (idx >= 0) {
                        a_lib.Activate(static_cast<std::size_t>(idx));
                    }
                }
            });
        }

        [[nodiscard]] bool TargetIsPlayer() { return !g_target.npc.has_value(); }

        void PinManualPick(std::string_view a_name) {
            if (TargetIsPlayer()) {
                OS::WorldWatch::NotifyManualPick(a_name);
            }
        }

        [[nodiscard]] RE::Actor* CurrentTargetActor() {
            RE::Actor* actor = g_target.handle.get().get();
            if (!actor && TargetIsPlayer()) {
                actor = RE::PlayerCharacter::GetSingleton();
            }
            return actor;
        }

        void SeedHairTintFromTarget() {
            if (g_staged.hairTint.set) {
                return;  // see above: the guard is the correctness argument
            }
            if (const auto own = HairColor::CurrentColorOf(CurrentTargetActor())) {
                g_staged.hairTint.r = own->r;
                g_staged.hairTint.g = own->g;
                g_staged.hairTint.b = own->b;
            }
        }

        void ApplyHairStyleTo(RE::Actor* a_actor, RE::BGSHeadPart* a_part) {
            if (!a_actor || !a_part) {
                return;
            }
            if (a_actor->IsPlayerRef()) {
                HairStyle::Apply(a_actor, a_part);
            } else {
                NpcHair::Apply(a_actor, a_part);
            }
        }

        void RestoreHairStyleOf(RE::Actor* a_actor) {
            if (!a_actor) {
                return;
            }
            if (a_actor->IsPlayerRef()) {
                HairStyle::Restore(a_actor);
            } else {
                NpcHair::Restore(a_actor, HeadPart::Kind::kHair);
            }
        }

        [[nodiscard]] std::optional<HairStyle::Entry> NpcHairCapture(RE::Actor* a_actor) {
            if (!a_actor || !NpcHair::AppliedTo(a_actor, HeadPart::Kind::kHair)) {
                return std::nullopt;
            }
            HairStyle::Entry e;
            e.part = HairStyle::CurrentFor(a_actor);
            for (const auto& offered : g_hairStyles) {
                if (offered.part == e.part) {
                    return offered;
                }
            }
            return e;  // hers is not in the offered list; the name stays empty
        }

        [[nodiscard]] RE::BGSHeadPart* CurrentHairStyleOf(RE::Actor* a_actor) {
            if (!a_actor) {
                return nullptr;
            }
            if (!a_actor->IsPlayerRef()) {
                if (auto* const applied = NpcHair::AppliedTo(a_actor, HeadPart::Kind::kHair)) {
                    return applied;
                }
            }
            return HairStyle::CurrentFor(a_actor);
        }

        [[nodiscard]] bool PlayerMannequinHasWeaponClass(WeaponClass a_class) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* biped  = player ? player->GetCurrentBiped().get() : nullptr;
            const auto slot = BipedSlotForClass(a_class);
            if (!biped || slot >= static_cast<std::uint32_t>(RE::BIPED_OBJECTS::kTotal)) {
                return false;
            }
            return ClassOfWeaponForm(biped->objects[slot].item) == a_class;
        }

        // A consistent copy of the current target's library for this frame's draw.
        [[nodiscard]] OutfitLibrary CurrentLibrarySnapshot(OutfitSession& a_session) {
            return TargetIsPlayer() ? a_session.SnapshotLibrary() : g_targetLibrary;
        }

        template <class Fn>
        void WithCurrentLibrary(OutfitSession& a_session, Fn&& a_fn) {
            if (TargetIsPlayer()) {
                a_session.WithLibrary(std::forward<Fn>(a_fn));
            } else {
                std::forward<Fn>(a_fn)(g_targetLibrary);
                if (g_target.npc) {
                    a_session.UpsertNpcLibrary(*g_target.npc, g_targetLibrary);
                }
            }
        }

        void BeginStagingCurrent(OutfitSession& a_session, const Outfit& a_from) {
            if (TargetIsPlayer()) {
                a_session.BeginStaging(a_from);
            } else {
                a_session.BeginStaging(g_target.handle, a_from,
                                       g_target.framed ? nullptr
                                                       : &g_target.equippedPreview);
            }
        }

        // Capture a loaded actor's real worn armor on the main thread
        [[nodiscard]] Outfit SnapshotEquippedArmor(RE::Actor* a_actor) {
            Outfit out;
            if (!a_actor) {
                return out;
            }
            std::unordered_set<RE::TESObjectARMO*> seen;
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
                auto* armo = a_actor->GetWornArmor(static_cast<Slot>(1u << bit));
                if (!armo || !seen.insert(armo).second) {
                    continue;
                }
                StyleRefKey key;
                if (StyleRef::Make(armo, key)) {
                    out.SetStyle(bit, key);
                }
            }
            return out;
        }

        void SelectEquippedGear(OutfitSession& a_session) {
            WithCurrentLibrary(a_session, [](OutfitLibrary& a_lib) {
                a_lib.Deactivate();
            });
            g_staged      = Outfit{};
            g_staged.name = "$MFR_StateEquipped"_T;
            BeginStagingCurrent(a_session, g_staged);
            g_dirty       = false;
            g_renaming    = false;
            g_forceSelect = OutfitTabs::kForceEquippedGear;
            g_history.Reset(g_staged);
            RefreshStagedClaims();
        }

        // NPC counterpart to EnsureActiveOutfit: make sure g_targetLibrary has
        // an active outfit before an NPC Apply writes the staged buffer into it.
        void EnsureActiveOutfitNpc() {
            if (g_targetLibrary.ActiveIndex() < 0) {
                const int idx = g_targetLibrary.Create(g_staged.name.empty() ? OS::ui::FormatF("$MFR_OutfitN"_T, 1)
                                                                             : g_staged.name);
                if (idx >= 0) {
                    g_targetLibrary.Activate(static_cast<std::size_t>(idx));
                }
            }
        }

        void DrawFootNote() {
            if (g_footNote.empty()) {
                return;
            }
            if (FUCK::GetTime() >= g_footNoteUntil) {
                g_footNote.clear();
                return;
            }
            FUCK::SameLine();
            FUCK::TextDisabled("%s", g_footNote.c_str());
        }

        [[nodiscard]] std::vector<JsonCodec::Preset> CurrentPresetSnapshot() {
            switch (g_showcaseTabs.source) {
                case ShowcaseTabs::kDiscovered:
                    return AutoPresets::GetSingleton().Snapshot();
                case ShowcaseTabs::kExported:
                    return PresetStore::GetSingleton().SnapshotExports();
                case ShowcaseTabs::kCurated:
                default:
                    return PresetStore::GetSingleton().Snapshot();
            }
        }

        [[nodiscard]] bool RowFavoriteStar(bool a_fav, bool a_rowHovered) {
            const ImVec2 rmin  = FUCK::GetItemRectMin();
            const ImVec2 rmax  = FUCK::GetItemRectMax();
            const float  starW = OS::ui::FontSize() + OS::ui::ItemSpacing().x;
            const ImVec2 mp    = FUCK::GetMousePos();
            const bool   over  = a_rowHovered && mp.x >= rmin.x && mp.x < rmin.x + starW &&
                              mp.y >= rmin.y && mp.y < rmax.y;

            const std::string star = ICON_FA_STAR;
            const ImVec2      ssz  = FUCK::CalcTextSize(star.c_str());
            const float       sx   = rmin.x + (starW - ssz.x) * 0.5f;
            const float       sy   = rmin.y + (rmax.y - rmin.y - OS::ui::FontSize()) * 0.5f;
            const ImU32       scol = a_fav
                                         ? OS::ui::Col(kGold)
                                         : OS::ui::Col(over ? ImGuiCol_Text : ImGuiCol_TextDisabled);
            OS::ui::TextAt(ImVec2(sx, sy), scol, star.c_str(), star.c_str() + star.size(), false);
            if (over) {
                FUCK::SetTooltip(a_fav ? "$MFR_Unfavorite"_T : "$MFR_Favorite"_T);
            }
            return over;
        }

        void RefreshPresetScenes(const std::vector<JsonCodec::Preset>& a_presets) {
            PresetScene::CacheKey key;
            key.source     = static_cast<int>(g_showcaseTabs.source);
            key.raceFormId = g_target.race ? g_target.race->GetFormID() : 0;
            key.sexIdx     = g_target.sexIdx;
            key.names.reserve(a_presets.size());
            for (const auto& p : a_presets) {
                key.names.push_back(p.name);
            }
            if (key == g_presetSceneKey && g_presetScenes.size() == a_presets.size()) {
                return;
            }

            std::unordered_map<std::string, const StyleItem*> byKey;
            const auto& items = StyleCatalog::GetSingleton().Items();
            byKey.reserve(items.size());
            const auto keyOf = [](const StyleRefKey& a_key) {
                char id[12]{};
                std::snprintf(id, sizeof id, "%08x", a_key.localFormID);
                return PreviewGrid::FoldPath(a_key.modName) + "|" + id;
            };
            for (const auto& item : items) {
                byKey.emplace(keyOf(item.key), &item);
            }

            g_presetSceneKey = std::move(key);
            g_presetScenes.assign(a_presets.size(), PresetCardScene{});
            for (std::size_t i = 0; i < a_presets.size(); ++i) {
                std::vector<PresetScene::Piece> pieces;
                std::vector<std::string> seen;
                a_presets[i].outfit.ForEachStyle(
                    [&](std::uint32_t a_bit, const StyleRefKey& a_key) {
                        if (a_bit == kBitShield) {
                            return;
                        }
                        const auto folded = keyOf(a_key);
                        if (std::ranges::find(seen, folded) != seen.end()) {
                            return;
                        }
                        seen.push_back(folded);
                        const auto it = byKey.find(folded);
                        if (it == byKey.end()) {
                            pieces.push_back({});  // named, unresolvable: counted missing
                            return;
                        }
                        pieces.push_back({ it->second->modelPaths, it->second->swaps,
                                           it->second->slotMask });
                    });
                const auto composed = PresetScene::Compose(pieces);

                auto& out    = g_presetScenes[i];
                out.resolved = composed.resolved;
                out.missing  = composed.missing;
                if (!out.Ok()) {
                    continue;
                }
                out.id.modelPaths = std::move(composed.modelPaths);
                out.id.swaps      = std::move(composed.swaps);
                out.id.slotMask   = composed.slotMask;
                out.id.kind       = PreviewGrid::SceneKind::kGear;
            }
            spdlog::debug("EditorUI presets: composed {} scenes for source {} race {:08X} sex {}.",
                          g_presetScenes.size(), g_presetSceneKey.source,
                          g_presetSceneKey.raceFormId, g_presetSceneKey.sexIdx);
        }

        void DrawShowcases(OutfitSession& a_session,
                           const std::vector<JsonCodec::Preset>& a_presets,
                           float a_footerH) {
            if (Settings::GetSingleton().previewGrid) {
                RefreshPresetScenes(a_presets);
            }
            struct ExportHealth {
                std::vector<std::string> missingPlugins;
                int                      unfitPieces{ 0 };
            };
            const auto exportHealth = [&](const JsonCodec::Preset& a_preset) {
                ExportHealth health;
                if (g_showcaseTabs.source != ShowcaseTabs::kExported) {
                    return health;
                }
                auto* dh = RE::TESDataHandler::GetSingleton();
                const auto addMissing = [&](const std::string& a_plugin) {
                    if (a_plugin.empty() ||
                        std::ranges::find(health.missingPlugins, a_plugin) !=
                            health.missingPlugins.end()) {
                        return;
                    }
                    if (!dh || !dh->LookupModByName(a_plugin)) {
                        health.missingPlugins.push_back(a_plugin);
                    }
                };
                for (const auto& req : a_preset.requires_) {
                    addMissing(req);
                }
                a_preset.outfit.ForEachStyle(
                    [&](std::uint32_t, const StyleRefKey& a_key) {
                        addMissing(a_key.modName);  // covers legacy exports without requires
                        if (auto* armo = StyleRef::Resolve(a_key);
                            armo &&
                            StyleCatalog::EvaluateFitFor(
                                armo, g_target.race, g_target.sexIdx) !=
                                FitReason::kFits) {
                            ++health.unfitPieces;
                        }
                    });
                a_preset.outfit.ForEachWeaponStyle(
                    [&](WeaponClass, const StyleRefKey& a_key) {
                        addMissing(a_key.modName);
                    });
                return health;
            };
            struct HealthKey {
                std::uint64_t generation{ 0 };
                int           source{ -1 };
                RE::TESRace*  race{ nullptr };
                int           sexIdx{ -1 };
                std::size_t   count{ 0 };
                bool operator==(const HealthKey&) const = default;
            };
            const HealthKey key{ PresetStore::GetSingleton().Generation(),
                                 g_showcaseTabs.source, g_target.race,
                                 g_target.sexIdx, a_presets.size() };
            static HealthKey                 s_healthKey{};
            static std::vector<ExportHealth> s_exportHealths;
            static bool                      s_healthSeeded = false;
            if (!s_healthSeeded || !(s_healthKey == key)) {
                s_healthKey    = key;
                s_healthSeeded = true;
                s_exportHealths.clear();
                s_exportHealths.reserve(a_presets.size());
                for (const auto& preset : a_presets) {
                    s_exportHealths.push_back(exportHealth(preset));
                }
                if (Settings::GetSingleton().dumpBiped) {
                    spdlog::info("showcase health: rebuilt for {} preset(s) on store generation {}.",
                                 s_exportHealths.size(), key.generation);
                }
            }
            const std::vector<ExportHealth>& exportHealths = s_exportHealths;
            const ImVec2 tabBarMin = FUCK::GetCursorScreenPos();
            {
                struct SourceTab {
                    const char* label;
                    int         src;
                    const char* tip;
                };
                const SourceTab sources[] = {
                    { "$MFR_Discovered"_T, ShowcaseTabs::kDiscovered,
                      "$MFR_DiscoveredTip"_T },
                    { "$MFR_Curated"_T, ShowcaseTabs::kCurated, "$MFR_CuratedTip"_T },
                    { "$MFR_Exported"_T, ShowcaseTabs::kExported,
                      "$MFR_ExportedTip"_T },
                };
                // The lit tab follows the source, which the pad can change too,
                // so a change from outside is passed to the bar as a selection
                static int s_shownSource = -1;
                const bool forced         = s_shownSource != g_showcaseTabs.source;
                int        clicked        = ShowcaseTabs::kNoForcedSource;
                if (FUCK::BeginTabBar("##showcase_src", ImGuiTabBarFlags_NoTooltip)) {
                    for (const auto& tab : sources) {
                        const int flags = forced && tab.src == g_showcaseTabs.source ? ImGuiTabItemFlags_SetSelected : 0;
                        const bool on   = FUCK::BeginTabItem(tab.label, flags);
                        if (FUCK::IsItemHovered()) {
                            OS::ui::SetTooltipF("%s", tab.tip);
                        }
                        if (on) {
                            if (!forced) {
                                clicked = tab.src;
                            }
                            FUCK::EndTabItem();
                        }
                    }
                    FUCK::EndTabBar();
                }
                s_shownSource = g_showcaseTabs.source;

                if (clicked != ShowcaseTabs::kNoForcedSource &&
                    clicked != g_showcaseTabs.source) {
                    ShowcaseTabs::Request(g_showcaseTabs, clicked);
                    g_showcaseSel          = -1;
                    g_showcaseHover        = -1;
                    g_showcaseHoverPending = -1;
                    BeginStagingCurrent(a_session, g_staged);
                }
                ShowcaseTabs::FinishTabBar(g_showcaseTabs);

                Tutorial::PublishAnchor(
                    Tutorial::Anchor::kPresetTabs, tabBarMin,
                    ImVec2(tabBarMin.x + FUCK::GetContentRegionAvail().x,
                           FUCK::GetCursorScreenPos().y));
            }

            if (!FUCK::IsAnyItemActive()) {
                const bool next = FUCK::IsKeyPressed(ImGuiKey_GamepadR1, false);
                const bool prev = FUCK::IsKeyPressed(ImGuiKey_GamepadL1, false);
                if (next || prev) {
                    const int requested =
                        ShowcaseTabs::Cycle(g_showcaseTabs.source, next);
                    ShowcaseTabs::Request(g_showcaseTabs, requested);
                    g_showcaseSel          = -1;
                    g_showcaseHover        = -1;
                    g_showcaseHoverPending = -1;
                    BeginStagingCurrent(a_session, g_staged);
                    EditorStyle::PlayUISound("UIMenuFocus");
                }
            }
            FUCK::Separator();

            FUCK::SetNextItemWidth(-OS::ui::EdgeClearance());
            FUCK::FilterBox("##showcase_search", nullptr, g_showcaseSearch, sizeof(g_showcaseSearch));
            FUCK::Separator();

            FUCK::BeginStickyList("showcase_list", ImVec2(0, -a_footerH));
            if (OS::ScrollReset::Pending()) {
                FUCK::SetScrollHereY(0.0f);
            }

            const std::string_view q{ g_showcaseSearch };
            const auto             matches = [&](const JsonCodec::Preset& p) {
                return q.empty() || FindCI(p.name, q) != std::string_view::npos ||
                       FindCI(p.author, q) != std::string_view::npos ||
                       FindCI(p.description, q) != std::string_view::npos;
            };
            std::map<std::string, int> matchCount;  // per author (= plugin)
            for (const auto& p : a_presets) {
                if (matches(p)) {
                    ++matchCount[p.author];
                }
            }

            std::vector<std::size_t> filtered;
            filtered.reserve(a_presets.size());
            for (std::size_t i = 0; i < a_presets.size(); ++i) {
                if (matches(a_presets[i])) {
                    filtered.push_back(i);
                }
            }

            int frameHover = -1;

            struct PresetFacts {
                PresetOwnership own{};
                bool            partial{ false };
                bool            highlight{ false };
            };
            const auto factsFor = [&](std::size_t a_i) {
                PresetFacts f;
                // Lore-friendly only. In free-form the collection is not a
                // gate at all, so a preset is exactly what it says it is.
                const bool gated = Settings::GetSingleton().collectionOnly;
                f.own     = gated ? OwnedPieces(a_presets[a_i].outfit) : PresetOwnership{};
                f.partial = gated && !f.own.Complete();
                const auto& health = exportHealths[a_i];
                f.highlight        = PresetPreviewPolicy::HighlightPresetRow(
                    g_showcaseTabs.source == ShowcaseTabs::kExported,
                    health.missingPlugins.size(),
                    static_cast<std::size_t>(health.unfitPieces), f.partial);
                return f;
            };

            const auto importedOutfit = [&](std::size_t i) {
                Outfit out = a_presets[i].outfit;
                if (Settings::GetSingleton().hideEquippedOnImport &&
                    g_wornMask != 0) {
                    for (std::uint32_t b = 0; b < Outfit::kBitCount; ++b) {
                        if (OS::ImportHidesWornSlot(
                                b, (g_wornMask & (1u << b)) != 0,
                                out.EntryFor(b).kind != SlotEntry::Kind::kPassthrough)) {
                            out.SetHide(b);
                        }
                    }
                }
                return out;
            };

            const auto commitPreset = [&](std::size_t i) {
                Tutorial::NotifyAction(Tutorial::Action::kTriedPreset);
                g_showcaseSel = static_cast<int>(i);
                g_showcaseHover = -1;
                g_showcaseHoverPending = -1;
                // A whole outfit's tried on, so it's shown, and the whole body framed
                g_hideOutfit = false;
                OS::CameraFrame::SetPart({}, 0.0f);
                CrashGuard::ClearPreviewing();  // whole preset - no single style to blame
                const Outfit tried = importedOutfit(i);
                RefreshShowcaseCoverage(tried);
                BeginStagingCurrent(a_session, tried);
            };

            const auto askPresetMenu = [&](std::size_t i, bool a_hovered) {
                if (a_hovered && FUCK::IsMouseClicked(1)) {
                    g_showcaseMenuPreset = static_cast<int>(i);
                    g_showcaseMenuAsk    = true;
                }
            };

            const auto piecesFor = [&](std::size_t a_i) {
                std::vector<OS::PresetTooltip::Facts::Piece> pieces;
                const auto&                                  p = a_presets[a_i];
                struct Row {
                    std::string                     label;
                    std::string                     value;
                    OS::PresetTooltip::Facts::Piece piece;
                };
                std::vector<Row> rows;
                float            widest = 0.0f;
                for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
                    const auto& entry = p.outfit.EntryFor(bit);
                    if (entry.kind == SlotEntry::Kind::kPassthrough) {
                        continue;
                    }
                    const char* label = SlotLabelForBit(bit);
                    if (!label) {
                        continue;  // unknown/reserved biped bit
                    }
                    Row row;
                    row.label = std::string(label) + ":";
                    if (entry.kind == SlotEntry::Kind::kHide) {
                        row.value = "$MFR_PieceHidden"_T;
                    } else if (auto* armo = StyleRef::Resolve(entry.style)) {
                        row.value = armo->GetName();
                        if (const auto reason = StyleCatalog::EvaluateFitFor(
                                armo, g_target.race, g_target.sexIdx);
                            reason != FitReason::kFits) {
                            row.piece.unfit  = true;
                            row.piece.reason = StyleCatalog::FitReasonText(reason);
                        }
                    } else {
                        char buf[256]{};
                        std::snprintf(buf, sizeof(buf), "$MFR_PieceMissing"_T, entry.style.modName.c_str());
                        row.value = buf;
                    }
                    widest = std::max(widest, FUCK::CalcTextSize(row.label.c_str()).x);
                    rows.push_back(std::move(row));
                }
                // The names lined up after the slots, padded with spaces to the widest slot, as a tooltip is plain text
                const float space = std::max(1.0f, FUCK::CalcTextSize(" ").x);
                for (auto& row : rows) {
                    const float gap    = widest - FUCK::CalcTextSize(row.label.c_str()).x;
                    const auto  spaces = 1 + static_cast<std::size_t>(std::lround(gap / space));
                    row.piece.line     = row.label + std::string(spaces, ' ') + row.value;
                    pieces.push_back(std::move(row.piece));
                }
                return pieces;
            };

            const auto tooltipFor = [&](std::size_t i, const PresetFacts& a_facts,
                                        bool a_card) {
                const auto& p      = a_presets[i];
                const auto& health = exportHealths[i];
                OS::PresetTooltip::Facts f;
                f.name           = p.name;
                f.author         = p.author;
                f.file           = p.file;
                f.description    = p.description;
                f.pieces         = piecesFor(i);
                f.missingPlugins = health.missingPlugins;
                if (!p.requires_.empty()) {
                    // $MFR_Requires is translated, so it is formatted here
                    // rather than in the composer, which cannot look a key up.
                    char req[512]{};
                    std::snprintf(
                        req, sizeof(req), "$MFR_Requires"_T,
                        OS::PresetTooltip::JoinCommas(p.requires_).c_str());
                    f.requiresLine = req;
                }
                f.loreIncomplete = a_facts.partial;
                f.ownedPieces    = a_facts.own.owned;
                f.totalPieces    = a_facts.own.total;
                if (a_card && i < g_presetScenes.size()) {
                    const auto& scene = g_presetScenes[i];
                    f.hasScene        = scene.Ok();
                    f.sceneComplete   = scene.missing == 0;
                    f.sceneResolved   = static_cast<int>(scene.resolved);
                    f.sceneTotal =
                        static_cast<int>(scene.resolved + scene.missing);
                }
                OS::PresetTooltip::Words words;
                words.mayNotFit      = "$MFR_PresetMayNotFit"_T;
                words.mayNotFitWhy   = "$MFR_PresetMayNotFitWhy"_T;
                words.missingPlugin  = "$MFR_PresetMissingPlugin"_T;
                words.missingPlugins = "$MFR_PresetMissingPlugins"_T;
                words.appliesWithout = "$MFR_PresetAppliesWithout"_T;
                words.unfitOne       = "$MFR_PresetUnfitOne"_T;
                words.unfitMany      = "$MFR_PresetUnfitMany"_T;
                words.loreOwned      = "$MFR_PresetLoreOwned"_T;
                words.noPicture      = "$MFR_PresetNoPicture"_T;
                words.pictureShows   = "$MFR_PresetPictureShows"_T;
                words.unknownAuthor  = "$MFR_PresetUnknownAuthor"_T;
                return OS::PresetTooltip::Compose(f, "$MFR_PresetBy"_T, "$MFR_PresetByNoFile"_T, words);
            };

            const auto drawPresetRow = [&](std::size_t i) {
                const auto& p     = a_presets[i];
                const auto  facts = factsFor(i);
                if (facts.highlight) {
                    // Same muted treatment the unfit style rows use, so this
                    // reads as an established idiom rather than a new state.
                    FUCK::PushStyleColor(ImGuiCol_Text, kUnfitText);
                }
                const bool clicked = FUCK::Selectable(
                    p.name.c_str(), g_showcaseSel == static_cast<int>(i));
                const bool hovered = FUCK::IsItemHovered();
                if (clicked) {
                    commitPreset(i);
                }
                if (facts.highlight) {
                    FUCK::PopStyleColor();
                }
                if (hovered) {
                    frameHover = static_cast<int>(i);
                    // No picture note: a row has no picture to be half-built.
                    OS::ui::SetTooltipF("%s",
                                        tooltipFor(i, facts, false).c_str());
                }
                askPresetMenu(i, hovered);
            };

            const auto drawPresetCard = [&](std::size_t i, float a_side) {
                const auto& p     = a_presets[i];
                const auto  facts = factsFor(i);

                OS::PreviewCardUI::PreviewCardDesc d;
                d.pushId = static_cast<std::uint32_t>(
                    (PreviewGrid::Fnv1a64(p.name) ^
                     (static_cast<std::uint64_t>(i) * 0x9E3779B97F4A7C15ull)) &
                    0xFFFFFFFFull);
                d.side    = a_side;
                d.name    = &p.name;
                d.nameCol = facts.highlight ? OS::ui::Col(kUnfitText)
                                            : OS::ui::Col(ImGuiCol_Text);
                if (i < g_presetScenes.size() && g_presetScenes[i].Ok()) {
                    d.scene = &g_presetScenes[i].id;
                }
                d.orderHint = static_cast<std::uint32_t>(i);
                d.selected  = g_showcaseSel == static_cast<int>(i);

                const auto r = DrawPreviewCard(d);
                if (r.hovered) {
                    frameHover = static_cast<int>(i);
                    OS::ui::SetTooltipF("%s",
                                        tooltipFor(i, facts, true).c_str());
                }
                if (r.clicked) {
                    commitPreset(i);
                }
                askPresetMenu(i, r.hovered);
            };

            const bool cards = Settings::GetSingleton().previewGrid;
            for (std::size_t start = 0; start < filtered.size();) {
                const std::string& author = a_presets[filtered[start]].author;
                std::size_t        end    = start + 1;
                while (end < filtered.size() &&
                       a_presets[filtered[end]].author == author) {
                    ++end;
                }
                const std::string name   = author.empty() ? "(unknown)" : author;
                const std::string header = name + "###grp" + author;
                if (!q.empty()) {  // a live search reveals every matching group
                    FUCK::SetNextItemOpen(true, ImGuiCond_Always);
                }
                if (FUCK::StickyHeader(header.c_str(), nullptr, matchCount[author],
                                       ImGuiTreeNodeFlags_DefaultOpen)) {
                    if (cards) {
                        const float side = OS::ui::FontSize() *
                                           Settings::GetSingleton().previewCardScale;
                        const float nest = OS::ui::NestIndent();
                        FUCK::Indent(nest);
                        OS::PreviewCardUI::DrawCardGrid(
                            end - start, side, [&](std::size_t a_k, float a_side) {
                                const auto i = filtered[start + a_k];
                                FUCK::PushID(static_cast<int>(i));
                                drawPresetCard(i, a_side);
                                FUCK::PopID();
                            });
                        FUCK::Unindent(nest);
                    } else {
                        const float nest = OS::ui::NestIndent();
                        for (std::size_t k = start; k < end; ++k) {
                            FUCK::PushID(static_cast<int>(filtered[k]));
                            FUCK::Indent(nest);
                            drawPresetRow(filtered[k]);
                            FUCK::Unindent(nest);
                            FUCK::PopID();
                        }
                    }
                }
                start = end;
            }
            if (filtered.empty()) {
                if (a_presets.empty() &&
                    g_showcaseTabs.source == ShowcaseTabs::kDiscovered) {
                    FUCK::TextDisabled("%s", "$MFR_NoDiscovered"_T);
                } else if (a_presets.empty() &&
                           g_showcaseTabs.source == ShowcaseTabs::kExported) {
                    FUCK::TextDisabled("%s", "$MFR_NoExported"_T);
                } else {
                    FUCK::TextDisabled("%s", "$MFR_NoMatches"_T);
                }
            }

            if (HoverPreviewOn()) {
                const double now = FUCK::GetTime();
                if (frameHover >= 0 && frameHover != g_showcaseSel) {
                    if (frameHover != g_showcaseHover) {
                        if (frameHover != g_showcaseHoverPending) {
                            g_showcaseHoverPending = frameHover;
                            g_showcaseHoverSince   = now;
                        } else if (now - g_showcaseHoverSince >= 0.18) {
                            CrashGuard::ClearPreviewing();
                            BeginStagingCurrent(
                                a_session,
                                importedOutfit(static_cast<std::size_t>(frameHover)));
                            g_showcaseHover = frameHover;
                        }
                    }
                } else {
                    g_showcaseHoverPending = -1;
                    if (g_showcaseHover >= 0) {
                        CrashGuard::ClearPreviewing();
                        if (g_showcaseSel >= 0 &&
                            g_showcaseSel < static_cast<int>(a_presets.size())) {
                            BeginStagingCurrent(
                                a_session,
                                importedOutfit(static_cast<std::size_t>(g_showcaseSel)));
                        } else {
                            BeginStagingCurrent(a_session, g_staged);
                        }
                        g_showcaseHover = -1;
                    }
                }
            }
            FUCK::EndStickyList();
            // The results list, which is what every Presets card is about, and
            // it is the whole width of the page.
            Tutorial::PublishAnchor(Tutorial::Anchor::kPresetList,
                                    FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
        }
    }

    void RefreshBodyPresets();

    // Build the "Editing:" roster on the main thread (OnOpen runs there, via SetOpen's SKSE task): Player first, then
    // live teammates, then persisted "(away)" assignees whose base is not currently loaded
    void BuildTargetList() {
        auto& session = OutfitSession::GetSingleton();
        auto  list    = std::make_shared<std::vector<EditTarget>>();

        auto* player = RE::PlayerCharacter::GetSingleton();

        // 1) Player: always first, always the default.
        {
            EditTarget pl;
            pl.npc         = std::nullopt;
            pl.loaded      = true;
            pl.label = "$MFR_Target_Player"_T;
            if (player) {
                pl.handle = player->GetHandle();
                pl.race   = player->GetRace();
                pl.sexIdx = StyleCatalog::SexIdxOf(player->GetActorBase());
                if (auto* base = player->GetActorBase()) {
                    pl.baseFormID = base->GetFormID();
                    if (const char* nm = base->GetName(); nm && *nm) {
                        pl.label = nm;
                    }
                }
            }
            pl.displayName = pl.label;
            list->push_back(std::move(pl));
        }

        std::vector<EditTarget>        teammates;
        std::vector<EditTarget>        others;  // strangers, only with bEditOtherNpcs on
        std::vector<TargetLabelInput>  labelInputs;
        std::vector<TargetLabelInput>  otherLabelInputs;
        std::vector<float>             teammateDist2;
        std::vector<float>             otherDist2;
        const RE::NiPoint3 playerPos = player ? player->GetPosition() : RE::NiPoint3{};
        std::unordered_set<std::uint32_t> loadedBases;
        const bool includeOthers = OS::Settings::GetSingleton().editOtherNpcs;
        if (auto* processLists = RE::ProcessLists::GetSingleton()) {
            processLists->ForEachHighActor(
                [&](RE::Actor* a_actorPtr) -> RE::BSContainer::ForEachResult {
                    if (!a_actorPtr) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    auto& a_actor = *a_actorPtr;
                    if (a_actor.IsDead()) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    const bool teammate = a_actor.IsPlayerTeammate();
                    if (!teammate) {
                        if (!includeOthers || &a_actor == static_cast<RE::Actor*>(player) ||
                            a_actor.IsChild()) {
                            return RE::BSContainer::ForEachResult::kContinue;
                        }
                        auto* const race = a_actor.GetRace();
                        if (!race || !race->HasKeywordString("ActorTypeNPC")) {
                            return RE::BSContainer::ForEachResult::kContinue;
                        }
                    }
                    auto* base = a_actor.GetActorBase();
                    if (!base || base->IsDynamicForm()) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    EditTarget t;
                    t.handle     = a_actor.GetHandle();
                    t.race       = a_actor.GetRace();
                    t.sexIdx     = StyleCatalog::SexIdxOf(base);
                    t.baseFormID = base->GetFormID();
                    t.loaded     = true;
                    // Main thread (this whole build is), which is the only place the Menu Studio exports may be called
                    // from. Without Menu Studio the editor's own camera turns to them, so one with 3D is framed too,
                    // rather than their outfit being shown on the player
                    t.inShot     = OS::MenuStudioApi::CanBeFramed(&a_actor);
                    t.framed     = t.inShot && (OS::MenuStudioApi::Available() || a_actor.Get3D() != nullptr);
                    t.equippedPreview = SnapshotEquippedArmor(&a_actor);
                    const auto key = NpcKeyFor(base);
                    if (!key) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    t.npc = *key;

                    const char* nm    = base->GetName();
                    const float dist2 = a_actor.GetPosition().GetSquaredDistance(playerPos);
                    if (teammate) {
                        labelInputs.push_back({ nm ? nm : "", key->modName });
                        teammateDist2.push_back(dist2);
                        teammates.push_back(std::move(t));
                    } else {
                        otherLabelInputs.push_back({ nm ? nm : "", key->modName });
                        otherDist2.push_back(dist2);
                        others.push_back(std::move(t));
                    }
                    loadedBases.insert(base->GetFormID());
                    return RE::BSContainer::ForEachResult::kContinue;
                });
        }
        const auto reorderNearestFirst = [](std::vector<EditTarget>&       a_targets,
                                            std::vector<TargetLabelInput>& a_labels,
                                            const std::vector<float>&      a_dist2) {
            const auto order = NearestFirstOrder(a_dist2);
            std::vector<EditTarget>       ts;
            std::vector<TargetLabelInput> ls;
            ts.reserve(a_targets.size());
            ls.reserve(a_labels.size());
            for (const auto idx : order) {
                ts.push_back(std::move(a_targets[idx]));
                ls.push_back(std::move(a_labels[idx]));
            }
            a_targets = std::move(ts);
            a_labels  = std::move(ls);
        };
        reorderNearestFirst(teammates, labelInputs, teammateDist2);
        reorderNearestFirst(others, otherLabelInputs, otherDist2);
        if (!others.empty()) {
            spdlog::info("Editing roster: {} other people added after {} follower(s) "
                         "(bEditOtherNpcs is on).",
                         others.size(), teammates.size());
            teammates.insert(teammates.end(), std::make_move_iterator(others.begin()),
                             std::make_move_iterator(others.end()));
            labelInputs.insert(labelInputs.end(), otherLabelInputs.begin(),
                               otherLabelInputs.end());
        }

        auto* dh = RE::TESDataHandler::GetSingleton();
        for (const auto& [key, rec] : session.SnapshotNpcAssignments()) {
            RE::TESNPC* base =
                (dh && !key.modName.empty())
                    ? dh->LookupForm<RE::TESNPC>(key.localFormID, key.modName)
                    : nullptr;
            if (base && loadedBases.contains(base->GetFormID())) {
                continue;  // currently loaded -> already listed as a teammate
            }
            EditTarget t;
            t.npc    = key;
            t.loaded = false;  // (away)
            // handle stays empty: an unloaded actor can't be previewed/kicked.
            std::string name;
            if (base) {
                t.race       = base->GetRace();
                t.sexIdx     = StyleCatalog::SexIdxOf(base);
                t.baseFormID = base->GetFormID();
                if (const char* nm = base->GetName()) {
                    name = nm;
                }
            }
            if (name.empty()) {
                name = key.modName.empty() ? std::string{ "?" } : key.modName;
            }
            labelInputs.push_back({ name, key.modName });
            teammates.push_back(std::move(t));  // "(away)" suffix applied below
        }

        // Disambiguate the whole non-player pool, then tag "(away)" entries.
        const auto labels = BuildDisambiguatedLabels(labelInputs);
        for (std::size_t i = 0; i < teammates.size(); ++i) {
            teammates[i].displayName = labels[i];
            teammates[i].label       = labels[i];
            if (!teammates[i].loaded) {
                teammates[i].label += " ";
                teammates[i].label += "$MFR_Target_Away"_T;
            } else if (!teammates[i].inShot) {
                // One suffix, never both: "(away)" already means unusable, and
                // an unloaded assignee has no position to be far from.
                teammates[i].label += " ";
                teammates[i].label += "$MFR_Target_TooFar"_T;
            }
            list->push_back(std::move(teammates[i]));
        }

        Tutorial::SetRequirement(Tutorial::Requires::kOtherTargets, list->size() > 1);

        g_targetList.store(std::move(list), std::memory_order_release);
    }

    void UpdateWeaponBodyPreview() {
        auto* const actor = CurrentTargetActor();

        const bool shieldRow = actor != nullptr && !g_selectedWeapon &&
                               g_selectedBit == kBitShield;
        WeaponPreview::SetShieldRowActive(shieldRow);

        if (shieldRow != g_shieldRowWas) {
            g_shieldRowWas = shieldRow;
            if (actor) {
                OutfitSession::RequestRefreshActor(actor->GetHandle());
            }
        }

        if (!g_selectedWeapon || !actor) {
            WeaponPreview::Clear();
            return;
        }

        const auto& staged =
            g_staged.ResolvedWeaponEntryFor(*g_selectedWeapon, g_selectedWeaponHand);
        const StyleRefKey key =
            !g_hoverKey.Empty() ? g_hoverKey
                                : (staged.kind == SlotEntry::Kind::kStyle ? staged.style
                                                                          : StyleRefKey{});
        if (key.Empty()) {
            WeaponPreview::Clear();
            return;
        }

        const bool isAmmo = *g_selectedWeapon == WeaponClass::Arrows ||
                            *g_selectedWeapon == WeaponClass::Bolts;
        auto* const form =
            isAmmo ? static_cast<RE::TESForm*>(StyleRef::ResolveAmmo(key))
                   : static_cast<RE::TESForm*>(StyleRef::ResolveWeapon(key));
        WeaponPreview::Show(actor, form, *g_selectedWeapon);
    }

    [[nodiscard]] bool ShieldObjectFree(RE::Actor* a_actor) {
        if (!a_actor) {
            return false;  // an "(away)" follower: assume not, and stay quiet
        }
        auto* const biped = a_actor->GetBiped1(false).get();
        return biped && biped->objects[kBitShield].item == nullptr;
    }

    [[nodiscard]] std::uint32_t EngineWeaponClassMask(RE::Actor* a_actor) {
        std::uint32_t mask = 0;
        if (!a_actor) {
            return 0;  // an "(away)" follower has no live actor to ask
        }
        const auto set = [&mask](std::optional<WeaponClass> a_cls) {
            if (a_cls && *a_cls != WeaponClass::kTotal) {
                mask |= 1u << static_cast<std::uint32_t>(*a_cls);
            }
        };
        set(ClassOfWeaponForm(a_actor->GetEquippedObject(false)));
        set(ClassOfWeaponForm(a_actor->GetEquippedObject(true)));
        if (auto* const ammo = a_actor->GetCurrentAmmo()) {
            set(ClassOfWeaponForm(ammo));
        }
        if (auto* const b3 = a_actor->GetBiped1(false).get()) {
            for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
                const auto cls  = static_cast<WeaponClass>(i);
                const auto slot = BipedSlotForClass(cls);
                if (slot >= 32 && slot < static_cast<std::uint32_t>(RE::BIPED_OBJECTS::kTotal) &&
                    b3->objects[slot].item) {
                    mask |= 1u << static_cast<std::uint32_t>(i);
                }
            }
        }
        return mask;
    }

    void SwitchTarget(OutfitSession& a_session, int a_newIndex) {
        const auto list = g_targetList.load(std::memory_order_acquire);
        if (!list || a_newIndex < 0 || a_newIndex >= static_cast<int>(list->size()) ||
            a_newIndex == g_targetIndex) {
            return;
        }
#if defined(FR_BODY_STUDIO)
        if (g_paneMode == PaneMode::kBodyStudio) {
            BodyStudioUI::OnClose(CurrentTargetActor());
        }
#endif
        const EditTarget t = (*list)[static_cast<std::size_t>(a_newIndex)];

        EndCharFlash(DyeFlash::Teardown::kTargetChanged);
        EndDyeHoverPreview(DyePreview::Teardown::kTargetChanged);
        CrashGuard::ClearPreviewing();
        a_session.DiscardStaging();
        g_hoverKey       = StyleRefKey{};
        g_hoverPending   = StyleRefKey{};
        g_selectedWeapon = std::nullopt;  // armor is the default dimension per target
        g_selectedHair   = false;         // ...and hair never survives a target switch
        g_selectedBody   = false;         // ...nor does the body dimension
        g_selectedEyes   = false;         // ...nor eyes and brows
        g_selectedBrows  = false;
        g_selectedFacial = false;         // ...nor facial hair
        g_selectedSlot   = std::nullopt;  // ...nor an invented slot's pane
        g_showcaseSel          = -1;
        g_showcaseHover        = -1;
        g_showcaseHoverPending = -1;
        g_showcaseMenuPreset   = -1;
        g_showcaseMenuAsk      = false;
        g_bodyHoverName.clear();
        g_bodyHoverPending.clear();
        g_hairStyles.clear();             // the offered list is race/sex specific
        g_hairStylesFor = {};
        for (auto* pane : { &g_eyesPane, &g_browsPane, &g_facialPane }) {
            pane->parts.clear();
            pane->partsFor = {};
            pane->sources.clear();
            pane->sourceSel    = -1;
            pane->hoverShown   = nullptr;
            pane->hoverPending = nullptr;
        }
        g_selectedWeaponHand = WeaponHand::Both;

        if (!t.npc) {
            // Player: same as OnOpen's player path. Never touch g_targetLibrary.
            const auto snap = a_session.SnapshotLibrary();
            if (const auto* active = snap.Active()) {
                g_staged = *active;
            } else {
                g_staged      = Outfit{};
                g_staged.name = "$MFR_StateEquipped"_T;
            }
            g_targetLibrary = OutfitLibrary{};
            g_forceSelect =
                OutfitTabs::ForcedSelectionForActive(snap.ActiveIndex());
        } else {
            // NPC / (away): load the base's saved library, or a fresh one.
            const auto assignments = a_session.SnapshotNpcAssignments();
            if (const auto it = assignments.find(*t.npc); it != assignments.end()) {
                g_targetLibrary = it->second.library;
            } else {
                g_targetLibrary = OutfitLibrary{};
            }
            if (const auto* active = g_targetLibrary.Active()) {
                g_staged = *active;
            } else {
                g_staged      = Outfit{};
                g_staged.name = "$MFR_StateEquipped"_T;
            }
            g_forceSelect =
                OutfitTabs::ForcedSelectionForActive(g_targetLibrary.ActiveIndex());
        }

        g_dirty      = false;
        g_history.Reset(g_staged);
        RefreshStagedClaims();
        g_justOpened = true;  // mute the tab-activate for the switch frame (as at open)
        g_target     = t;
        g_targetIndex = a_newIndex;
        OS::MenuStudioApi::SetFramedCompanionDeferred(CurrentNpcTargetHandle());
        OS::CameraFrame::SetSubject(CurrentNpcTargetHandle());
        // After g_target, before anything draws: the preset list is per-sex.
        RefreshBodyPresets();
#if defined(FR_BODY_STUDIO)
        BodyStudioUI::OnPresetListChanged(g_bodyPresets);
#endif

        BeginStagingCurrent(a_session, g_staged);

        // Marshal the per-target fit re-cache + worn-mask snapshot to the main thread; flip g_fitReady only once both
        // complete so the render thread never draws catalog rows against a half-rebuilt fitsBody cache
        g_fitReady.store(false, std::memory_order_release);
        const bool            isPlayer = !t.npc.has_value();
        RE::TESRace* const    race     = t.race;
        const int             sexIdx   = t.sexIdx;
        const RE::ActorHandle handle   = t.handle;
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([isPlayer, race, sexIdx, handle] {
                try {
                    if (isPlayer) {
                        StyleCatalog::GetSingleton().RefreshFit();
                    } else {
                        StyleCatalog::GetSingleton().RefreshFitFor(race, sexIdx);
                    }
                    std::uint32_t worn  = 0;
                    RE::Actor*    actor = nullptr;
                    if (isPlayer) {
                        actor = RE::PlayerCharacter::GetSingleton();
                    } else {
                        auto ptr = handle.get();
                        actor    = ptr.get();
                    }
                    if (actor) {
                        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                        for (std::uint32_t bit = 0; bit < 32; ++bit) {
                            if (actor->GetWornArmor(static_cast<Slot>(1u << bit))) {
                                worn |= 1u << bit;
                            }
                        }
                    }
                    g_wornMask = worn;
                    g_engineWeaponMask = EngineWeaponClassMask(actor);
                    g_shieldObjectFree = ShieldObjectFree(actor);
                    RegenerateAutoPresetsFor(race, sexIdx);
                } catch (const std::exception& e) {
                    spdlog::error("EditorUI: target-switch fit re-cache threw: {}", e.what());
                } catch (...) {
                    spdlog::error("EditorUI: target-switch fit re-cache threw (non-standard).");
                }
                g_fitReady.store(true, std::memory_order_release);
            });
        } else {
            g_fitReady.store(true, std::memory_order_release);
        }
    }

    void RefreshBodyPresets() {
        g_bodyPresets.clear();
        if (!ObodyApi::Available()) {
            return;  // absent or momentarily unready - the section says so
        }
        g_bodyPresets = ObodyApi::PresetNames(g_target.sexIdx == RE::SEXES::kFemale);
#if defined(FR_BODY_STUDIO)
        g_bodyFitCache  = {};
        g_builtBodyMesh = BuiltBodyMeshKey(CurrentTargetActor());
#endif
    }

    RE::ActorHandle CurrentNpcTargetHandle() {
        return g_target.npc ? g_target.handle : RE::ActorHandle{};
    }

    bool CloseWouldLoseWork() {
        return g_closeWouldLose.load(std::memory_order_relaxed) ||
               g_closePresetPick.load(std::memory_order_relaxed);
    }

    void RequestCloseConfirm(bool a_openRaceMenu) {
        g_closeForRaceMenu = a_openRaceMenu;
        g_requestCloseWarn = true;
    }

    void RequestOpenOnActor(RE::ActorHandle a_actor) {
        std::scoped_lock l(g_openOnMutex);
        g_openOnActor = a_actor;
    }

    const char* SourceRescanTip() {
        return g_showcaseTabs.source == ShowcaseTabs::kDiscovered
                   ? "$MFR_RescanDiscoveredTip"_T
               : g_showcaseTabs.source == ShowcaseTabs::kExported
                   ? "$MFR_RescanExportedTip"_T
                   : "$MFR_RescanCuratedTip"_T;
    }

    void FocusRightPaneOnGamepad() {
        if (FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
        }
    }

    void RequestSourceRescan() {
        const bool editorOpen = EditorWindow::IsOpen();
        if (g_showcaseTabs.source == ShowcaseTabs::kDiscovered) {
            Collection::GetSingleton().SeedFromPlayerInventory();
            if (editorOpen) {
                g_autoPresetRace.store(g_target.race, std::memory_order_release);
                g_autoPresetSex.store(g_target.sexIdx, std::memory_order_release);
                g_autoPresetValid.store(true, std::memory_order_release);
            }
            AutoPresets::RequestRescan();
        } else {
            PresetStore::RequestRescan();
        }
        if (editorOpen) {
            g_showcaseSel          = -1;
            g_showcaseHover        = -1;
            g_showcaseHoverPending = -1;
            BeginStagingCurrent(OutfitSession::GetSingleton(), g_staged);
        }
    }

    void ForgetMixedColours() {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] {
                DyeHistory::With([](DyeHistoryList& a_list) { a_list.Clear(); });
                g_historyDirty.store(true, std::memory_order_release);
                spdlog::info(
                    "DyeHistory: cleared on a playstyle switch - mixed colours do "
                    "not follow the character into the other mode.");
            });
        }
    }

    void PublishLooksMenuAffordability(bool a_force) {
        const auto& cfg = Settings::GetSingleton();
        bool can = true;
        switch (cfg.costMode) {
            case OS::CostMode::kFree:
                can = true;
                break;
            case OS::CostMode::kGold:
                can = cfg.goldPerLooksMenu == 0 || g_gold >= cfg.goldPerLooksMenu;
                break;
            case OS::CostMode::kCharge:
                can = cfg.chargePerLooksMenu == 0 || g_charge >= cfg.chargePerLooksMenu;
                break;
        }
        static bool s_last    = true;
        static bool s_haveAny = false;
        if (!a_force && s_haveAny && s_last == can) {
            return;
        }
        s_last    = can;
        s_haveAny = true;
        const std::uint32_t price = cfg.costMode == OS::CostMode::kCharge
                                        ? cfg.chargePerLooksMenu
                                        : cfg.goldPerLooksMenu;
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([can, price, charge = cfg.costMode == OS::CostMode::kCharge] {
                char reason[160]{};
                if (!can) {
                    std::snprintf(reason, sizeof(reason),
                                  charge ? "$MFR_MsCantAffordCharge"_T : "$MFR_MsCantAffordGold"_T, price);
                }
                MenuStudioApi::SetActionEnabled("MenuStudio.RaceMenu", can,
                                                can ? nullptr : reason);
            });
        }
    }

    bool CanAffordLooksMenu() {
        const auto& cfg = Settings::GetSingleton();
        switch (cfg.costMode) {
            case OS::CostMode::kFree:
                return true;
            case OS::CostMode::kGold: {
                const auto price = cfg.goldPerLooksMenu;
                if (price == 0) {
                    return true;
                }
                auto* const player = RE::PlayerCharacter::GetSingleton();
                if (!player) {
                    return false;
                }
                auto* const goldForm =
                    RE::TESForm::LookupByID<RE::TESBoundObject>(0x0000000F);
                if (!goldForm) {
                    return false;
                }
                const auto inv = player->GetInventory(
                    [&](RE::TESBoundObject& a_o) { return &a_o == goldForm; });
                const auto it = inv.find(goldForm);
                const auto held =
                    it != inv.end() ? static_cast<std::uint64_t>(it->second.first) : 0ull;
                return held >= price;
            }
            case OS::CostMode::kCharge: {
                const auto price = cfg.chargePerLooksMenu;
                return price == 0 || DyeUnlocks::CurrentCharge() >= price;
            }
        }
        return true;
    }

    void RefreshDyeUnlockState() {
        g_dyeUnlocksOn = Settings::GetSingleton().dyeUnlocks;

        const auto checked = DyeRules::SnapshotChecked();
        g_dyeRules         = checked.rules;
        g_dyeRulesHealthy  = checked.healthy;

        g_dyeWorld = DyeWorld::Gather(g_dyeRules, DyeUnlocks::Snapshot());

        g_dyeRefNames = DyeWorld::NameRefs(g_dyeRules);

        if (g_dyeRulesHealthy) {
            std::vector<DyePromotable> promotable;
            promotable.reserve(g_paletteCache.size());
            for (const auto& dye : g_paletteCache) {
                promotable.push_back({ dye.id, dye.rarity });
            }
            PromotionResult result;
            DyeUnlocks::With([&](DyeUnlockSet& a_set) {
                result = Promote(promotable, g_dyeRules, g_dyeWorld, a_set);
            });
            if (result.gained.empty()) {
                spdlog::info("Dye unlocks: editor-open promotion ran, nothing "
                             "newly earned.");
            } else {
                std::string named;
                for (const auto& id : result.gained) {
                    if (!named.empty()) {
                        named += ", ";
                    }
                    named += id;
                }
                spdlog::info("Dye unlocks: editor-open promotion earned {} "
                             "colour(s): {}.",
                             result.gained.size(), named);
            }
        } else {
            spdlog::warn("Dye unlocks: editor-open promotion skipped, as the rules didn't all load");
        }

        g_dyeUnlocked = DyeUnlocks::Snapshot();

        g_dyeUnreadable.clear();
        if (g_dyeRulesHealthy) {
            for (const auto& dye : g_paletteCache) {
                const auto conds = g_dyeRules.For(dye.id, dye.rarity);
                if (std::any_of(conds.begin(), conds.end(),
                                [](const DyeCondition& c) {
                                    return c.kind == DyeCondKind::kNever;
                                })) {
                    g_dyeUnreadable.insert(dye.id);
                }
            }
            if (!g_dyeUnreadable.empty()) {
                spdlog::info("Dye unlocks: {} installed colour(s) sit behind a "
                             "rule that could not be read, and show a warning "
                             "rather than a padlock.",
                             g_dyeUnreadable.size());
            }
        }
    }

    void OnOpen(bool a_restage) {
        OS::ScrollReset::Request();
        ClearBrowseDimensions();
        g_selectionEmpty = true;
        RequestWholeBodyShot();

        auto& session   = OutfitSession::GetSingleton();
        g_renaming = false;

        Collection::GetSingleton().SeedFromPlayerInventory();
        OS::Persistence::SyncSharedDyeUnlocks("opening the editor", /*publish*/ false);
        OS::Persistence::SyncSharedCollection("opening the editor", /*publish*/ false);
        if (auto* pc = RE::PlayerCharacter::GetSingleton()) {
            g_autoPresetRace.store(pc->GetRace(), std::memory_order_release);
            g_autoPresetSex.store(StyleCatalog::SexIdxOf(pc->GetActorBase()),
                                  std::memory_order_release);
            g_autoPresetValid.store(true, std::memory_order_release);
        } else {
            g_autoPresetValid.store(false, std::memory_order_release);
        }
        AutoPresets::RequestRescan();

        g_uiScale       = std::clamp(Settings::GetSingleton().uiScale,
                                     Settings::kUiScaleMin,
                                     Settings::kUiScaleMax);
        g_hoverPreview      = Settings::GetSingleton().hoverPreview;
        g_hoverPreviewCards = Settings::GetSingleton().hoverPreviewCards;
        g_hoverKey      = StyleRefKey{};
        g_hoverPending  = StyleRefKey{};
        g_armorType     = -1;   // "All types" each open
        g_hairSourceSel = -1;   // "All plugins" each open
        // Armour is the default browser dimension each open.
        g_selectedWeapon = std::nullopt;
        g_selectedHair   = false;
        g_selectedBody   = false;
        g_selectedEyes   = false;
        g_selectedBrows  = false;
        g_selectedFacial = false;
        for (auto* pane : { &g_eyesPane, &g_browsPane, &g_facialPane }) {
            pane->sourceSel    = -1;
            pane->hoverShown   = nullptr;
            pane->hoverPending = nullptr;
        }
        g_bodyHoverName.clear();
        g_bodyHoverPending.clear();
        g_selectedWeaponHand = WeaponHand::Both;
        g_favoritesOnly = false;  // "Favorites" filter is session-local, off each open
        // No hide-unfit reset here: it is persisted, and re-forcing it on at
        // each open would make the settings panel's switch look broken.
        g_matchMask     = 0;
        g_lastMatchQuery.clear();
        g_lastMatchArmorType = -1;
        g_lastMatchFavorites = false;
        // A restage after an apply stays on the page it was on, so loading a preset doesn't leave the Looks page
        if (!a_restage) {
            g_paneMode = PaneMode::kStyles;
        }
        g_showcaseSel   = -1;
        g_showcaseHover = -1;
        g_showcaseHoverPending = -1;
        g_showcaseMenuPreset   = -1;
        g_showcaseMenuAsk      = false;
        g_pendingDelete = -1;
        // Cleared with it: an index into a library that has since been edited,
        // or belongs to a different character, is worse than no index.
        g_tabMenuOutfit = -1;
        Tutorial::OnEditorOpened();
        g_dyeSel = DyeSel{};
        g_pendingPick = DyeChannel{};
        g_paletteCache = DyePalette::Snapshot();
        g_historyCache = DyeHistory::Snapshot().Entries();
        g_historyDirty.store(false, std::memory_order_relaxed);
        RefreshDyeUnlockState();
        g_footNote.clear();
        g_myDyeName.clear();

        g_targetLibrary = OutfitLibrary{};
        g_fitReady.store(true, std::memory_order_release);
        BuildTargetList();
        if (const auto list = g_targetList.load(std::memory_order_acquire); list && !list->empty()) {
            g_target = (*list)[0];  // the player entry
        } else {
            g_target = EditTarget{};
        }
        g_targetIndex = 0;

        const auto snap = session.SnapshotLibrary();
        if (const auto* active = snap.Active()) {
            g_staged = *active;
        } else {
            g_staged      = Outfit{};
            g_staged.name = "$MFR_StateEquipped"_T;
        }
        g_dirty = false;
        g_history.Reset(g_staged);  // undo baseline = the outfit we opened on
        RefreshStagedClaims();
        g_forceSelect = OutfitTabs::ForcedSelectionForActive(snap.ActiveIndex());
        g_justOpened  = true;

        g_wornMask         = 0;
        g_engineWeaponMask = 0;
        g_shieldObjectFree = false;
        g_gold     = 0;
        g_charge   = g_dyeUnlocked.Charge();
        g_soulGems = SoulGems::Available();
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            for (std::uint32_t bit = 0; bit < 32; ++bit) {
                if (player->GetWornArmor(static_cast<Slot>(1u << bit))) {
                    g_wornMask |= 1u << bit;
                }
            }
            // Opening resets the target to the player, so this is the player's
            // answer; SwitchTarget re-takes it for whoever is picked next.
            g_engineWeaponMask = EngineWeaponClassMask(player);
            g_shieldObjectFree = ShieldObjectFree(player);
            if (auto* goldForm = RE::TESForm::LookupByID<RE::TESBoundObject>(0x0000000F)) {
                const auto inv = player->GetInventory(
                    [&](RE::TESBoundObject& a_o) { return &a_o == goldForm; });
                if (const auto it = inv.find(goldForm);
                    it != inv.end() && it->second.first > 0) {
                    g_gold = static_cast<std::uint64_t>(it->second.first);
                }
            }
        }
        RefreshBodyPresets();
#if defined(FR_BODY_STUDIO)
        BodyStudioUI::OnOpen(g_bodyPresets);
#endif
        session.BeginStaging(g_staged);
        g_rulesModeApplied = false;

        RE::ActorHandle wanted;
        {
            std::scoped_lock l(g_openOnMutex);
            wanted        = g_openOnActor;
            g_openOnActor = RE::ActorHandle{};
        }
        if (wanted) {
            int found = -1;
            if (const auto list = g_targetList.load(std::memory_order_acquire); list) {
                for (std::size_t i = 0; i < list->size(); ++i) {
                    if ((*list)[i].handle == wanted) {
                        found = static_cast<int>(i);
                        break;
                    }
                }
            }
            if (found > 0) {
                spdlog::info("EditorUI: opening on the actor the player was looking at "
                             "(roster slot {}).", found);
                SwitchTarget(session, found);
            } else {
                spdlog::info(
                    "EditorUI: the actor under the crosshair isn't in the roster, so the editor opens on the player");
            }
        }
    }

    void OnClose() {
        EndCharFlash(DyeFlash::Teardown::kEditorClosed);
        EndDyeHoverPreview(DyePreview::Teardown::kEditorClosed);
        g_dyeMarkDwell.Forget();
        g_lookMarkDwell.Forget();
        WeaponPreview::SetShieldRowActive(false);
        g_shieldRowWas = false;
        WeaponPreview::Clear();
        // Closing without Apply reverts: nothing is committed until the button.
        g_renaming = false;  // see OnOpen
        CrashGuard::ClearPreviewing();
        g_hoverKey     = StyleRefKey{};
        g_hoverPending = StyleRefKey{};
        g_showcaseHover = -1;
        g_showcaseHoverPending = -1;
#if defined(FR_BODY_STUDIO)
        BodyStudioUI::OnClose(CurrentTargetActor());
        if (g_paneMode == PaneMode::kBodyStudio) {
            RestoreStagedBody(CurrentTargetActor());
        }
#endif
        ShapeUI::OnClose(CurrentTargetActor());
        g_hideOutfit = false;
        g_autoHidden = false;
        OutfitSession::GetSingleton().SetBareBodyPreview(false, true);
        OutfitSession::GetSingleton().DiscardStaging();
        g_dirty = false;

        if (RE::PlayerCharacter::GetSingleton()) {
            StyleCatalog::GetSingleton().RefreshFit();
        }
        // Next open starts on the player (OnOpen rebuilds the roster anyway; this
        // keeps any stray Draw between close and the next open on the player).
        g_target      = EditTarget{};
        g_targetIndex = 0;
        OS::MenuStudioApi::SetFramedCompanionDeferred(RE::ActorHandle{});
        ReleaseShotFocus();          // stop Menu Studio circling whatever we aimed it at
        OS::CameraFrame::Release();  // Show Player In Inventory's camera back
        g_fitReady.store(true, std::memory_order_release);
    }

    namespace {
        struct TableSort {
            std::uint32_t col{ 0 };
            bool          asc{ true };
        };

        constexpr int kHeaderRow = 1;

        TableSort g_stylesSort;
        TableSort g_hairSort;
        TableSort g_eyesSort;
        TableSort g_browsSort;
        TableSort g_facialSort;
        std::map<HeadPart::Slot, TableSort> g_slotSorts;

        // The sort state behind a kind. Total, unlike HeadPartPaneFor: hair
        // predates the pane struct but has always had its own sort.
        [[nodiscard]] TableSort& HeadPartSortFor(HeadPart::Kind a_kind) {
            switch (a_kind) {
                case HeadPart::Kind::kHair:       return g_hairSort;
                case HeadPart::Kind::kEyes:       return g_eyesSort;
                case HeadPart::Kind::kBrows:      return g_browsSort;
                case HeadPart::Kind::kFacialHair: return g_facialSort;
            }
            return g_hairSort;  // unreachable, see StagedHeadPartKey
        }
        TableSort g_bodySort;

        void SortHeaderCell(const char* a_label, std::uint32_t a_col, TableSort& a_sort) {
            FUCK::TableNextColumn();
            std::string cap = a_label;
            if (a_sort.col == a_col) {
                cap += "  ";
                cap += std::string(a_sort.asc ? ICON_FA_CARET_UP : ICON_FA_CARET_DOWN);
            }
            FUCK::PushID(static_cast<int>(a_col));
            if (FUCK::Selectable(cap.c_str(), false)) {
                if (a_sort.col == a_col) {
                    a_sort.asc = !a_sort.asc;
                } else {
                    a_sort.col = a_col;
                    a_sort.asc = true;
                }
            }
            FUCK::PopID();
        }

        [[nodiscard]] std::vector<std::string> WrapToWidth(const char* a_text, float a_width) {
            std::vector<std::string> out;
            const std::string        text = a_text;
            if (a_width <= 0.0f) {
                return out;
            }
            const auto width = [&text](std::size_t a_b, std::size_t a_e) {
                return FUCK::CalcTextSize(text.c_str() + a_b, text.c_str() + a_e).x;
            };
            std::size_t start = 0;
            while (start < text.size()) {
                std::size_t best = std::string::npos;
                for (std::size_t sp = text.find(' ', start); sp != std::string::npos;
                     sp = text.find(' ', sp + 1)) {
                    if (width(start, sp) > a_width) {
                        break;
                    }
                    best = sp;
                }
                std::size_t end = text.size();
                if (width(start, end) > a_width && best != std::string::npos) {
                    end = best;
                }
                out.push_back(text.substr(start, end - start));
                start = (end < text.size()) ? end + 1 : end;
            }
            return out;
        }

        void DrawCentredNotice(const std::vector<std::string>& a_paragraphs) {
            const float pad   = OS::ui::WindowPadding().y * 2.0f;
            const float avail = FUCK::GetContentRegionAvail().x;
            const float availY = FUCK::GetContentRegionAvail().y;
            const float baseX = FUCK::GetCursorPos().x;

            std::vector<std::vector<std::string>> lines;
            lines.reserve(a_paragraphs.size());
            for (const auto& p : a_paragraphs) {
                lines.push_back(WrapToWidth(p.c_str(), avail));
            }
            const float lineH = OS::ui::FontSize() + OS::ui::ItemSpacing().y;
            std::size_t nLines = 0;
            for (const auto& l : lines) {
                nLines += l.size();
            }
            const float blockH = static_cast<float>(nLines) * lineH + pad * 0.5f;
            if (availY > blockH) {
                FUCK::SetCursorPosY(FUCK::GetCursorPos().y + (availY - blockH) * 0.5f);
            }

            bool first = true;
            for (const auto& block : lines) {
                if (!first) {
                    FUCK::Dummy(ImVec2(0.0f, pad * 0.5f));
                }
                first = false;
                for (const auto& line : block) {
                    FUCK::SetCursorPosX(baseX +
                                        (avail - FUCK::CalcTextSize(line.c_str()).x) * 0.5f);
                    FUCK::TextDisabled("%s", line.c_str());
                }
            }
        }

        void DrawNoSelectionHint() {
            DrawCentredNotice({ "$MFR_PickRowPrompt1"_T, "$MFR_PickRowPrompt2"_T });
        }

        using OS::PreviewCardUI::PreviewCardDesc;
        using OS::PreviewCardUI::PreviewCardResult;
        using OS::PreviewCardUI::DrawCardGrid;

        // The scene pointer is read synchronously (Request copies), so a caller
        // may point it at a stack-local identity.
    }  // namespace  (closed so the card gets external linkage)

    PreviewCardResult DrawPreviewCardImpl(const PreviewCardDesc& a_desc) {
            FUCK::PushID(static_cast<int>(a_desc.pushId));

            FUCK::CardDesc card;
            card.id        = "##card";
            card.name      = a_desc.name ? a_desc.name->c_str() : nullptr;
            card.nameColor = ImGui::ColorConvertU32ToFloat4(a_desc.nameCol);
            card.side      = a_desc.side;
            card.selected  = a_desc.selected;
            card.showStar  = a_desc.showStar;
            card.favourite = a_desc.favourite;
            card.tooltipPicture = std::round(256.0f * FUCK::GetResolutionScale());  // shown large over its tooltip

            // A rendered scene, a flat picture, or what's happening to either. Nothing at all is a cross
            if (a_desc.scene) {
                const auto key = PreviewCache::Request(*a_desc.scene, a_desc.orderHint,
                                                       a_desc.name ? std::string_view{ *a_desc.name } : std::string_view{});
                if (const auto tex = PreviewCache::Texture(key)) {
                    card.image = reinterpret_cast<void*>(tex);
                    card.alpha = PreviewCache::RevealAlpha(key);
                } else {
                    card.state = PreviewCache::Failed(key) ? FUCK::ImageState::kFailed : FUCK::ImageState::kLoading;
                }
            } else if (a_desc.flat) {
                card.image = reinterpret_cast<void*>(a_desc.flatImage);
                card.state = a_desc.flatFailed ? FUCK::ImageState::kFailed : FUCK::ImageState::kLoading;
            } else if (a_desc.emptyGlyph && *a_desc.emptyGlyph) {
                card.glyph = a_desc.emptyGlyph;
            } else {
                card.state = FUCK::ImageState::kFailed;
            }

            const auto   res     = FUCK::Card(card);
            const ImVec2 cardMin = FUCK::GetItemRectMin();
            const ImVec2 cardMax = FUCK::GetItemRectMax();

            PreviewCardResult r;
            r.clicked        = res.clicked;
            r.hovered        = res.hovered;
            r.nameTrimmed    = res.nameCut;
            r.starHovered    = res.starHovered;
            r.favouriteAsked = res.favouriteAsked;
            if (res.starHovered) {
                FUCK::SetTooltip(a_desc.favourite ? "$MFR_Unfavorite"_T : "$MFR_Favorite"_T);
            }

            // Fitting Room's own marks on the picture
            const ImVec2 pMin = res.pictureMin;
            const ImVec2 pMax = res.pictureMax;
            const float  pad  = std::max(2.0f, a_desc.side * 0.04f);
            const auto   markGlyph = [&](const std::string& a_glyph, const ImVec2& a_pos) {
                const float ring  = std::max(1.0f, OS::ui::FontSize() * 0.045f);
                const ImU32 dark  = IM_COL32(0, 0, 0, 150);
                const char* begin = a_glyph.c_str();
                const char* end   = begin + a_glyph.size();
                for (int dy = -1; dy <= 1; dy += 2) {
                    for (int dx = -1; dx <= 1; dx += 2) {
                        OS::ui::TextAt(ImVec2(a_pos.x + dx * ring, a_pos.y + dy * ring), dark, begin, end, false);
                    }
                }
                OS::ui::TextAt(a_pos, OS::ui::Col(kGold), begin, end, false);
            };

            // New content: a gold fold in the top right corner, opposite the star
            if (a_desc.isNew) {
                const float  lip      = std::max(1.0f, FUCK::GetResolutionScale());
                const float  rounding = std::min(OS::ui::FrameRounding(), a_desc.side * 0.5f);
                const float  fold     = std::max(rounding, a_desc.side * 0.12f);
                const ImVec2 a{ pMax.x - fold, pMin.y };
                const ImVec2 b{ pMax.x, pMin.y + fold };
                FUCK::DrawLine(a, b, ImVec4(0.0f, 0.0f, 0.0f, 0.47f), lip * 5.0f);
                FUCK::DrawLine(a, b, kGold, lip * 3.0f);
            }

            // The character's default: a pin in the bottom left
            if (a_desc.isDefault) {
                markGlyph(std::string(ICON_FA_THUMBTACK), ImVec2(pMin.x + pad, pMax.y - pad - OS::ui::FontSize()));
            }

            // Takes a restart: an arrow in the bottom right
            if (a_desc.needsRestart) {
                const std::string arrow = ICON_FA_ARROW_ROTATE_RIGHT;
                const ImVec2      aSz   = FUCK::CalcTextSize(arrow.c_str());
                markGlyph(arrow, ImVec2(pMax.x - pad - aSz.x, pMax.y - pad - OS::ui::FontSize()));
            }

            // A mark is laid out as text, so the grid's next card would sit on its line. The card is the last item again
            if (a_desc.isDefault || a_desc.needsRestart) {
                FUCK::SetCursorScreenPos(cardMin);
                FUCK::Dummy(ImVec2(cardMax.x - cardMin.x, cardMax.y - cardMin.y));
            }

            FUCK::PopID();
            return r;
        }

    namespace {
        void DrawHairTable() {
            RE::Actor* const subject = CurrentTargetActor();
            if (!subject) {
                return;
            }
            auto* const currentPart = CurrentHairStyleOf(subject);

            std::vector<const HairStyle::Entry*> rows;
            rows.reserve(g_hairStyles.size());
            for (const auto& e : g_hairStyles) {
                if (HeadListEntryPasses(e, g_hairSourceSel, g_hairSources)) {
                    rows.push_back(&e);
                }
            }

            RE::BGSHeadPart* frameHairHover    = nullptr;
            bool             frameAnyHairHover = false;

            enum Col : ImGuiID { kColHairName = 0, kColHairSource = 1 };
            const auto kFlags = FUCK::TableFlags::kSortable | FUCK::TableFlags::kRowBg |
                                FUCK::TableFlags::kBordersInnerH |
                                FUCK::TableFlags::kSizingStretchProp;
            if (g_hairSort.col != kColHairName || !g_hairSort.asc) {
                const bool asc = g_hairSort.asc;
                const auto col = g_hairSort.col;
                std::ranges::sort(rows, [&](const HairStyle::Entry* a,
                                            const HairStyle::Entry* b) {
                    const std::string& x = col == kColHairSource ? a->source : a->name;
                    const std::string& y = col == kColHairSource ? b->source : b->name;
                    if (x != y) {
                        return asc ? x < y : y < x;
                    }
                    // Form ID breaks every tie, so the order is total and a
                    // re-sort never shuffles equal rows around.
                    return a->part->GetFormID() < b->part->GetFormID();
                });
            }

            const DefaultMark hairDflt =
                DefaultMarkFor(subject, HeadPart::Kind::kHair, g_staged.hairStyle);

            if (Settings::GetSingleton().previewGrid) {
                const float side =
                    OS::ui::FontSize() * Settings::GetSingleton().previewCardScale;
                DrawCardGrid(rows.size(), side, [&](std::size_t a_i, float a_side) {
                    const auto* e       = rows[a_i];
                    const auto  hairKey = KeyOfHeadPart(e->part);
                    const bool declined =
                        !subject->IsPlayerRef() && NpcHair::IsUnsupported(e->part);
                    const bool isDefault = hairDflt.part && e->part == hairDflt.part;
                    const bool selected  = (!g_staged.hairStyle.Empty() &&
                                           g_staged.hairStyle == hairKey) ||
                                          (isDefault && hairDflt.worn);

                    PreviewCardDesc d;
                    d.pushId  = e->part->GetFormID();
                    d.side    = a_side;
                    d.name    = &e->name;
                    d.nameCol = OS::ui::Col(declined ? ImGuiCol_TextDisabled
                                                     : ImGuiCol_Text);
                    PreviewGrid::SceneIdentity id;
                    if (!e->modelPaths.empty() && !hairKey.modName.empty()) {
                        id.plugin      = hairKey.modName;
                        id.localFormId = hairKey.localFormID;
                        if (const char* edid = e->part->GetFormEditorID();
                            edid && *edid) {
                            id.editorId = edid;
                        }
                        id.modelPaths = e->modelPaths;
                        id.swaps      = e->swaps;  // TNAM, if any
                        id.kind       = PreviewGrid::SceneKind::kHair;
                        d.scene       = &id;
                    }
                    d.orderHint = static_cast<std::uint32_t>(a_i);
                    d.selected  = selected;
                    d.isDefault = isDefault;

                    d.showStar  = true;
                    d.favourite = Favorites::IsFavorite(hairKey);

                    const auto r = DrawPreviewCard(d);
                    if (r.favouriteAsked) {
                        Favorites::Toggle(hairKey);
                        return;
                    }
                    if (!declined && r.hovered) {
                        frameHairHover    = e->part;
                        frameAnyHairHover = true;
                    }
                    if (r.hovered) {
                        if (declined) {
                            const char* declineText;
                            if (!NpcHair::IsSessionUnsupported(e->part)) {
                                declineText = "$MFR_HairStyleTooManyBones"_T;
                            } else if (!FsmpBridge::IsAvailable()) {
                                declineText = "$MFR_HairStyleSmpUnavailable"_T;
                            } else {
                                declineText = "$MFR_HairStyleSmpFailed"_T;
                            }
                            OS::ui::SetTooltipF(declineText);
                        } else {
                            OS::ui::SetTooltipF("%s\n%s", e->name.c_str(),
                                                e->source.empty() ? "?"
                                                                  : PluginName(e->source).c_str());
                        }
                    }
                    if (r.clicked && !declined) {
                        g_staged.hairStyle = hairKey;
                        g_hairHoverKey     = StyleRefKey{};
                        Push();
                    }
                });
            } else if (FUCK::BeginTable("hair_tbl", 2, kFlags, ImVec2(0.0f, 0.0f))) {
                FUCK::TableSetupColumn("$MFR_Name"_T,
                                       FUCK::TableColumnFlags::kWidthStretch |
                                           FUCK::TableColumnFlags::kDefaultSort |
                                           FUCK::TableColumnFlags::kNoHide,
                                       0.66f, kColHairName);
                FUCK::TableSetupColumn("$MFR_ColPlugin"_T, FUCK::TableColumnFlags::kWidthStretch,
                                       0.34f, kColHairSource);
                FUCK::TableNextRow(kHeaderRow);
                SortHeaderCell("$MFR_Name"_T, kColHairName, g_hairSort);
                SortHeaderCell("$MFR_ColPlugin"_T, kColHairSource, g_hairSort);

                for (const auto* e : rows) {
                    FUCK::TableNextRow();
                    FUCK::TableNextColumn();  // Name column (first)
                    FUCK::PushID(static_cast<int>(e->part->GetFormID()));
                    const bool isDefault = hairDflt.part && e->part == hairDflt.part;
                    const bool selected  = (!g_staged.hairStyle.Empty() &&
                                           g_staged.hairStyle == KeyOfHeadPart(e->part)) ||
                                          (isDefault && hairDflt.worn);
                    const bool declined =
                        !subject->IsPlayerRef() && NpcHair::IsUnsupported(e->part);
                    FUCK::BeginDisabled(declined);
                    bool hairClicked = FUCK::Selectable("##row", selected,
                                                        ImGuiSelectableFlags_SpanAllColumns);
                    const bool   hairHovered = FUCK::IsItemHovered();
                    const auto   hairKey     = KeyOfHeadPart(e->part);
                    const ImVec2 hrMin       = FUCK::GetItemRectMin();
                    const ImVec2 hrMax       = FUCK::GetItemRectMax();
                    if (RowFavoriteStar(Favorites::IsFavorite(hairKey), hairHovered)) {
                        if (hairClicked) {  // the click was the star, not the row
                            Favorites::Toggle(hairKey);
                            hairClicked = false;
                        }
                    }
                    {
                        const float starW = OS::ui::FontSize() + OS::ui::ItemSpacing().x;
                        const float ny = hrMin.y + (hrMax.y - hrMin.y - OS::ui::FontSize()) * 0.5f;
                        float nameX = hrMin.x + starW;
                        if (isDefault) {
                            const std::string pin = ICON_FA_THUMBTACK;
                            OS::ui::TextAt(ImVec2(nameX, ny), OS::ui::Col(kGold),
                                           pin.c_str(), pin.c_str() + pin.size(), false);
                            nameX += FUCK::CalcTextSize(pin.c_str()).x +
                                     OS::ui::ItemSpacing().x;
                        }
                        TextWithSearchMatch(ImVec2(nameX, ny), e->name, g_search,
                                            OS::ui::Col(declined ? ImGuiCol_TextDisabled
                                                                 : ImGuiCol_Text));
                    }
                    if (hairClicked) {
                        g_staged.hairStyle = hairKey;
                        g_hairHoverKey     = StyleRefKey{};
                        Push();
                    }
                    if (!declined && hairHovered) {
                        frameHairHover    = e->part;
                        frameAnyHairHover = true;
                    }
                    FUCK::EndDisabled();
                    if (declined && FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        const char* declineText;
                        if (!NpcHair::IsSessionUnsupported(e->part)) {
                            declineText = "$MFR_HairStyleTooManyBones"_T;
                        } else if (!FsmpBridge::IsAvailable()) {
                            declineText = "$MFR_HairStyleSmpUnavailable"_T;
                        } else {
                            declineText = "$MFR_HairStyleSmpFailed"_T;
                        }
                        OS::ui::SetTooltipF(declineText);
                    }
                    if (FUCK::TableNextColumn()) {  // Plugin column
                        FUCK::TextDisabled("%s", e->source.empty() ? "?" : e->source.c_str());
                    }
                    FUCK::PopID();
                }
                FUCK::EndTable();
            }

            const double now = FUCK::GetTime();
            // HoverPreviewOn, not g_hoverPreview: this table draws as rows or as
            // cards and the two answer different keys.
            const bool hairHoverOn = HoverPreviewOn();
            if (hairHoverOn && frameAnyHairHover && frameHairHover != currentPart) {
                const auto key = KeyOfHeadPart(frameHairHover);
                if (!(key == g_hairHoverKey)) {
                    if (!(key == g_hairHoverPending)) {
                        g_hairHoverPending      = key;
                        g_hairHoverPendingSince = now;
                    } else if (now - g_hairHoverPendingSince >= 0.18) {
                        ApplyHairStyleTo(subject, frameHairHover);
                        g_hairHoverKey = key;
                    }
                }
            } else if (!frameAnyHairHover || !hairHoverOn) {
                g_hairHoverPending = StyleRefKey{};
                if (!g_hairHoverKey.Empty()) {
                    RestoreStagedHairStyle(subject);
                    g_hairHoverKey = StyleRefKey{};
                }
            }
        }

        struct HeadPartDim {
            HeadPart::Slot                slot{};
            std::optional<HeadPart::Kind> kind{};  // set for the four engine names
            HeadPartPane*                 pane{ nullptr };
            TableSort*                    sort{ nullptr };
            PreviewGrid::SceneKind        scene{ PreviewGrid::SceneKind::kHair };
            bool                          hoverPreview{ true };

            [[nodiscard]] StyleRefKey Staged() const {
                return kind ? StagedHeadPartKey(*kind) : g_staged.CustomHeadPart(slot);
            }
            void Commit(const StyleRefKey& a_key) const {
                if (kind) {
                    StagedHeadPartKey(*kind) = a_key;
                } else {
                    g_staged.SetCustomHeadPart(slot, a_key);
                }
            }
        };

        [[nodiscard]] HeadPartDim DimForKind(HeadPart::Kind a_kind) {
            HeadPartDim d;
            d.slot  = HeadPart::SlotOf(a_kind);
            d.kind  = a_kind;
            d.pane  = HeadPartPaneFor(a_kind);
            d.sort  = &HeadPartSortFor(a_kind);
            d.scene = SceneKindFor(a_kind);
            return d;
        }

        [[nodiscard]] HeadPartDim DimForSlot(HeadPart::Slot a_slot) {
            HeadPartDim d;
            d.slot = a_slot;
            d.pane = &g_slotPanes[a_slot];
            d.sort         = &g_slotSorts[a_slot];
            d.scene        = PreviewGrid::SceneKind::kHeadPart;  // framed on the part itself, wherever it sits
            d.hoverPreview = false;
            return d;
        }

        [[nodiscard]] std::optional<HeadPartDim> SelectedHeadPartDim() {
            if (const auto kind = SelectedHeadPartKind()) {
                return DimForKind(*kind);
            }
            if (g_selectedSlot) {
                return DimForSlot(*g_selectedSlot);
            }
            return std::nullopt;
        }

        void DrawHeadPartTable(const HeadPartDim& a_dim) {
            HeadPartPane* const panePtr = a_dim.pane;
            if (!panePtr) {
                return;  // hair draws through DrawHairTable, which owns its own state
            }
            HeadPartPane& pane = *panePtr;
            TableSort&    sort = *a_dim.sort;

            RE::Actor* const subject = CurrentTargetActor();
            if (!subject || !(a_dim.kind ? CanEditHeadPartKind(subject, *a_dim.kind)
                                         : HeadPart::CanEdit(subject))) {
                return;
            }
            const bool npcRoute = a_dim.kind && NpcHeadPartRoute(subject, *a_dim.kind);

            RE::BGSHeadPart* const committed = ResolveStyleRefHeadPart(a_dim.Staged());

            const DefaultMark dflt =
                a_dim.kind ? DefaultMarkFor(subject, *a_dim.kind, a_dim.Staged())
                           : DefaultMarkForSlot(subject, a_dim.slot, a_dim.Staged());

            std::vector<const HeadPart::Entry*> rows;
            rows.reserve(pane.parts.size());
            for (const auto& e : pane.parts) {
                if (HeadListEntryPasses(e, pane.sourceSel, pane.sources)) {
                    rows.push_back(&e);
                }
            }

            RE::BGSHeadPart* frameHover    = nullptr;
            bool             frameAnyHover = false;

            enum Col : ImGuiID { kColPartName = 0, kColPartSource = 1 };
            const auto kFlags = FUCK::TableFlags::kSortable | FUCK::TableFlags::kRowBg |
                                FUCK::TableFlags::kBordersInnerH |
                                FUCK::TableFlags::kSizingStretchProp;
            if (sort.col != kColPartName || !sort.asc) {
                const bool asc = sort.asc;
                const auto col = sort.col;
                std::ranges::sort(rows, [&](const HeadPart::Entry* a,
                                            const HeadPart::Entry* b) {
                    const std::string& x = col == kColPartSource ? a->source : a->name;
                    const std::string& y = col == kColPartSource ? b->source : b->name;
                    if (x != y) {
                        return asc ? x < y : y < x;
                    }
                    // Form ID breaks every tie, so the order is total and a
                    // re-sort never shuffles equal rows around.
                    return a->part->GetFormID() < b->part->GetFormID();
                });
            }

            if (Settings::GetSingleton().previewGrid) {
                const float side =
                    OS::ui::FontSize() * Settings::GetSingleton().previewCardScale;
                DrawCardGrid(rows.size(), side, [&](std::size_t a_i, float a_side) {
                    const auto* e   = rows[a_i];
                    const auto  key = KeyOfHeadPart(e->part);
                    const bool isDefault = dflt.part && e->part == dflt.part;
                    const bool selected  = (committed && e->part == committed) ||
                                          (isDefault && dflt.worn);

                    PreviewCardDesc d;
                    d.pushId  = e->part->GetFormID();
                    d.side    = a_side;
                    d.name    = &e->name;
                    d.nameCol = OS::ui::Col(ImGuiCol_Text);
                    PreviewGrid::SceneIdentity id;
                    if (!e->modelPaths.empty() && !key.modName.empty()) {
                        id.plugin      = key.modName;
                        id.localFormId = key.localFormID;
                        if (const char* edid = e->part->GetFormEditorID();
                            edid && *edid) {
                            id.editorId = edid;
                        }
                        id.modelPaths = e->modelPaths;
                        id.swaps      = e->swaps;  // TNAM, if any
                        id.kind       = a_dim.scene;
                        d.scene       = &id;
                    }
                    d.orderHint = static_cast<std::uint32_t>(a_i);
                    d.selected  = selected;
                    d.isDefault = isDefault;

                    d.showStar  = true;
                    d.favourite = Favorites::IsFavorite(key);

                    const auto r = DrawPreviewCard(d);
                    if (r.favouriteAsked) {
                        Favorites::Toggle(key);
                        return;
                    }
                    if (r.hovered) {
                        frameHover    = e->part;
                        frameAnyHover = true;
                        OS::ui::SetTooltipF("%s\n%s", e->name.c_str(),
                                            e->source.empty() ? "?" : PluginName(e->source).c_str());
                    }
                    if (r.clicked) {
                        a_dim.Commit(key);
                        pane.hoverShown           = nullptr;
                        Push();
                    }
                });
            } else if (FUCK::BeginTable("headpart_tbl", 2, kFlags, ImVec2(0.0f, 0.0f))) {
                FUCK::TableSetupColumn("$MFR_Name"_T,
                                       FUCK::TableColumnFlags::kWidthStretch |
                                           FUCK::TableColumnFlags::kDefaultSort |
                                           FUCK::TableColumnFlags::kNoHide,
                                       0.66f, kColPartName);
                FUCK::TableSetupColumn("$MFR_ColPlugin"_T, FUCK::TableColumnFlags::kWidthStretch,
                                       0.34f, kColPartSource);
                FUCK::TableNextRow(kHeaderRow);
                SortHeaderCell("$MFR_Name"_T, kColPartName, sort);
                SortHeaderCell("$MFR_ColPlugin"_T, kColPartSource, sort);

                for (const auto* e : rows) {
                    FUCK::TableNextRow();
                    FUCK::TableNextColumn();  // Name column (first)
                    FUCK::PushID(static_cast<int>(e->part->GetFormID()));
                    const bool isDefault = dflt.part && e->part == dflt.part;
                    const bool selected  = (committed && e->part == committed) ||
                                          (isDefault && dflt.worn);
                    bool clicked = FUCK::Selectable("##row", selected,
                                                    ImGuiSelectableFlags_SpanAllColumns);
                    const bool   hovered = FUCK::IsItemHovered();
                    const auto   key     = KeyOfHeadPart(e->part);
                    const ImVec2 rMin    = FUCK::GetItemRectMin();
                    const ImVec2 rMax    = FUCK::GetItemRectMax();
                    if (RowFavoriteStar(Favorites::IsFavorite(key), hovered)) {
                        if (clicked) {  // the click was the star, not the row
                            Favorites::Toggle(key);
                            clicked = false;
                        }
                    }
                    {
                        const float starW = OS::ui::FontSize() + OS::ui::ItemSpacing().x;
                        const float ny = rMin.y + (rMax.y - rMin.y - OS::ui::FontSize()) * 0.5f;
                        float nameX = rMin.x + starW;
                        if (isDefault) {
                            const std::string pin = ICON_FA_THUMBTACK;
                            OS::ui::TextAt(ImVec2(nameX, ny), OS::ui::Col(kGold),
                                           pin.c_str(), pin.c_str() + pin.size(), false);
                            nameX += FUCK::CalcTextSize(pin.c_str()).x +
                                     OS::ui::ItemSpacing().x;
                        }
                        TextWithSearchMatch(ImVec2(nameX, ny), e->name, g_search,
                                            OS::ui::Col(ImGuiCol_Text));
                    }
                    if (clicked) {
                        a_dim.Commit(KeyOfHeadPart(e->part));
                        pane.hoverShown           = nullptr;
                        Push();
                    }
                    if (hovered) {
                        frameHover    = e->part;
                        frameAnyHover = true;
                    }
                    if (FUCK::TableNextColumn()) {  // Plugin column
                        FUCK::TextDisabled("%s", e->source.empty() ? "?" : e->source.c_str());
                    }
                    FUCK::PopID();
                }
                FUCK::EndTable();
            }

            RE::BGSHeadPart* worn = nullptr;
            if (npcRoute) {
                worn = NpcHair::AppliedTo(subject, *a_dim.kind);
            }
            if (!worn) {
                worn = HeadPart::CurrentForSlot(subject, a_dim.slot);
            }
            const double now = FUCK::GetTime();
            // HoverPreviewOn for DrawHairTable's reason: rows and cards are two
            // views of this table and they answer different keys.
            const bool partHoverOn = a_dim.hoverPreview && HoverPreviewOn();
            if (partHoverOn && frameAnyHover && frameHover != worn) {
                if (frameHover != pane.hoverShown) {
                    if (frameHover != pane.hoverPending) {
                        pane.hoverPending      = frameHover;
                        pane.hoverPendingSince = now;
                    } else if (now - pane.hoverPendingSince >= 0.18) {
                        if (npcRoute) {
                            NpcHair::Apply(subject, frameHover);
                        } else {
                            HeadPart::ApplySlot(subject, a_dim.slot, frameHover);
                        }
                        pane.hoverShown = frameHover;
                    }
                }
            } else if (!frameAnyHover || !partHoverOn) {
                pane.hoverPending = nullptr;
                if (pane.hoverShown) {
                    if (npcRoute) {
                        RestoreStagedNpcHeadPart(subject, *a_dim.kind);
                    } else {
                        RestoreStagedHeadPartSlot(subject, a_dim.slot);
                    }
                    pane.hoverShown = nullptr;
                }
            }
        }

        // A picker the pane's width and a few rows tall: saturation across and brightness down at the current hue, and a hue bar under
        // it, as FUCK's own is a large square. The hue's kept between frames, as a grey colour has none to read back
        bool DrawCompactPicker(float a_rgb[3]) {
            static float s_hue = 0.0f;
            float        h = 0.0f, s = 0.0f, v = 0.0f;
            ImGui::ColorConvertRGBtoHSV(a_rgb[0], a_rgb[1], a_rgb[2], h, s, v);
            if (s > 0.001f && v > 0.001f) {
                s_hue = h;
            }

            const float  w      = std::max(1.0f, FUCK::GetContentRegionAvail().x);
            const float  boxH   = OS::ui::FontSize() * 3.2f;
            const float  barH   = OS::ui::FontSize() * 0.7f;
            const float  gap    = 3.0f * FUCK::GetResolutionScale();
            bool changed = false;

            const ImVec2 boxMin = FUCK::GetCursorScreenPos();
            static_cast<void>(FUCK::InvisibleButton("##svbox", ImVec2(w, boxH)));
            if (FUCK::IsItemActive()) {
                const ImVec2 m = FUCK::GetMousePos();
                s       = std::clamp((m.x - boxMin.x) / w, 0.0f, 1.0f);
                v       = 1.0f - std::clamp((m.y - boxMin.y) / boxH, 0.0f, 1.0f);
                h       = s_hue;
                changed = true;
            }
            // Built as ImGui's picker is, one pixel a strip so no cells show
            {
                float hr = 0.0f, hg = 0.0f, hb = 0.0f;
                ImGui::ColorConvertHSVtoRGB(s_hue, 1.0f, 1.0f, hr, hg, hb);
                FUCK::DrawRectFilled(boxMin, ImVec2(boxMin.x + w, boxMin.y + boxH), ImVec4(hr, hg, hb, 1.0f));
                for (float x = 0.0f; x < w; x += 1.0f) {
                    const float x1 = std::min(x + 1.0f, w);
                    FUCK::DrawRectFilled(ImVec2(boxMin.x + x, boxMin.y), ImVec2(boxMin.x + x1, boxMin.y + boxH),
                                         ImVec4(1.0f, 1.0f, 1.0f, 1.0f - (x + 0.5f) / w));
                }
                for (float y = 0.0f; y < boxH; y += 1.0f) {
                    const float y1 = std::min(y + 1.0f, boxH);
                    FUCK::DrawRectFilled(ImVec2(boxMin.x, boxMin.y + y), ImVec2(boxMin.x + w, boxMin.y + y1),
                                         ImVec4(0.0f, 0.0f, 0.0f, (y + 0.5f) / boxH));
                }
            }
            // Where the colour sits, ringed in whichever of black or white shows against it
            const ImVec2 dot{ boxMin.x + s * w, boxMin.y + (1.0f - v) * boxH };
            const float  ring = OS::ui::FontSize() * 0.25f;
            FUCK::DrawCircle(dot, ring, v > 0.6f ? ImVec4(0, 0, 0, 1) : ImVec4(1, 1, 1, 1), 0, 2.0f * FUCK::GetResolutionScale());

            FUCK::SetCursorScreenPos(ImVec2(boxMin.x, boxMin.y + boxH + gap));
            const ImVec2 barMin = FUCK::GetCursorScreenPos();
            static_cast<void>(FUCK::InvisibleButton("##huebar", ImVec2(w, barH)));
            if (FUCK::IsItemActive()) {
                s_hue   = std::clamp((FUCK::GetMousePos().x - barMin.x) / w, 0.0f, 0.9999f);
                h       = s_hue;
                // A grey picked from has no colour to turn, so it takes some
                if (s < 0.05f) {
                    s = 0.75f;
                }
                if (v < 0.05f) {
                    v = 0.75f;
                }
                changed = true;
            }
            for (float x = 0.0f; x < w; x += 1.0f) {
                float r = 0.0f, g = 0.0f, b = 0.0f;
                ImGui::ColorConvertHSVtoRGB((x + 0.5f) / w, 1.0f, 1.0f, r, g, b);
                FUCK::DrawRectFilled(ImVec2(barMin.x + x, barMin.y), ImVec2(barMin.x + std::min(x + 1.0f, w), barMin.y + barH),
                                     ImVec4(r, g, b, 1.0f));
            }
            const float hx = barMin.x + s_hue * w;
            FUCK::DrawLine(ImVec2(hx, barMin.y - gap * 0.5f), ImVec2(hx, barMin.y + barH + gap * 0.5f), ImVec4(1, 1, 1, 1),
                           2.0f * FUCK::GetResolutionScale());

            if (changed) {
                ImGui::ColorConvertHSVtoRGB(h, s, v, a_rgb[0], a_rgb[1], a_rgb[2]);
            }
            return changed;
        }

        void DrawDyeTile(const DyeTile& a_tile, float a_tileW, float a_tileH,
                         float a_swatchW, float a_swatchH, std::size_t a_perRow,
                         const std::optional<HairTint>& a_naturalHair) {
            const char* idKind = "";
            int         idNum  = 0;
            switch (a_tile.target) {
                case DyeTarget::kArmour:
                    idKind = "armour";
                    idNum  = static_cast<int>(a_tile.bit);
                    break;
                case DyeTarget::kWeapon:
                    idKind = "weapon";
                    idNum  = static_cast<int>(a_tile.weaponClass) * 8 +
                             static_cast<int>(a_tile.weaponHand);
                    break;
                case DyeTarget::kHair:
                    idKind = "hair";
                    idNum  = 0;
                    break;
                case DyeTarget::kEyes:
                    idKind = "eyes";
                    idNum  = 0;
                    break;
                case DyeTarget::kHeadPart:
                    idKind = "headextras";
                    idNum  = 0;
                    break;
            }
            FUCK::PushID(idKind);
            FUCK::PushID(idNum);

            const char*   slotKey  = "";
            const char* slotIcon = ICON_FA_CUBE;
            const char* slotGameIcon = nullptr;
            switch (a_tile.target) {
                case DyeTarget::kArmour:
                    for (const auto& r : kSlots) {
                        if (r.bit == a_tile.bit) {
                            slotKey  = r.key;
                            slotIcon = r.icon;
                            break;
                        }
                    }
                    break;
                case DyeTarget::kWeapon:
                    slotKey  = ClassLabelKey(a_tile.weaponClass);
                    slotIcon = kWeaponIcon[static_cast<std::size_t>(a_tile.weaponClass)];
                    slotGameIcon = GameIcons::ForWeapon(a_tile.weaponClass);
                    break;
                case DyeTarget::kHair:
                    slotKey  = "$MFR_Dye_Hair";
                    slotIcon = ICON_FA_USER;
                    slotGameIcon = GameIcons::ForHairColour();
                    break;
                case DyeTarget::kEyes:
                    // The glyph, as there's no game icon for eyes
                    slotKey  = "$MFR_Dye_Eyes";
                    slotIcon = ICON_FA_EYE;
                    break;
                case DyeTarget::kHeadPart:
                    slotKey  = "$MFR_Sec_HeadExtras";
                    slotIcon = ICON_FA_USER;
                    break;
            }
            std::string title = FUCK::Translate(slotKey);
            if (a_tile.target == DyeTarget::kWeapon && a_tile.handSplit) {
                title += a_tile.weaponHand == WeaponHand::Left ? " (L)" : " (R)";
            }

            const ImVec2 origin = FUCK::GetCursorScreenPos();
            const ImVec2 tMin   = origin;
            const ImVec2 tMax{ origin.x + a_tileW, origin.y + a_tileH };

            OS::ui::FrameFilled(tMin, tMax, OS::ui::Col(ImGuiCol_FrameBg));

            const float pad = OS::ui::FramePadding().x;
            if (slotGameIcon) {
                GameIcons::DrawAt(slotGameIcon, ImVec2(tMin.x + pad, tMin.y + pad), OS::ui::FontSize(),
                                  OS::ui::Col(ImGuiCol_Text));
            } else {
                OS::ui::TextAt(ImVec2(tMin.x + pad, tMin.y + pad),
                               OS::ui::Col(ImGuiCol_Text),
                               slotIcon);
            }
            OS::ui::TextAt(ImVec2(tMin.x + pad + OS::ui::FontSize() * 1.6f, tMin.y + pad),
                           OS::ui::Col(ImGuiCol_Text), title.c_str());

            const float gap     = 3.0f * FUCK::GetResolutionScale();
            const float gridTop = tMin.y + pad + OS::ui::FontSize() * 1.35f;
            const auto  count   = a_tile.stripes.size();
            const std::size_t perRow = std::max<std::size_t>(1, a_perRow);

            for (std::size_t i = 0; i < count; ++i) {
                const auto& st = a_tile.stripes[i];
                FUCK::PushID(static_cast<int>(i));

                // The index splits into a column and a row.
                const float x0 = tMin.x + pad +
                                 static_cast<float>(i % perRow) * (a_swatchW + gap);
                const float y0 = gridTop +
                                 static_cast<float>(i / perRow) * (a_swatchH + gap);
                FUCK::SetCursorScreenPos(ImVec2(x0, y0));
                const bool hitClick  = FUCK::InvisibleButton(
                    "##stripe", ImVec2(std::max(1.0f, a_swatchW), std::max(1.0f, a_swatchH)));
                const ImVec2 sMin    = FUCK::GetItemRectMin();
                const ImVec2 sMax    = FUCK::GetItemRectMax();
                const bool   hit     = hitClick;
                // A dyed stripe drags its dye to another, finish and all, as the palette's swatches do
                if (st.colour.set && st.dyeable && FUCK::BeginDragDropSource()) {
                    FUCK::SetDragDropPayload(kDyeDragType, &st.colour, sizeof(st.colour));
                    DrawDragSwatch(st.colour, title.c_str());
                    FUCK::EndDragDropSource();
                }
                const bool hot = FUCK::IsItemHovered();
                const bool held = FUCK::IsItemActive();

                // A colour dropped here lands on this stripe: a palette dye with
                // its finish, or a plain colour from a recent swatch or a picker
                if (st.dyeable && FUCK::BeginDragDropTarget()) {
                    const auto sel = DyeSelFor(a_tile, st);
                    if (const auto* dyeDrop = FUCK::AcceptDragDropPayload(kDyeDragType)) {
                        DyeChannel dropped{};
                        std::memcpy(&dropped, dyeDrop->Data, sizeof(dropped));
                        SetStagedDyeChannel(sel, ApplyPaletteDye(StagedDyeChannel(sel), dropped));
                        Push();
                        EditorStyle::PlayUISound("UIMenuOK");
                    } else {
                        const auto* colDrop = FUCK::AcceptDragDropPayload("_COL4F");
                        if (!colDrop) {
                            colDrop = FUCK::AcceptDragDropPayload("_COL3F");
                        }
                        if (colDrop) {
                            const auto* c  = static_cast<const float*>(colDrop->Data);
                            auto        ch = StagedDyeChannel(sel);
                            ch.set         = true;
                            ch.r           = static_cast<std::uint8_t>(std::clamp(c[0], 0.0f, 1.0f) * 255.0f + 0.5f);
                            ch.g           = static_cast<std::uint8_t>(std::clamp(c[1], 0.0f, 1.0f) * 255.0f + 0.5f);
                            ch.b           = static_cast<std::uint8_t>(std::clamp(c[2], 0.0f, 1.0f) * 255.0f + 0.5f);
                            SetStagedDyeChannel(sel, ch);
                            Push();
                            EditorStyle::PlayUISound("UIMenuOK");
                        }
                    }
                    FUCK::EndDragDropTarget();
                }

                const bool selected = SameStripe(g_dyeSel, a_tile, st);
                // The palette swatches' rounding, so both sides of the page match
                const float round = std::clamp(OS::ui::FrameRounding(), 0.0f, (sMax.x - sMin.x) * 0.5f);

                if (st.colour.set) {
                    ImVec4 fill{ st.colour.r / 255.0f, st.colour.g / 255.0f,
                                 st.colour.b / 255.0f, 1.0f };
                    const float mul = held ? 0.85f : hot ? 1.15f : 1.0f;
                    fill.x = std::min(fill.x * mul, 1.0f);
                    fill.y = std::min(fill.y * mul, 1.0f);
                    fill.z = std::min(fill.z * mul, 1.0f);
                    if (!st.dyeable) {
                        fill.w = 0.5f;
                    }
                    OS::ui::RectFilled(sMin, sMax, OS::ui::Col(fill), round);
                    if (st.colour.secondSet) {
                        ImVec4 second{ st.colour.r2 / 255.0f, st.colour.g2 / 255.0f,
                                       st.colour.b2 / 255.0f, fill.w };
                        second.x = std::min(second.x * mul, 1.0f);
                        second.y = std::min(second.y * mul, 1.0f);
                        second.z = std::min(second.z * mul, 1.0f);
                        DrawLowerRightHalf(sMin, sMax, round, second);
                    }
                } else if (st.target == DyeTarget::kHair && a_naturalHair) {
                    ImVec4 fill{ a_naturalHair->r / 255.0f, a_naturalHair->g / 255.0f,
                                 a_naturalHair->b / 255.0f, 1.0f };
                    const float mul = held ? 0.85f : hot ? 1.15f : 1.0f;
                    fill.x = std::min(fill.x * mul, 1.0f);
                    fill.y = std::min(fill.y * mul, 1.0f);
                    fill.z = std::min(fill.z * mul, 1.0f);
                    OS::ui::RectFilled(sMin, sMax, OS::ui::Col(fill), round);
                } else {
                    // An empty stripe must not look like a black one
                    const float mul = held ? 0.85f : hot ? 1.15f : 1.0f;
                    const auto  grey = [mul](float v, float a) {
                        return OS::ui::Col(ImVec4{ std::min(v * mul, 1.0f),
                                                   std::min(v * mul, 1.0f),
                                                   std::min(v * mul, 1.0f), a });
                    };
                    OS::ui::RectFilled(sMin, sMax, grey(0.16f, 1.0f), round);
                    if (st.dyeable) {
                        // Pulled in off the rounded corners, which a hatch line would cross
                        const float k = round * (1.0f - 0.70710678f);
                        OS::ui::HatchRect(ImVec2(sMin.x + k, sMin.y + k), ImVec2(sMax.x - k, sMax.y - k),
                                          grey(0.47f, 1.0f),
                                          OS::ui::FontSize() * 0.45f,
                                          std::max(1.0f, FUCK::GetResolutionScale() * 2.0f));
                    }
                }

                FUCK::DrawRect(sMin, sMax,
                               selected ? FUCK::GetThemeColor(FUCK::ThemeColor::kTabBorderActive)
                                        : OS::ui::StyleColor(ImGuiCol_Border),
                               round,
                               std::max(1.0f, FUCK::GetResolutionScale()) *
                                   (selected ? 2.0f : 1.0f));

                if (hot) {
                    std::string tip = st.label;
                    if (tip.empty()) {
                        const auto eyeTip = [&]() -> std::string {
                            switch (static_cast<int>(st.channel)) {
                                case 0:
                                    return title + "\n" +
                                           FUCK::Translate("$MFR_Dye_EyesTip");
                                case 1:
                                    return std::string(
                                               FUCK::Translate("$MFR_Dye_Sclera")) +
                                           "\n" + FUCK::Translate("$MFR_Dye_ScleraTip");
                                case 2:
                                    return std::string(
                                               FUCK::Translate("$MFR_Dye_EyeSecond")) +
                                           "\n" +
                                           FUCK::Translate("$MFR_Dye_EyeSecondTip");
                                default:
                                    return {};
                            }
                        };
                        tip = st.target == DyeTarget::kHeadPart
                                  ? HeadPartStripeName(st)
                              : st.target == DyeTarget::kHair
                                  ? title + "\n" + FUCK::Translate("$MFR_Dye_HairTip")
                              : st.target == DyeTarget::kEyes
                                  ? eyeTip()
                                  : DyeChannelFallbackName(
                                        static_cast<std::size_t>(st.channel));
                    }
                    if (!st.dyeable) {
                        if (const char* key = DyeSkipKey(st.reason)) {
                            if (!tip.empty()) {
                                tip += "\n";
                            }
                            tip += FUCK::Translate(key);
                        }
                    } else if (st.reflective &&
                               Settings::GetSingleton().EffectiveDyeRung() == 0) {
                        if (!tip.empty()) {
                            tip += "\n";
                        }
                        tip += "$MFR_Dye_ReflectiveNote"_T;
                    }
                    if (st.colour.set) {
                        const auto applied =
                            DyePalette::FindAppliedIn(g_paletteCache, st.colour);
                        if (applied.dye) {
                            char named[192];
                            std::snprintf(named, sizeof(named), "$MFR_Dye_AppliedWith"_T,
                                          applied.dye->name.c_str());
                            if (!tip.empty()) {
                                tip += "\n";
                            }
                            tip += named;
                        }
                    }
                    if (!tip.empty()) {
                        OS::ui::SetTooltipF("%s", tip.c_str());
                    }
                }

                if (hit && st.dyeable) {
                    SelectDyeStripe(a_tile, st);
                    // The first half of the gesture the dye tutorial teaches.
                    Tutorial::NotifyAction(Tutorial::Action::kSelectedDyeStripe);
                    g_dyeSelFlash = kDyeSelFlashSecs;
                    if (!selected) {
                        EditorStyle::PlayUISound("UIMenuFocus");
                    }
                    const auto ch     = static_cast<std::size_t>(st.channel);
                    const bool isHead = st.target == DyeTarget::kHeadPart;
                    const bool arms   = isHead ? !st.headPart.Empty()
                                               : DyeFlash::WorthFlashing(ch, a_tile.shapeCount);
                    if (arms) {
                        DyeFlash::Key key{};
                        key.target      = a_tile.target;
                        key.slotBit     = a_tile.bit;
                        key.weaponClass = a_tile.weaponClass;
                        key.weaponHand  = a_tile.weaponHand;
                        key.channel     = ch;
                        const bool            isPlayer = !g_target.npc.has_value();
                        const RE::ActorHandle handle   = g_target.handle;
                        g_charFlashKey      = key;
                        g_charFlashArmed    = true;
                        g_charFlashStart    = FUCK::GetTime();
                        g_charFlashPulses   = DyeFlash::kBurstPulses;
                        g_charFlashUntil    = g_charFlashStart + DyeFlash::kHoldSeconds;
                        g_charFlashLastMult = -1.0f;
                        if (auto* task = SKSE::GetTaskInterface()) {
                            if (isHead) {
                                // The key crosses, not the part pointer, and the editor id is read on the game thread
                                const StyleRefKey part = st.headPart;
                                task->AddTask([isPlayer, handle, part, ch] {
                                    auto* const actor =
                                        isPlayer ? RE::PlayerCharacter::GetSingleton()
                                                 : handle.get().get();
                                    auto* const hp = ResolveStyleRefHeadPart(part);
                                    OutfitDye::FlashHeadPart(
                                        actor, hp ? hp->GetFormEditorID() : nullptr, ch);
                                });
                            } else {
                                task->AddTask([isPlayer, handle, key] {
                                    auto* const actor =
                                        isPlayer ? RE::PlayerCharacter::GetSingleton()
                                                 : handle.get().get();
                                    OutfitDye::FlashChannel(actor, key);
                                });
                            }
                        }
                    }
                    if (!arms && !isHead) {
                        g_charFlashNoteUntil = FUCK::GetTime() + 3.0;
                    }
                }
                if (hot && FUCK::IsMouseClicked(1) && st.colour.set) {
                    SetStagedDyeChannel(DyeSelFor(a_tile, st), DyeChannel{});
                    Push();
                    EditorStyle::PlayUISound("UIMenuFocus");
                }

                if (hot && FUCK::IsMouseClicked(2) && g_dyeClipboardSet && st.dyeable) {
                    SetStagedDyeChannel(DyeSelFor(a_tile, st), g_dyeClipboard);
                    Push();
                    EditorStyle::PlayUISound("UIMenuOK");
                }

                FUCK::PopID();
            }

            FUCK::SetCursorScreenPos(origin);
            FUCK::Dummy(ImVec2(a_tileW, a_tileH));
            FUCK::PopID();
            FUCK::PopID();
        }

        [[nodiscard]] bool DyeClearXAt(const char* a_id, const ImVec2& a_p0, float a_w,
                                       float a_h, bool a_enabled, const char* a_tip) {
            FUCK::SetCursorScreenPos(a_p0);
            const bool clicked = FUCK::InvisibleButton(a_id, ImVec2(a_w, a_h));
            const bool hovered = FUCK::IsItemHovered();
            ImVec4     col     = FUCK::GetStyleColorVec4(ImGuiCol_Text);
            if (!a_enabled) {
                col.w *= 0.35f;
            }
            const ImVec4 border = (hovered && a_enabled)
                                      ? col
                                      : ImVec4(col.x, col.y, col.z, col.w * 0.45f);
            FUCK::DrawThemedRect(ImVec2(a_p0.x + 1.0f, a_p0.y + 1.0f),
                           ImVec2(a_p0.x + a_w - 1.0f, a_p0.y + a_h - 1.0f), border, OS::ui::FrameRounding(), 1.0f);
            const std::string glyph = ICON_FA_XMARK;
            const ImVec2      gsz   = FUCK::CalcTextSize(glyph.c_str());
            OS::ui::TextAt(ImVec2(a_p0.x + (a_w - gsz.x) * 0.5f,
                                  a_p0.y + (a_h - gsz.y) * 0.5f),
                           OS::ui::Col(col), glyph.c_str());
            if (hovered && a_tip) {
                FUCK::SetTooltip(a_tip);
            }
            return clicked && a_enabled;
        }

        [[nodiscard]] float DyeClearRowH(float a_rowTopY) {
            const float frameH   = FUCK::GetFrameHeight();
            const float measured = FUCK::GetItemRectMax().y - a_rowTopY;
            return (measured >= frameH * 0.5f && measured <= frameH * 2.0f) ? measured
                                                                            : frameH;
        }

        [[nodiscard]] std::string DyeDeedLabel(const std::string& a_deed) {
            if (a_deed == kDeedChannelsDyed) {
                return "$MFR_Dye_DeedChannels"_T;
            }
            // The prefix is plumbing and must not reach the player
            if (const auto stat = StatNameFromDeed(a_deed)) {
                return std::string(*stat);
            }
            return a_deed;
        }

        [[nodiscard]] std::string DyeClauseLine(const DyeClause& a_clause,
                                                bool             a_marker = true) {
            std::string body;
            switch (a_clause.kind) {
            case DyeCondKind::kLevel:
                body = OS::ui::FormatF("$MFR_Dye_ReqLevel"_T, a_clause.required);
                break;
            case DyeCondKind::kSkill:
                body = OS::ui::FormatF(
                    "$MFR_Dye_ReqSkill"_T,
                    a_clause.subject.empty() ? "$MFR_Dye_ReqSkillUnknown"_T
                                             : a_clause.subject.c_str(),
                    a_clause.required);
                break;
            case DyeCondKind::kDeed:
                body = OS::ui::FormatF("$MFR_Dye_ReqDeed"_T,
                                       DyeDeedLabel(a_clause.subject).c_str(),
                                       a_clause.required);
                break;
            case DyeCondKind::kLocationCleared: {
                const auto it =
                    g_dyeRefNames.find(QuestRef{ a_clause.subject, a_clause.formId });
                body = it != g_dyeRefNames.end()
                           ? OS::ui::FormatF("$MFR_Dye_ReqLocationNamed"_T,
                                             it->second.c_str())
                           : OS::ui::FormatF("$MFR_Dye_ReqLocationCleared"_T,
                                             a_clause.subject.c_str());
                break;
            }
            case DyeCondKind::kQuest: {
                const auto it =
                    g_dyeRefNames.find(QuestRef{ a_clause.subject, a_clause.formId });
                body = it != g_dyeRefNames.end()
                           ? OS::ui::FormatF("$MFR_Dye_ReqQuestNamed"_T,
                                             it->second.c_str())
                           : OS::ui::FormatF("$MFR_Dye_ReqQuest"_T,
                                             a_clause.subject.c_str());
                break;
            }
            case DyeCondKind::kAlways:
            case DyeCondKind::kNever:
                return {};
            }
            return a_marker ? (a_clause.met ? "[x] " : "[ ] ") + body : body;
        }

        [[nodiscard]] std::string DyeSwatchTooltip(const Dye& a_dye, bool a_locked) {
            std::string tip = a_dye.name;
            if (!a_locked) {
                if (!g_dyeRulesHealthy) {
                    return tip;
                }
                const auto earned = DescribeDyeRequirements(
                    g_dyeRules.For(a_dye.id, a_dye.rarity), g_dyeWorld);
                if (earned.unreadable || earned.clauses.empty()) {
                    return tip;
                }
                tip += "\n";
                tip += "$MFR_Dye_EarnedHeader"_T;
                constexpr std::size_t kMaxEarnedShown = 10;
                for (std::size_t i = 0; i < earned.clauses.size() && i < kMaxEarnedShown;
                     ++i) {
                    const auto line = DyeClauseLine(earned.clauses[i], false);
                    if (!line.empty()) {
                        tip += "\n" + line;
                    }
                }
                if (earned.clauses.size() > kMaxEarnedShown) {
                    tip += "\n" + OS::ui::FormatF(
                                      "$MFR_Dye_ReqMore"_T,
                                      static_cast<unsigned>(earned.clauses.size() -
                                                            kMaxEarnedShown));
                }
                return tip;
            }

            if (!g_dyeRulesHealthy) {
                return tip + "\n" + "$MFR_Dye_LockedFrozen"_T;
            }

            const auto req = DescribeDyeRequirements(
                g_dyeRules.For(a_dye.id, a_dye.rarity), g_dyeWorld);

            if (req.unreadable) {
                return tip + "\n" + "$MFR_Dye_LockedUnreadable"_T;
            }

            // Locked with nothing to list
            if (req.clauses.empty()) {
                return tip + "\n" + "$MFR_Dye_LockedNoRule"_T;
            }

            tip += "\n";
            tip += "$MFR_Dye_LockedHeader"_T;
            constexpr std::size_t kMaxShown = 10;
            for (std::size_t i = 0; i < req.clauses.size() && i < kMaxShown; ++i) {
                const auto line = DyeClauseLine(req.clauses[i]);
                if (!line.empty()) {
                    tip += "\n" + line;
                }
            }
            if (req.clauses.size() > kMaxShown) {
                tip += "\n" + OS::ui::FormatF(
                                  "$MFR_Dye_ReqMore"_T,
                                  static_cast<unsigned>(req.clauses.size() -
                                                        kMaxShown));
            }
            return tip;
        }

        struct DyeRarityBucket {
            int         rank{ 0 };
            std::string key;    // what two spellings of one rarity agree on
            std::string label;  // what the player reads
        };

        [[nodiscard]] DyeRarityBucket DyeRarityOf(const std::string& a_rarity) {
            std::string key;
            key.reserve(a_rarity.size());
            for (const char c : a_rarity) {
                key.push_back(
                    static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }

            struct Known {
                const char* key;
                int         rank;
                const char* label;
            };
            static constexpr Known kKnown[] = {
                { "common", 1, "$MFR_Dye_RarityCommon" },
                { "uncommon", 2, "$MFR_Dye_RarityUncommon" },
                { "rare", 3, "$MFR_Dye_RarityRare" },
                { "material", 5, "$MFR_Dye_RarityMaterial" },
                { "dye stamp", 6, "$MFR_Dye_RarityStamp" },
            };

            if (key.empty()) {
                return { 0, key, FUCK::Translate("$MFR_Dye_RarityStandard") };
            }
            for (const auto& k : kKnown) {
                if (key == k.key) {
                    return { k.rank, key, FUCK::Translate(k.label) };
                }
            }
            return { 7, key, a_rarity };
        }

        [[nodiscard]] DyeRarityBucket DyeBucketOf(const Dye& a_dye, bool a_favourite) {
            if (a_favourite) {
                return { -2, "favourites", FUCK::Translate("$MFR_Dye_GroupFavourites") };
            }
            if (a_dye.custom) {
                return { -1, "mydyes", FUCK::Translate("$MFR_Dye_GroupMyDyes") };
            }
            if (a_dye.colour.mode != 0 || a_dye.colour.secondSet ||
                a_dye.colour.flake > 0 || a_dye.colour.palette.Any()) {
                return { 4, "metallic", FUCK::Translate("$MFR_Dye_GroupMetallic") };
            }
            return DyeRarityOf(a_dye.rarity);
        }

        void DrawDyePane(float a_footerH) {
            if (Settings::GetSingleton().dyeUnlocks != g_dyeUnlocksOn) {
                RefreshDyeUnlockState();
            }
            FUCK::BeginChild("dye", ImVec2(0, -a_footerH), true,
                             ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse);
            if (OS::ScrollReset::Pending()) {
                FUCK::SetScrollHereY(0.0f);
            }

            FUCK::TextUnformatted("$MFR_Dye"_T);
            FUCK::Separator();

            if (g_historyDirty.exchange(false, std::memory_order_acq_rel)) {
                g_historyCache = DyeHistory::Snapshot().Entries();
            }
            if (g_paletteDirty.exchange(false, std::memory_order_acq_rel)) {
                g_paletteCache = DyePalette::Snapshot();
                RefreshDyeUnlockState();
            }

            FUCK::BeginChild("dye_body", ImVec2(0, 0), false);

            const float railW = OS::ui::FontSize() * 20.0f;
            FUCK::BeginChild("dye_left",
                             ImVec2(-(railW + OS::ui::ItemSpacing().x), 0), false);
            if (OS::ScrollReset::Pending()) {
                FUCK::SetScrollHereY(0.0f);
            }

            auto* const      actor   = CurrentTargetActor();
            const RE::FormID actorId = actor ? actor->GetFormID() : 0;
            const auto       shapes  = OutfitDye::SnapshotShapes(actorId);

            if (Settings::GetSingleton().dumpBiped) {
                std::uint32_t shapeSlots = 0;
                for (const auto& s : shapes) {
                    if (s.target == DyeTarget::kArmour) {
                        shapeSlots |= 1u << s.slotBit;
                    }
                }
                static std::uint32_t s_lastShapeSlots = 0xFFFFFFFFu;
                if (shapeSlots != s_lastShapeSlots) {
                    s_lastShapeSlots = shapeSlots;
                    spdlog::info("dye pane: armour shapes on slots {:08X}, {} shape(s) in the snapshot.",
                                 shapeSlots, shapes.size());
                }
            }

            (void)CollapseCloneDyes(g_staged, DyeCloneOwnersFromShapes(shapes));

            const auto tiles = DyeGrid::Build(shapes, g_staged,
                                              Settings::GetSingleton().eyeAdvancedColour);
            const auto naturalHair = HairColor::CurrentColorOf(CurrentTargetActor());

            {
                bool stillValid = false;
                for (const auto& t : tiles) {
                    if (!DyeSelOnTile(t)) {
                        continue;
                    }
                    for (const auto& st : t.stripes) {
                        if (SameStripe(g_dyeSel, t, st) && st.dyeable) {
                            stillValid = true;
                            break;
                        }
                    }
                }
                if (!stillValid) {
                    g_dyeSel = DyeSel{};
                    const auto seedFrom = [&tiles](bool a_wantHair) {
                        for (const auto& t : tiles) {
                            const bool isHairTile = t.target == DyeTarget::kHair;
                            if (isHairTile != a_wantHair) {
                                continue;
                            }
                            for (const auto& st : t.stripes) {
                                if (st.dyeable) {
                                    SelectDyeStripe(t, st);
                                    return;
                                }
                            }
                        }
                    };

                    const int carried =
                        g_carryPanned.load(std::memory_order_relaxed)
                            ? g_carryRegion.exchange(-1, std::memory_order_relaxed)
                            : -1;
                    if (carried >= 0) {
                        const auto want = static_cast<SlotRegion>(carried);
                        for (const auto& t : tiles) {
                            if (t.target != DyeTarget::kArmour) {
                                continue;
                            }
                            const auto* row = SlotRowFor(t.bit);
                            if (!row || row->region != want) {
                                continue;
                            }
                            for (const auto& st : t.stripes) {
                                if (st.dyeable) {
                                    SelectDyeStripe(t, st);
                                    break;
                                }
                            }
                            if (g_dyeSel.Valid()) {
                                break;
                            }
                        }
                        if (!g_dyeSel.Valid() && want == SlotRegion::kArms) {
                            for (const auto& t : tiles) {
                                if (t.target != DyeTarget::kWeapon) {
                                    continue;
                                }
                                for (const auto& st : t.stripes) {
                                    if (st.dyeable) {
                                        SelectDyeStripe(t, st);
                                        break;
                                    }
                                }
                                if (g_dyeSel.Valid()) {
                                    break;
                                }
                            }
                        }
                        if (g_dyeSel.Valid()) {
                            spdlog::info("shot focus: the dye pane landed on slot group {} "
                                         "to match the framing the player built.",
                                         carried);
                        }
                    }

                    if (!g_dyeSel.Valid()) {
                        seedFrom(false);
                    }
                    if (!g_dyeSel.Valid()) {
                        seedFrom(true);
                    }

                    ResolvePageShot();
                }
            }

            const bool anyGarmentTile =
                std::any_of(tiles.begin(), tiles.end(), [](const DyeTile& t) {
                    return CountsAsGarmentTile(t.target);
                });

            {
                float nameW = 0.0f;
                for (const auto& t : tiles) {
                    switch (t.target) {
                        case DyeTarget::kArmour:
                            for (const auto& r : kSlots) {
                                if (r.bit == t.bit) {
                                    nameW = std::max(
                                        nameW,
                                        FUCK::CalcTextSize(FUCK::Translate(r.key)).x);
                                    break;
                                }
                            }
                            break;
                        case DyeTarget::kWeapon:
                            nameW = std::max(
                                nameW,
                                FUCK::CalcTextSize(
                                    FUCK::Translate(ClassLabelKey(t.weaponClass))).x +
                                    FUCK::CalcTextSize(" (L)").x);
                            break;
                        case DyeTarget::kHair:
                            nameW = std::max(
                                nameW,
                                FUCK::CalcTextSize(FUCK::Translate("$MFR_Dye_Hair")).x);
                            break;
                        case DyeTarget::kEyes:
                            nameW = std::max(
                                nameW,
                                FUCK::CalcTextSize(FUCK::Translate("$MFR_Dye_Eyes")).x);
                            break;
                        case DyeTarget::kHeadPart:
                            nameW = std::max(
                                nameW,
                                FUCK::CalcTextSize(
                                    FUCK::Translate("$MFR_Sec_HeadExtras")).x);
                            break;
                    }
                }
                // Square swatches, a tile to a row the pane's width, as the pane has the height to spare and the palette's
                // swatches are square too
                const float swatchW = OS::ui::FontSize() * 1.6f;
                const float swatchH = swatchW;
                const float gap        = 3.0f * FUCK::GetResolutionScale();
                const float pad        = OS::ui::FramePadding().x;
                std::size_t maxLive    = 1;
                for (const auto& tl : tiles) {
                    maxLive = std::max(maxLive, tl.stripes.size());
                }
                const float nameW_ = OS::ui::FontSize() * 1.6f + nameW +
                                    OS::ui::FramePadding().x * 2.0f;
                const float avail = FUCK::GetContentRegionAvail().x;
                const std::size_t perRowCap = std::max<std::size_t>(
                    1, static_cast<std::size_t>(std::max(
                           1.0f, (avail - pad * 2.0f + gap) / (swatchW + gap))));
                const std::size_t perRow = std::min(maxLive, perRowCap);
                const float needW =
                    pad * 2.0f + static_cast<float>(perRow) * (swatchW + gap) - gap;
                const float tileW = std::max({ avail, nameW_, needW });
                std::size_t maxRows = 1;
                for (const auto& tl : tiles) {
                    const auto n = std::max<std::size_t>(1, tl.stripes.size());
                    maxRows      = std::max(maxRows, (n + perRow - 1) / perRow);
                }
                const float tileH = OS::ui::FontSize() * 1.35f + pad * 2.0f +
                                    static_cast<float>(maxRows) * swatchH +
                                    static_cast<float>(maxRows - 1) * gap;
                const std::size_t cols = 1;
                for (std::size_t i = 0; i < tiles.size(); ++i) {
                    if (i > 0 && i % cols != 0) {
                        FUCK::SameLine();
                    }
                    DrawDyeTile(tiles[i], tileW, tileH, swatchW, swatchH, perRow,
                                naturalHair);
                }

                if (!anyGarmentTile) {
                    const bool anyWornShape =
                        std::any_of(shapes.begin(), shapes.end(), [](const ShapeInfo& s) {
                            return CountsAsGarmentTile(s.target);
                        });
                    FUCK::TextDisabled("%s", !anyWornShape
                                                 ? "$MFR_Dye_EmptyNothingWorn"_T
                                                 : "$MFR_Dye_EmptyNothingDyeable"_T);
                }
            }

            bool selPaintable = false;
            {
                bool valid = false;
                for (const auto& t : tiles) {
                    if (!DyeSelOnTile(t)) {
                        continue;
                    }
                    for (const auto& st : t.stripes) {
                        if (SameStripe(g_dyeSel, t, st)) {
                            valid        = true;
                            selPaintable = st.dyeable;
                            break;
                        }
                    }
                    break;
                }
                if (!valid) {
                    g_dyeSel = DyeSel{};
                }
            }

            if (g_pendingPick.set && !FUCK::IsAnyItemActive()) {
                if (IsHandPicked(g_pendingPick.r, g_pendingPick.g, g_pendingPick.b,
                                 g_paletteCache)) {
                    if (auto* task = SKSE::GetTaskInterface()) {
                        const std::uint8_t cr = g_pendingPick.r, cg = g_pendingPick.g,
                                           cb = g_pendingPick.b;
                        // DyeHistory::With is main thread only; this draw is the
                        // FUCK present thread.
                        task->AddTask([cr, cg, cb] {
                            DyeHistory::With([cr, cg, cb](DyeHistoryList& a_list) {
                                a_list.Add(cr, cg, cb);
                            });
                            g_historyDirty.store(true, std::memory_order_release);
                        });
                    }
                }
                g_pendingPick = DyeChannel{};
            }

            FUCK::EndChild();  // dye_left
            // The garment half of the page, for the cards that talk about
            // the tiles rather than about one stripe on one of them.
            Tutorial::PublishAnchor(Tutorial::Anchor::kDyeTiles,
                                    FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
            FUCK::SameLine();
            FUCK::BeginChild("dye_rail", ImVec2(0, 0), true,
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

            const ImVec2 flashMin  = FUCK::GetCursorScreenPos();
            const float  flashW    = FUCK::GetContentRegionAvail().x;
            const float  flashPad  = OS::ui::FramePadding().x;
            float        flashA    = 0.0f;
            if (g_dyeSelFlash > 0.0f) {
                g_dyeSelFlash = std::max(0.0f, g_dyeSelFlash - FUCK::GetDeltaTime());
                const float t = g_dyeSelFlash / kDyeSelFlashSecs;  // 1 -> 0
                flashA = t > 0.75f ? 1.0f : t / 0.75f;
            }

            if (flashA > 0.0f && g_dyeSelBlockH > 0.0f) {
                ImVec4 wash = OS::ui::StyleColor(ImGuiCol_ButtonActive);
                wash.w *= 0.30f * flashA;
                OS::ui::FrameFilled(
                    ImVec2(flashMin.x - flashPad, flashMin.y - flashPad),
                    ImVec2(flashMin.x + flashW + flashPad,
                           flashMin.y + g_dyeSelBlockH + flashPad),
                    OS::ui::Col(wash));
            }

            FUCK::SeparatorText("$MFR_Dye_Selection"_T);
            const bool hasSel = g_dyeSel.Valid();
            const SlotDye here = [&]() -> SlotDye {
                if (!hasSel) {
                    return {};
                }
                switch (g_dyeSel.target) {
                    case DyeTarget::kArmour:
                        return g_staged.DyeFor(g_dyeSel.bit);
                    case DyeTarget::kWeapon:
                        return g_staged.ResolvedWeaponDyeFor(g_dyeSel.cls,
                                                             g_dyeSel.hand);
                    case DyeTarget::kEyes:
                    case DyeTarget::kHair:
                        return {};
                    case DyeTarget::kHeadPart:
                        return g_staged.HeadPartDyeFor(g_dyeSel.headSlot,
                                                       g_dyeSel.headPart);
                }
                return {};  // unreachable while every case returns
            }();
            const bool anyOnSlot = hasSel && here.Any();

            std::size_t shapeCount = 0;
            DyeFlash::Key selKey{};
            bool          selKeyOnHair = false;
            for (const auto& t : tiles) {
                if (DyeSelOnTile(t)) {
                    shapeCount         = t.shapeCount;
                    selKey.target      = t.target;
                    selKey.slotBit     = t.bit;
                    selKey.weaponClass = t.weaponClass;
                    selKey.weaponHand  = t.weaponHand;
                    selKey.channel     = static_cast<std::size_t>(g_dyeSel.channel);
                    selKeyOnHair       = t.target == DyeTarget::kHair;
                    break;
                }
            }

            constexpr float kNoResetRow = -1.0e9f;
            float           resetRowTop = kNoResetRow;

            const auto drawClearAll = [&] {
                const bool anyDyed =
                    std::any_of(tiles.begin(), tiles.end(), [](const DyeTile& a_t) {
                        return std::any_of(a_t.stripes.begin(), a_t.stripes.end(),
                                           [](const auto& a_s) { return a_s.colour.set; });
                    });
                FUCK::PushID("dyeClearAll");
                const bool clearDisabled = !anyDyed;
                FUCK::BeginDisabled(clearDisabled);
                const auto clearAll = OS::ui::Button(
                    ICON_FA_XMARK, clearDisabled);
                FUCK::EndDisabled();
                FUCK::PopID();
                if (clearAll.clicked) {
                    for (const auto& t : tiles) {
                        for (const auto& st : t.stripes) {
                            ClearStagedDyeTile(DyeSelFor(t, st));
                        }
                    }
                    Push();  // One history entry for the whole outfit
                }
                if (clearAll.hovered) {
                    FUCK::SetTooltip((std::string("$MFR_Dye_ClearAll"_T) + "\n" +
                                      "$MFR_Dye_ClearAllTip"_T)
                                         .c_str());
                }
            };

            // What the palette will paint into, and the only place a colour is
            // typed or removed. One row rather than a control per piece.
            if (!hasSel) {
                FUCK::TextDisabled("%s", "$MFR_Dye_NoSelection"_T);
            } else {
                if (g_dyeSel.target == DyeTarget::kHair) {
                    SeedHairTintFromTarget();
                }
                auto ch = StagedDyeChannel(g_dyeSel);

                float rgb[3]{ ch.r / 255.0f, ch.g / 255.0f, ch.b / 255.0f };

                const auto commit = [&](float a_r, float a_g, float a_b) {
                    const auto nr = static_cast<std::uint8_t>(a_r * 255.0f + 0.5f);
                    const auto ng = static_cast<std::uint8_t>(a_g * 255.0f + 0.5f);
                    const auto nb = static_cast<std::uint8_t>(a_b * 255.0f + 0.5f);
                    if (ch.set && nr == ch.r && ng == ch.g && nb == ch.b) {
                        return;
                    }
                    ch.set = true;
                    ch.r   = nr;
                    ch.g   = ng;
                    ch.b   = nb;
                    SetStagedDyeChannel(g_dyeSel, ch);
                    Push();
                    Tutorial::NotifyAction(Tutorial::Action::kPickedDyeColour);
                    g_pendingPick = ch;
                };
                const auto commitStrength = [&](std::uint8_t a_strength) {
                    if (a_strength == ch.strength) {
                        return;
                    }
                    ch.strength = a_strength;
                    SetStagedDyeChannel(g_dyeSel, ch);
                    Push();
                };
                FUCK::SetNextItemWidth(-1.0f);
                const bool freeMixLocked = g_dyeUnlocksOn;
                if (!freeMixLocked) {
                const bool hexChanged =
                    FUCK::ColorEdit3("##col", rgb,
                                     ImGuiColorEditFlags_DisplayRGB |
                                         ImGuiColorEditFlags_PickerHueBar);
                if (hexChanged || FUCK::IsItemDeactivatedAfterEdit()) {
                    commit(rgb[0], rgb[1], rgb[2]);
                }
                if (DrawCompactPicker(rgb)) {
                    commit(rgb[0], rgb[1], rgb[2]);
                }
                }  // !freeMixLocked

                if (ch.set && g_dyeSel.target != DyeTarget::kHair) {
                    static int s_edit = -1;

                    int pct = s_edit >= 0 ? s_edit : DyeStrengthToPercent(ch.strength);
                    FUCK::SetNextItemWidth(FUCK::GetContentRegionAvail().x);
                    if (FUCK::SliderInt("##dyestrength", &pct, 0, 100,
                                        "$MFR_Dye_Strength"_T)) {
                        s_edit = std::clamp(pct, 0, 100);
                        commitStrength(DyeStrengthFromPercent(s_edit));
                    }
                    // Applied as it changes, and the handle keeps the dragged value
                    // until let go, so the byte's rounding can't jog it back
                    if (!FUCK::IsItemActive()) {
                        s_edit = -1;
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Dye_StrengthTip"_T);
                    }
                }
                if (g_charFlashNoteUntil > FUCK::GetTime()) {
                    FUCK::TextDisabled("%s", "$MFR_Dye_NoUse"_T);
                }

                static float  s_toolRowWidth = 0.0f;
                OS::ui::CentredRow toolRow(s_toolRowWidth);
                FUCK::PushID("dyeLift");
                const bool copyDisabled = !ch.set;
                FUCK::BeginDisabled(copyDisabled);
                const auto copyBtn = OS::ui::Button(
                    ICON_FA_EYE_DROPPER, copyDisabled);
                FUCK::EndDisabled();
                FUCK::PopID();
                if (copyBtn.clicked) {
                    g_dyeClipboard    = ch;
                    g_dyeClipboardSet = true;
                }
                if (copyBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Dye_CopyTip"_T);
                }

                FUCK::SameLine();
                FUCK::PushID("dyePasteChannel");
                const bool pasteDisabled = !g_dyeClipboardSet;
                FUCK::BeginDisabled(pasteDisabled);
                const auto pasteBtn = OS::ui::Button(
                    ICON_FA_FILL_DRIP, pasteDisabled);
                FUCK::EndDisabled();
                FUCK::PopID();
                if (pasteBtn.clicked) {
                    SetStagedDyeChannel(g_dyeSel, g_dyeClipboard);
                    Push();
                }
                if (pasteBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Dye_PasteTip"_T);
                }

                FUCK::SameLine();
                const bool fillDisabled =
                    !ch.set || !CountsAsGarmentTile(g_dyeSel.target);
                FUCK::PushID("dyePastePiece");
                FUCK::BeginDisabled(fillDisabled);
                const auto fillBtn = OS::ui::Button(
                    ICON_FA_FILL, fillDisabled);
                FUCK::EndDisabled();
                FUCK::PopID();
                if (fillBtn.clicked) {
                    const bool    railOn  = !Settings::GetSingleton().dyeReflective;
                    std::uint32_t painted = 0;
                    std::uint32_t skipped = 0;
                    for (const auto& t : tiles) {
                        if (!DyeSelOnTile(t) || !CountsAsGarmentTile(t.target)) {
                            continue;
                        }
                        const auto mask = DyeGrid::ReflectiveMask(t);
                        DyeSel     target = g_dyeSel;
                        for (const auto& st : t.stripes) {
                            const auto c = static_cast<std::size_t>(st.channel);
                            if (railOn && c < mask.size() && mask[c]) {
                                ++skipped;
                                continue;
                            }
                            target.channel = static_cast<int>(st.channel);
                            SetStagedDyeChannel(target, ch);
                            ++painted;
                        }
                    }
                    if (painted != 0) {
                        Push();  // one history entry covers the whole piece
                    } else {
                        EditorStyle::PlayUISound("UIMenuCancel");
                    }
                    spdlog::info("dye: filled the ringed colour into {} channel(s) of "
                                 "the selected piece, {} left to the metal rail "
                                 "(rail {}).",
                                 painted, skipped, railOn ? "on" : "off");
                }
                if (fillBtn.hovered) {
                    FUCK::SetTooltip((std::string("$MFR_Dye_WholePiece"_T) + "\n" +
                                      "$MFR_Dye_WholePieceTip"_T)
                                         .c_str());
                }

                FUCK::SameLine();
                FUCK::PushID("dyePasteAll");
                const bool spreadDisabled = !ch.set;
                FUCK::BeginDisabled(spreadDisabled);
                const auto spreadBtn = OS::ui::Button(
                    ICON_FA_SPRAY_CAN, spreadDisabled);
                FUCK::EndDisabled();
                FUCK::PopID();
                if (spreadBtn.clicked) {
                    const bool    railOn  = !Settings::GetSingleton().dyeReflective;
                    std::uint32_t painted = 0;
                    std::uint32_t skipped = 0;
                    for (const auto& t : tiles) {
                        if (!CountsAsGarmentTile(t.target)) {
                            continue;
                        }
                        const auto mask = DyeGrid::ReflectiveMask(t);
                        DyeSel     target{};
                        target.target    = t.target;
                        target.bit       = t.bit;
                        target.cls       = t.weaponClass;
                        target.hand      = t.weaponHand;
                        target.handSplit = t.handSplit;
                        for (const auto& st : t.stripes) {
                            const auto c = static_cast<std::size_t>(st.channel);
                            if (railOn && c < mask.size() && mask[c]) {
                                ++skipped;
                                continue;
                            }
                            target.channel = static_cast<int>(st.channel);
                            SetStagedDyeChannel(target, ch);
                            ++painted;
                        }
                    }
                    if (painted != 0) {
                        Push();  // one history entry covers the whole outfit
                    } else {
                        EditorStyle::PlayUISound("UIMenuCancel");
                    }
                    spdlog::info("dye: spread the ringed colour onto {} channel(s), "
                                 "{} left to the metal rail (rail {}).",
                                 painted, skipped, railOn ? "on" : "off");
                }
                if (spreadBtn.hovered) {
                    FUCK::SetTooltip((std::string("$MFR_Dye_AllPieces"_T) + "\n" +
                                      "$MFR_Dye_AllPiecesTip"_T)
                                         .c_str());
                }

                FUCK::SameLine();
                FUCK::PushID("dyeClearChannel");
                const bool chanDisabled = !ch.set;
                FUCK::BeginDisabled(chanDisabled);
                const auto resetChan =
                    OS::ui::Button(ICON_FA_ERASER,
                                             chanDisabled);
                FUCK::EndDisabled();
                FUCK::PopID();
                if (resetChan.clicked) {
                    SetStagedDyeChannel(g_dyeSel, DyeChannel{});
                    Push();
                }
                if (resetChan.hovered) {
                    FUCK::SetTooltip((std::string("$MFR_Dye_ResetChannel"_T) + "\n" +
                                      "$MFR_Dye_ResetChannelTip"_T)
                                         .c_str());
                }

                FUCK::SameLine();
                const bool pieceHasAny = [] {
                    switch (g_dyeSel.target) {
                        case DyeTarget::kArmour:
                            return g_staged.DyeFor(g_dyeSel.bit).Any();
                        case DyeTarget::kWeapon:
                            return g_staged
                                .ResolvedWeaponDyeFor(g_dyeSel.cls, g_dyeSel.hand)
                                .Any();
                        case DyeTarget::kHair:
                            return g_staged.hairTint.set;
                        case DyeTarget::kEyes:
                            return g_staged.eyeTint.set || g_staged.scleraTint.set ||
                                   g_staged.eyeTint2.set;
                        case DyeTarget::kHeadPart:
                            return g_staged
                                .HeadPartDyeFor(g_dyeSel.headSlot, g_dyeSel.headPart)
                                .Any();
                    }
                    return false;  // unreachable while every case returns
                }();
                FUCK::PushID("dyeClearPiece");
                FUCK::BeginDisabled(!pieceHasAny);
                const auto resetPiece =
                    OS::ui::Button(ICON_FA_ROTATE_LEFT,
                                             !pieceHasAny);
                FUCK::EndDisabled();
                FUCK::PopID();
                if (resetPiece.clicked) {
                    ClearStagedDyeTile(g_dyeSel);
                    Push();  // One history entry for the whole piece
                }
                if (resetPiece.hovered) {
                    FUCK::SetTooltip((std::string("$MFR_Dye_ResetPiece"_T) + "\n" +
                                      "$MFR_Dye_ResetPieceTip"_T)
                                         .c_str());
                }

                FUCK::SameLine();
                drawClearAll();

                if (g_dyeSel.target == DyeTarget::kHair) {
                    FUCK::SameLine();
                    // Its own id, as its glyph changes to Clear all's kTimes once set
                    FUCK::PushID("dye_hair_default_colour");
                    auto* const    subject = CurrentTargetActor();
                    const HairTint staged  = g_staged.hairTint;
                    const HairTint current =
                        subject ? DefaultLook::HairColour(subject) : HairTint{};
                    const auto same = [](const HairTint& a_lhs, const HairTint& a_rhs) {
                        return a_lhs.set == a_rhs.set && a_lhs.r == a_rhs.r &&
                               a_lhs.g == a_rhs.g && a_lhs.b == a_rhs.b;
                    };
                    const HairTint effective  = staged.set ? staged : current;
                    const bool     isDefault  = current.set && same(current, effective);
                    const bool     canSet     = subject && staged.set;
                    const LookBill bill       = OneLookBill();
                    const bool     mustPay    = !isDefault && bill.charging;
                    const bool     cantAfford = mustPay && !bill.affordable;
                    const bool     pinDisabled = (!isDefault && !canSet) || cantAfford;
                    FUCK::BeginDisabled(pinDisabled);
                    const auto pinBtn = OS::ui::Button(
                        (isDefault ? ICON_FA_XMARK : ICON_FA_THUMBTACK),
                        pinDisabled);
                    FUCK::EndDisabled();
                    if (pinBtn.clicked) {
                        if (mustPay) {
                            TakePayment(bill.mode, bill.gold, bill.charge);
                        }
                        if (isDefault) {
                            DefaultLook::SetHairColour(subject, HairTint{});
                        } else {
                            DefaultLook::SetHairColour(subject, staged);
                            g_staged.hairTint = HairTint{};
                        }
                        Push();
                    }
                    if (pinBtn.hovered) {
                        std::string tip = isDefault ? "$MFR_ClearDefaultLook"_T
                                                    : "$MFR_SetDefaultLook"_T;
                        tip += "\n";
                        tip += isDefault  ? "$MFR_ClearDefaultHairColourTip"_T
                               : canSet   ? "$MFR_SetDefaultHairColourTip"_T
                                          : "$MFR_SetDefaultHairColourNoneTip"_T;
                        if (mustPay) {
                            tip += "\n\n";
                            tip += DefaultLookPriceLine(bill, cantAfford);
                        }
                        FUCK::SetTooltip(tip.c_str());
                    }
                    FUCK::PopID();
                }

                // After the row's last button, so a button added to it needs nothing else
                resetRowTop = FUCK::GetItemRectMin().y;
                toolRow.End();

                FUCK::Separator();
                static float  s_saveRowWidth = 0.0f;
                OS::ui::CentredRow saveRow(s_saveRowWidth);
                FUCK::SetNextItemWidth(OS::ui::FontSize() * 10.0f);
                FUCK::InputText("##mydye_name", &g_myDyeName);
                FUCK::SameLine();
                const bool saveDyeDisabled = g_myDyeName.empty();
                FUCK::BeginDisabled(saveDyeDisabled);
                const auto saveDyeBtn = OS::ui::Button("$MFR_Dye_SaveAsDye"_T,
                                                             saveDyeDisabled);
                if (saveDyeBtn.clicked) {
                    Dye d;
                    d.name   = g_myDyeName;
                    d.id     = MyDyes::IdForName(g_myDyeName);
                    d.custom = true;
                    d.colour          = ch;
                    d.colour.strength = 255;
                    d.colour.player   = DyeMaterial{};
                    if (MyDyes::Save(d)) {
                        g_myDyeName.clear();
                        ReloadPaletteAfterMyDyes();
                    } else {
                        if (!MyDyes::LoadPack()) {
                            spdlog::warn(
                                "MyDyes: couldn't save dye '{}', as Dyes/custom.json doesn't parse and was left "
                                "alone. Repair or delete it",
                                d.name);
                        } else {
                            spdlog::warn("MyDyes: could not save dye '{}'.", d.name);
                        }
                        // The failed scheme Save's exact treatment:
                        // silence here reads as a dead button.
                        EditorStyle::PlayUISound("UIMenuCancel");
                    }
                }
                FUCK::EndDisabled();
                saveRow.End();
                if (saveDyeBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Dye_SaveAsDyeTip"_T);
                }

                static bool  s_specialShown = false;
                const bool   specialVisible = !freeMixLocked && ch.set &&
                                            g_dyeSel.target != DyeTarget::kHair;
                if (EditorGate::ForceSpecialFoldClosed(specialVisible, s_specialShown,
                                                       g_dyeCloseSpecialFold)) {
                    FUCK::SetNextItemOpen(false, ImGuiCond_Always);
                }
                g_dyeCloseSpecialFold = false;
                s_specialShown        = specialVisible;
                if (specialVisible &&
                    FUCK::StickyHeader("$MFR_Dye_Special"_T, nullptr, -1, 0)) {
                    const bool eyeTile = g_dyeSel.target == DyeTarget::kEyes;

                    if (!eyeTile) {
                        static const std::vector<std::string> kModeKeys{
                            "$MFR_Dye_ModeFlat",  "$MFR_Dye_ModeNacre",
                            "$MFR_Dye_ModeIridescent", "$MFR_Dye_ModeMetal",
                            "$MFR_Dye_ModeCloth", "$MFR_Dye_ModeTwoTone"
                        };
                        auto       mode     = OS::DyeRamp::ModeFromByte(ch.mode);
                        const auto prevMode = mode;
                        DrawEnumStepperRow("$MFR_Dye_Mode"_T, &mode, kModeKeys, kBlank6,
                                           "$MFR_Dye_ModeTip"_T, false);
                        if (mode != prevMode) {
                            SetStagedDyeChannel(
                                g_dyeSel, WithDyeMode(ch, static_cast<std::uint8_t>(mode)));
                            Push();
                        }
                    }

                    if (!eyeTile && OS::DyeRamp::IsMaskMode(OS::DyeRamp::ModeFromByte(ch.mode))) {
                        static int s_cutEdit = -1;
                        int pct = s_cutEdit >= 0 ? s_cutEdit : DyeStrengthToPercent(ch.cut);
                        FUCK::SetNextItemWidth(FUCK::GetContentRegionAvail().x);
                        if (FUCK::SliderInt("##dyecut", &pct, 0, 100, "$MFR_Dye_Cut"_T)) {
                            s_cutEdit = std::clamp(pct, 0, 100);
                            SetStagedDyeChannel(g_dyeSel, WithDyeCut(ch, DyeStrengthFromPercent(s_cutEdit)));
                            Push();
                        }
                        if (!FUCK::IsItemActive()) {
                            s_cutEdit = -1;  // the handle keeps the dragged value until let go
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Dye_CutTip"_T);
                        }
                    }

                    static const std::vector<std::uint8_t> kArmourBlendChoices{ 1, 2, 3,
                                                                                4, 5, 6 };
                    static const std::vector<std::string>  kArmourBlendKeys{
                        "$MFR_Dye_BlendSoftLight", "$MFR_Dye_BlendMultiply",
                        "$MFR_Dye_BlendScreen",    "$MFR_Dye_BlendOverlay",
                        "$MFR_Dye_BlendColour",    "$MFR_Dye_BlendLuminosity"
                    };
                    static const std::vector<std::string> kArmourBlendTips{
                        "$MFR_Dye_BlendSoftLightTip", "$MFR_Dye_BlendMultiplyTip",
                        "$MFR_Dye_BlendScreenTip",    "$MFR_Dye_BlendOverlayTip",
                        "$MFR_Dye_BlendColourTip",    "$MFR_Dye_BlendLuminosityTip"
                    };
                    static const std::vector<std::uint8_t> kEyeBlendChoices{ 7, 1, 2, 3,
                                                                             4, 5, 6 };
                    static const std::vector<std::string>  kEyeBlendKeys{
                        "$MFR_Dye_BlendRecolour",  "$MFR_Dye_BlendSoftLight",
                        "$MFR_Dye_BlendMultiply",  "$MFR_Dye_BlendScreen",
                        "$MFR_Dye_BlendOverlay",   "$MFR_Dye_BlendColour",
                        "$MFR_Dye_BlendLuminosity"
                    };
                    static const std::vector<std::string> kEyeBlendTips{
                        "$MFR_Dye_BlendRecolourTip",  "$MFR_Dye_BlendSoftLightTip",
                        "$MFR_Dye_BlendMultiplyTip",  "$MFR_Dye_BlendScreenTip",
                        "$MFR_Dye_BlendOverlayTip",   "$MFR_Dye_BlendColourTip",
                        "$MFR_Dye_BlendLuminosityTip"
                    };

                    auto shown = OS::DyeBlend::ChoiceFromByte(ch.blend);
                    if (shown == OS::DyeBlend::Choice::kDefault) {
                        shown = eyeTile ? OS::DyeBlend::Choice::kOverlay
                                        : OS::DyeBlend::ChoiceFromIniName(
                                              Settings::GetSingleton().dyeBlendName);
                    }

                    const bool armourRecolour =
                        !eyeTile && shown == OS::DyeBlend::Choice::kRecolour;
                    const auto& blendChoices =
                        (eyeTile || armourRecolour) ? kEyeBlendChoices : kArmourBlendChoices;
                    const auto& blendKeys =
                        (eyeTile || armourRecolour) ? kEyeBlendKeys : kArmourBlendKeys;
                    const auto& blendTips =
                        (eyeTile || armourRecolour) ? kEyeBlendTips : kArmourBlendTips;
                    int blendIdx = 0;
                    for (std::size_t i = 0; i < blendChoices.size(); ++i) {
                        if (blendChoices[i] == static_cast<std::uint8_t>(shown)) {
                            blendIdx = static_cast<int>(i);
                        }
                    }
                    const int prevBlendIdx = blendIdx;
                    DrawEnumStepperRow("$MFR_Dye_Blend"_T, &blendIdx, blendKeys,
                                       blendChoices.size() == 7 ? kBlank7 : kBlank6,
                                       nullptr, false, &blendTips);
                    if (blendIdx != prevBlendIdx) {
                        SetStagedDyeChannel(
                            g_dyeSel,
                            WithDyeBlend(ch, blendChoices[static_cast<std::size_t>(
                                                 blendIdx)]));
                        Push();
                    }

                    if (eyeTile) {
                        FUCK::TextDisabled("%s", "$MFR_Dye_BlendEyeNote"_T);
                    }

                    if (!eyeTile) {
                        FUCK::PushID("dyestop2");
                        const float  s2XW     = FUCK::GetFrameHeight();
                        const float  s2AvailW = FUCK::GetContentRegionAvail().x;
                        const ImVec2 s2RowTop = FUCK::GetCursorScreenPos();
                        FUCK::SetNextItemWidth(s2AvailW - s2XW - OS::ui::ItemSpacing().x);
                        float rgb2[3]{ ch.r2 / 255.0f, ch.g2 / 255.0f, ch.b2 / 255.0f };
                        if (FUCK::ColorEdit3("##col2", rgb2,
                                             ImGuiColorEditFlags_DisplayHex)) {
                            const auto nr =
                                static_cast<std::uint8_t>(rgb2[0] * 255.0f + 0.5f);
                            const auto ng =
                                static_cast<std::uint8_t>(rgb2[1] * 255.0f + 0.5f);
                            const auto nb =
                                static_cast<std::uint8_t>(rgb2[2] * 255.0f + 0.5f);
                            if (!(ch.secondSet && nr == ch.r2 && ng == ch.g2 &&
                                  nb == ch.b2)) {
                                SetStagedDyeChannel(g_dyeSel,
                                                    WithSecondStop(ch, nr, ng, nb));
                                Push();
                            }
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Dye_Stop2Tip"_T);
                        }
                        {
                            const float rowH = DyeClearRowH(s2RowTop.y);
                            if (DyeClearXAt("##clearstop2",
                                            ImVec2(s2RowTop.x + s2AvailW - s2XW,
                                                   s2RowTop.y),
                                            s2XW, rowH, ch.secondSet,
                                            "$MFR_Dye_Stop2ClearTip"_T)) {
                                SetStagedDyeChannel(g_dyeSel, WithoutSecondStop(ch));
                                Push();
                            }
                            FUCK::SetCursorScreenPos(
                                ImVec2(s2RowTop.x, s2RowTop.y + rowH));
                            FUCK::Dummy(ImVec2(0.0f, 0.0f));
                        }
                        FUCK::PopID();
                    }

                    if (!eyeTile) {
                        static int s_flakeEdit = -1;
                        int pct = s_flakeEdit >= 0 ? s_flakeEdit
                                                   : DyeStrengthToPercent(ch.flake);
                        FUCK::SetNextItemWidth(FUCK::GetContentRegionAvail().x);
                        if (FUCK::SliderInt("##dyeflake", &pct, 0, 100, "$MFR_Dye_Flake"_T)) {
                            s_flakeEdit = std::clamp(pct, 0, 100);
                            SetStagedDyeChannel(g_dyeSel, WithDyeFlake(ch, DyeStrengthFromPercent(s_flakeEdit)));
                            Push();
                        }
                        if (!FUCK::IsItemActive()) {
                            s_flakeEdit = -1;  // the handle keeps the dragged value until let go
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Dye_FlakeTip"_T);
                        }
                    }

                    if (!eyeTile) {
                        FUCK::PushID("dyegloss");
                        static int s_glossEdit = -1;
                        int        pct         = s_glossEdit >= 0
                                                     ? s_glossEdit
                                                     : DyeStrengthToPercent(
                                                           ch.palette.glossSet
                                                               ? ch.palette.gloss
                                                               : 128);
                        const float  glXW     = FUCK::GetFrameHeight();
                        const float  glAvailW = FUCK::GetContentRegionAvail().x;
                        const ImVec2 glRowTop = FUCK::GetCursorScreenPos();
                        FUCK::SetNextItemWidth(glAvailW - glXW - OS::ui::ItemSpacing().x);
                        if (FUCK::SliderInt("##dyegloss", &pct, 0, 100, "$MFR_Dye_Gloss"_T)) {
                            s_glossEdit = std::clamp(pct, 0, 100);
                            SetStagedDyeChannel(g_dyeSel, WithDyeGloss(ch, DyeStrengthFromPercent(s_glossEdit)));
                            Push();
                        }
                        if (!FUCK::IsItemActive()) {
                            s_glossEdit = -1;  // the handle keeps the dragged value until let go
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Dye_GlossTip"_T);
                        }
                        {
                            const float rowH = DyeClearRowH(glRowTop.y);
                            if (DyeClearXAt("##cleargloss",
                                            ImVec2(glRowTop.x + glAvailW - glXW,
                                                   glRowTop.y),
                                            glXW, rowH, ch.palette.glossSet,
                                            "$MFR_Dye_GlossClearTip"_T)) {
                                SetStagedDyeChannel(g_dyeSel, WithoutDyeGloss(ch));
                                Push();
                            }
                            FUCK::SetCursorScreenPos(
                                ImVec2(glRowTop.x, glRowTop.y + rowH));
                            FUCK::Dummy(ImVec2(0.0f, 0.0f));
                        }
                        FUCK::PopID();
                    }

                    if (!eyeTile) {
                        FUCK::PushID("dyesheen");
                        FUCK::TextDisabled("%s", "$MFR_Dye_Sheen"_T);
                        const float  shXW     = FUCK::GetFrameHeight();
                        const float  shAvailW = FUCK::GetContentRegionAvail().x;
                        const ImVec2 shRowTop = FUCK::GetCursorScreenPos();
                        FUCK::SetNextItemWidth(shAvailW - shXW - OS::ui::ItemSpacing().x);
                        float sheen[3]{ ch.palette.sheenR / 255.0f,
                                        ch.palette.sheenG / 255.0f,
                                        ch.palette.sheenB / 255.0f };
                        if (FUCK::ColorEdit3("##dyesheen", sheen,
                                             ImGuiColorEditFlags_DisplayHex)) {
                            const auto nr =
                                static_cast<std::uint8_t>(sheen[0] * 255.0f + 0.5f);
                            const auto ng =
                                static_cast<std::uint8_t>(sheen[1] * 255.0f + 0.5f);
                            const auto nb =
                                static_cast<std::uint8_t>(sheen[2] * 255.0f + 0.5f);
                            if (!(ch.palette.sheenSet && nr == ch.palette.sheenR &&
                                  ng == ch.palette.sheenG && nb == ch.palette.sheenB)) {
                                SetStagedDyeChannel(g_dyeSel, WithDyeSheen(ch, nr, ng, nb));
                                Push();
                            }
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Dye_SheenTip"_T);
                        }
                        {
                            const float rowH = DyeClearRowH(shRowTop.y);
                            if (DyeClearXAt("##clearsheen",
                                            ImVec2(shRowTop.x + shAvailW - shXW,
                                                   shRowTop.y),
                                            shXW, rowH, ch.palette.sheenSet,
                                            "$MFR_Dye_SheenClearTip"_T)) {
                                SetStagedDyeChannel(g_dyeSel, WithoutDyeSheen(ch));
                                Push();
                            }
                            FUCK::SetCursorScreenPos(
                                ImVec2(shRowTop.x, shRowTop.y + rowH));
                            FUCK::Dummy(ImVec2(0.0f, 0.0f));
                        }
                        FUCK::PopID();
                    }
                }  // Special accordion
            }

            {
                if (resetRowTop == kNoResetRow) {
                    FUCK::Spacing();
                    drawClearAll();
                }
            }

            g_dyeSelBlockH = FUCK::GetCursorScreenPos().y - flashMin.y;

            if (flashA > 0.0f) {
                ImVec4 line = FUCK::GetThemeColor(FUCK::ThemeColor::kTabBorderActive);
                line.w *= flashA;
                FUCK::DrawThemedRect(ImVec2(flashMin.x - flashPad, flashMin.y - flashPad),
                               ImVec2(flashMin.x + flashW + flashPad,
                                      flashMin.y + g_dyeSelBlockH + flashPad),
                               line, OS::ui::FrameRounding(),
                               2.0f * FUCK::GetResolutionScale());
            }

            FUCK::Separator();
            FUCK::BeginStickyList("dye_sources", ImVec2(0, 0), false);
            if (OS::ScrollReset::Pending()) {
                FUCK::SetScrollHereY(0.0f);
            }

            // ---- the colours you mixed yourself ------------------------------

            const bool recentHidden = g_dyeUnlocksOn;
            if (!recentHidden &&
                FUCK::StickyHeader("$MFR_Dye_Recent"_T, nullptr, -1, ImGuiTreeNodeFlags_DefaultOpen)) {
                if (g_historyCache.empty()) {
                    FUCK::TextDisabled("%s", "$MFR_Dye_RecentEmpty"_T);
                } else {
                    const float recentSwatch = OS::ui::FontSize() * 1.4f;
                    const int   cols         = std::max(
                        1, static_cast<int>((FUCK::GetContentRegionAvail().x + OS::ui::ItemSpacing().x) /
                                            (recentSwatch + OS::ui::ItemSpacing().x)));
                    static FUCK::ColorPalette s_recent;
                    s_recent              = FUCK::ColorPalette(static_cast<std::size_t>(cols));
                    s_recent.allowRemove  = false;
                    s_recent.acceptDrops  = false;
                    for (auto it = g_historyCache.rbegin(); it != g_historyCache.rend(); ++it) {
                        s_recent.Push(ImVec4(it->r / 255.0f, it->g / 255.0f, it->b / 255.0f, 1.0f));
                    }
                    const auto current = StagedDyeChannel(g_dyeSel);
                    ImVec4     picked  = current.set ? ImVec4(current.r / 255.0f, current.g / 255.0f, current.b / 255.0f, 1.0f)
                                                     : ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
                    FUCK::BeginDisabled(!selPaintable);
                    if (s_recent.Draw("##dye_recent", picked, recentSwatch).picked && selPaintable) {
                        auto c = current;
                        c.set  = true;
                        c.r    = static_cast<std::uint8_t>(std::clamp(picked.x, 0.0f, 1.0f) * 255.0f + 0.5f);
                        c.g    = static_cast<std::uint8_t>(std::clamp(picked.y, 0.0f, 1.0f) * 255.0f + 0.5f);
                        c.b    = static_cast<std::uint8_t>(std::clamp(picked.z, 0.0f, 1.0f) * 255.0f + 0.5f);
                        SetStagedDyeChannel(g_dyeSel, c);
                        g_dyeCloseSpecialFold = true;
                        Push();
                    }
                    FUCK::EndDisabled();
                }
            }

            if (!recentHidden) {
                FUCK::Separator();
            }

            const Dye* frameHoverSwatch = nullptr;
            const Dye* frameMarkSwatch = nullptr;
            bool requestDyeMenu = false;

            if (FUCK::StickyHeader("$MFR_Dye_Palette"_T, nullptr, -1, ImGuiTreeNodeFlags_DefaultOpen)) {
                FUCK::BeginDisabled(!selPaintable);

                std::vector<const Dye*> filtered;
                filtered.reserve(g_paletteCache.size());
                for (const auto& d : g_paletteCache) {
                    filtered.push_back(&d);
                }
                const auto lockedAt = static_cast<std::size_t>(
                    std::stable_partition(filtered.begin(), filtered.end(),
                                          [](const Dye* a_d) {
                                              return CanUseDye(a_d->id, g_dyeUnlocked,
                                                               g_dyeUnlocksOn);
                                          }) -
                    filtered.begin());

                if (g_paletteCache.empty()) {
                    FUCK::TextDisabled("%s", "$MFR_Dye_PaletteEmpty"_T);
                    // filtered is a straight copy of the cache, so an empty
                    // cache is the only empty case.
                } else {
                    const float paletteSwatch = OS::ui::FontSize() * 1.4f;

                    const float avail = FUCK::GetContentRegionAvail().x;

                    struct PaletteCell {
                        const Dye*  dye{ nullptr };
                        bool        locked{ false };
                        int         rank{ 0 };
                        std::string key;
                        std::string label;
                        DyePalette::HueKey hue{};
                        bool               favourite{ false };
                    };
                    const bool sortByHue = Settings::GetSingleton().dyeSortByHue;
                    std::vector<PaletteCell> cells;
                    cells.reserve(filtered.size());
                    for (std::size_t i = 0; i < filtered.size(); ++i) {
                        const bool fav = Favorites::IsFavoriteLine(
                            Favorites::DyeKey(filtered[i]->id));
                        auto bucket = DyeBucketOf(*filtered[i], fav);
                        cells.push_back(PaletteCell{ filtered[i], i >= lockedAt, bucket.rank,
                                                     std::move(bucket.key),
                                                     std::move(bucket.label),
                                                     DyePalette::HueKeyOf(filtered[i]->colour),
                                                     fav });
                    }
                    std::stable_sort(cells.begin(), cells.end(),
                                     [sortByHue](const PaletteCell& a_l, const PaletteCell& a_r) {
                                         if (a_l.locked != a_r.locked) {
                                             return !a_l.locked;
                                         }
                                         if (a_l.rank != a_r.rank) {
                                             return a_l.rank < a_r.rank;
                                         }
                                         if (a_l.key != a_r.key) {
                                             return a_l.key < a_r.key;
                                         }
                                         if (sortByHue) {
                                             return DyePalette::HueKeyLess(a_l.hue, a_r.hue);
                                         }
                                         return false;
                                     });
                    const auto appliedNow =
                        g_dyeSel.Valid()
                            ? DyePalette::FindAppliedIn(g_paletteCache,
                                                        StagedDyeChannel(g_dyeSel))
                            : DyePalette::AppliedMatch{};

                    if (g_dyeSel.Valid()) {
                        const auto sel = StagedDyeChannel(g_dyeSel);
                        char       line[192];
                        if (!sel.set) {
                            std::snprintf(line, sizeof(line), "%s",
                                          "$MFR_Dye_AppliedNothing"_T);
                        } else if (appliedNow.dye) {
                            std::snprintf(line, sizeof(line), "$MFR_Dye_Applied"_T,
                                          appliedNow.dye->name.c_str());
                        } else {
                            std::snprintf(line, sizeof(line), "%s",
                                          "$MFR_Dye_AppliedNone"_T);
                        }
                        FUCK::TextUnformatted(line);
                        static std::string s_lastAppliedLine;
                        if (s_lastAppliedLine != line) {
                            s_lastAppliedLine = line;
                            spdlog::info("dye pane: ringed channel says '{}' (set={}, "
                                         "palette matches={}).",
                                         line, sel.set, appliedNow.matches);
                        }
                    }

                    std::size_t groupCount = 0;
                    for (std::size_t i = 0; i < cells.size(); ++i) {
                        if (i == 0 || cells[i].locked != cells[i - 1].locked ||
                            cells[i].rank != cells[i - 1].rank ||
                            cells[i].key != cells[i - 1].key) {
                            ++groupCount;
                        }
                    }

                    std::size_t columns   = 1;
                    bool        first     = true;
                    std::size_t cellIndex = 0;
                    int         shownRank   = -1;
                    std::string shownKey    = "\x01";  // never a real key
                    bool        shownLocked = false;
                    bool        lockedSaid  = false;
                    for (const auto& cell : cells) {
                        const Dye* const dye = cell.dye;
                        if (cell.locked != shownLocked || cell.rank != shownRank ||
                            cell.key != shownKey) {
                            shownLocked = cell.locked;
                            shownRank   = cell.rank;
                            shownKey    = cell.key;
                            if (cell.locked && !lockedSaid) {
                                lockedSaid = true;
                                FUCK::Separator();
                                FUCK::SeparatorText("$MFR_Dye_LockedSection"_T);
                            }
                            if (groupCount > 1) {
                                FUCK::SeparatorText(cell.label.c_str());
                            }
                            cellIndex = 0;
                        }
                        FUCK::PushID(dye->id.c_str());

                        if (cellIndex > 0 && cellIndex % columns != 0) {
                            FUCK::SameLine();
                        }

                        const ImVec4 base{ dye->colour.r / 255.0f, dye->colour.g / 255.0f,
                                            dye->colour.b / 255.0f, 1.0f };

                        const bool locked =
                            !CanUseDye(dye->id, g_dyeUnlocked, g_dyeUnlocksOn);

                        const bool swClick = FUCK::InvisibleButton(
                            "##swatch", ImVec2(paletteSwatch, paletteSwatch));
                        if (!locked && FUCK::BeginDragDropSource()) {
                            FUCK::SetDragDropPayload(kDyeDragType, &dye->colour, sizeof(dye->colour));
                            DrawDragSwatch(dye->colour, dye->name.c_str());
                            FUCK::EndDragDropSource();
                        }
                        const ImVec2 swMin     = FUCK::GetItemRectMin();
                        const ImVec2 swMax     = FUCK::GetItemRectMax();
                        const bool   clicked   = swClick;
                        const bool   swHot     = FUCK::IsItemHovered();
                        const bool swHeld = FUCK::IsItemActive();
                        const ImVec4 fill =
                            DyeSwatchFill(base, swHot, swHeld, selPaintable, locked);
                        // The theme's rounding, as FLICK's own swatches (Recent) take it
                        const float round = std::clamp(OS::ui::FrameRounding(), 0.0f, (swMax.x - swMin.x) * 0.5f);
                        OS::ui::RectFilled(swMin, swMax, OS::ui::Col(fill), round);
                        if (dye->colour.secondSet) {
                            const ImVec4 secondBase{ dye->colour.r2 / 255.0f,
                                                     dye->colour.g2 / 255.0f,
                                                     dye->colour.b2 / 255.0f, 1.0f };
                            const ImVec4 second = DyeSwatchFill(secondBase, swHot, swHeld,
                                                               selPaintable, locked);
                            DrawLowerRightHalf(swMin, swMax, round, second);
                        }
                        FUCK::DrawRect(swMin, swMax, OS::ui::StyleColor(ImGuiCol_Border), round,
                                       std::max(1.0f, FUCK::GetResolutionScale()));

                        if (first) {
                            const float measuredW = FUCK::GetItemRectSize().x;
                            columns                = std::max<std::size_t>(
                                1, static_cast<std::size_t>(
                                       (avail + OS::ui::ItemSpacing().x) /
                                       (measuredW + OS::ui::ItemSpacing().x)));
                            first = false;
                        }

                        if (appliedNow.dye && appliedNow.dye->id == dye->id) {
                            const float th =
                                std::max(1.0f, FUCK::GetResolutionScale() * 1.5f);
                            const ImVec2 rMin{ swMin.x - th, swMin.y - th };
                            const ImVec2 rMax{ swMax.x + th, swMax.y + th };
                            FUCK::DrawRect(rMin, rMax,
                                           ImGui::ColorConvertU32ToFloat4(
                                               OS::ui::Col(ImVec4{ 0.0f, 0.0f, 0.0f, 0.65f })),
                                           round > 0.0f ? round + th : 0.0f, th * 2.0f);
                            FUCK::DrawRect(rMin, rMax,
                                           FUCK::GetThemeColor(FUCK::ThemeColor::kTabBorderActive),
                                           round > 0.0f ? round + th : 0.0f, th);
                        }

                        if (locked) {
                            const bool unreadable = g_dyeUnreadable.contains(dye->id);
                            const std::string glyph =
                                unreadable ? ICON_FA_TRIANGLE_EXCLAMATION
                                                       : ICON_FA_LOCK;
                            const ImVec2 gsz = FUCK::CalcTextSize(glyph.c_str());
                            OS::ui::TextAt(
                                ImVec2(swMin.x + ((swMax.x - swMin.x) - gsz.x) * 0.5f,
                                       swMin.y + ((swMax.y - swMin.y) - gsz.y) * 0.5f),
                                OS::ui::Col(ImGuiCol_Text), glyph.c_str(),
                                glyph.c_str() + glyph.size());
                            FUCK::SetCursorScreenPos(swMin);
                            FUCK::Dummy(ImVec2(paletteSwatch, paletteSwatch));
                        }

                        const bool showsNewMark = ShowsNewDyeMark(
                            g_dyeUnlocksOn, locked, DyeUnlocks::Acknowledged(dye->id));
                        if (showsNewMark) {
                            const float leg = (swMax.x - swMin.x) * 0.42f;
                            const float lip = std::max(1.0f, FUCK::GetResolutionScale());
                            FUCK::DrawTriangleFilled(
                                ImVec2(swMax.x - leg - lip, swMin.y),
                                ImVec2(swMax.x, swMin.y),
                                ImVec2(swMax.x, swMin.y + leg + lip),
                                ImVec4(0.0f, 0.0f, 0.0f, 0.47f));
                            FUCK::DrawTriangleFilled(ImVec2(swMax.x - leg, swMin.y),
                                                     ImVec2(swMax.x, swMin.y),
                                                     ImVec2(swMax.x, swMin.y + leg),
                                                     kGold);
                        }

                        if (swHot) {
                            if (showsNewMark) {
                                frameMarkSwatch = dye;
                            }
                            // The hover preview's candidate: any swatch, locked included, because seeing a locked
                            // colour on the piece is the feature
                            if (selPaintable && g_hoverPreview && !selKeyOnHair) {
                                frameHoverSwatch = dye;
                            }
                            if (FUCK::IsMouseClicked(1)) {
                                g_dyeMenuId        = dye->id;
                                g_dyeMenuName      = dye->name;
                                g_dyeMenuCustom    = dye->custom;
                                g_dyeMenuFavourite = cell.favourite;
                                requestDyeMenu     = true;
                            }
                            if (FUCK::IsMouseClicked(2) && selPaintable) {
                                if (locked) {
                                    EditorStyle::PlayUISound("UIMenuCancel");
                                } else {
                                    g_dyeClipboard = ApplyPaletteDye(
                                        StagedDyeChannel(g_dyeSel), dye->colour);
                                    g_dyeClipboardSet = true;
                                    EditorStyle::PlayUISound("UIMenuOK");
                                }
                            }
                            const auto tip = DyeSwatchTooltip(*dye, locked);
                            OS::ui::SetTooltipF("%s", tip.c_str());
                        }
                        if (clicked && selPaintable && locked) {
                            EditorStyle::PlayUISound("UIMenuCancel");
                        }
                        if (clicked && selPaintable) {
                            spdlog::info("DyeClick: palette swatch rgb={:02X}{:02X}{:02X} "
                                         "locked={} selValid={} target={} bit={} chan={}",
                                         dye->colour.r, dye->colour.g, dye->colour.b, locked,
                                         g_dyeSel.Valid(),
                                         static_cast<int>(g_dyeSel.target), g_dyeSel.bit,
                                         g_dyeSel.channel);
                        }
                        if (clicked && selPaintable && !locked) {
                            DyeUnlocks::Acknowledge(dye->id);
                            if (showsNewMark && !DyeUnlocks::Acknowledged(dye->id)) {
                                spdlog::warn("DyeClick: '{}' stayed unacknowledged after "
                                             "its own click (unlocksOn={}). Its gold fold "
                                             "will not clear.",
                                             dye->id, g_dyeUnlocksOn);
                            }
                            g_dyeCloseSpecialFold = true;
                            EndDyeHoverPreview(DyePreview::Teardown::kCommitted);
                            Tutorial::NotifyAction(Tutorial::Action::kPickedDyeColour);
                            SetStagedDyeChannel(
                                g_dyeSel, ApplyPaletteDye(StagedDyeChannel(g_dyeSel),
                                                          dye->colour));
                            const auto back = StagedDyeChannel(g_dyeSel);
                            spdlog::info("DyeClick:   staged now set={} rgb={:02X}{:02X}{:02X} "
                                         "mode={} secondSet={} stop2={:02X}{:02X}{:02X} "
                                         "gloss={}/{} sheen={}",
                                         back.set, back.r, back.g, back.b, back.mode,
                                         back.secondSet, back.r2, back.g2, back.b2,
                                         back.palette.glossSet, back.palette.gloss,
                                         back.palette.sheenSet);
                            Push();
                            EditorStyle::PlayUISound("UIMenuOK");
                        }
                        FUCK::PopID();
                        ++cellIndex;
                    }

                    // (no EndChild: the grid is drawn straight into the rail)
                }
                FUCK::EndDisabled();
            }  // palette accordion

            if (requestDyeMenu) {
                OS::ui::OpenContextMenu("dyeswatch");
            }
            if (OS::ui::BeginContextMenu("dyeswatch")) {
                // Player-typed text, so never a format string.
                FUCK::TextDisabled("%s", g_dyeMenuName.c_str());
                FUCK::Separator();
                if (OS::ui::ContextMenuItem(g_dyeMenuFavourite
                                                ? "$MFR_Dye_Unfavourite"_T
                                                : "$MFR_Dye_Favourite"_T)) {
                    const bool nowFav =
                        Favorites::ToggleLine(Favorites::DyeKey(g_dyeMenuId));
                    spdlog::info("DyeFavourite: '{}' {}.", g_dyeMenuId,
                                 nowFav ? "starred" : "unstarred");
                }
                if (g_dyeMenuCustom && OS::ui::ContextMenuItem("$MFR_Dye_MyDyeDelete"_T)) {
                    if (MyDyes::Remove(g_dyeMenuId)) {
                        // Outfits are safe across this: colours travel by
                        // value and there is no dye id downstream of a swatch.
                        ReloadPaletteAfterMyDyes();
                    } else {
                        if (!MyDyes::LoadPack()) {
                            spdlog::warn(
                                "MyDyes: couldn't delete '{}', as Dyes/custom.json doesn't parse and was left alone. "
                                "Repair or delete it",
                                g_dyeMenuId);
                        } else {
                            spdlog::warn(
                                "MyDyes: could not delete '{}': it is not in the pack, "
                                "or the pack could not be written.",
                                g_dyeMenuId);
                        }
                        EditorStyle::PlayUISound("UIMenuCancel");
                    }
                }
                OS::ui::EndContextMenu();
            }

            {
                const bool sameArmed = g_dyeHoverArmed && frameHoverSwatch &&
                                       frameHoverSwatch->id == g_dyeHoverId &&
                                       selKey == g_dyeHoverKey;
                const bool samePending = frameHoverSwatch &&
                                         frameHoverSwatch->id == g_dyeHoverPendingId &&
                                         selKey == g_dyeHoverPendingKey;
                const double now = FUCK::GetTime();
                switch (DyePreview::Decide(frameHoverSwatch != nullptr, sameArmed, samePending,
                                           now, g_dyeHoverPendingSince,
                                           DyePreview::kArmDelaySeconds)) {
                    case DyePreview::Hover::kClear:
                        EndDyeHoverPreview(DyePreview::Teardown::kUnhovered);
                        break;
                    case DyePreview::Hover::kKeep:
                        break;
                    case DyePreview::Hover::kRepend:
                        g_dyeHoverPendingId    = frameHoverSwatch->id;
                        g_dyeHoverPendingKey   = selKey;
                        g_dyeHoverPendingSince = now;
                        break;
                    case DyePreview::Hover::kArm: {
                        g_dyeHoverArmed = true;
                        g_dyeHoverId    = frameHoverSwatch->id;
                        g_dyeHoverKey   = selKey;
                        DyePreview::State st;
                        st.armed   = true;
                        st.key     = selKey;
                        st.channel = ApplyPaletteDye(StagedDyeChannel(g_dyeSel),
                                                     frameHoverSwatch->colour);
                        // A handle, not the Actor*, the flash click's rule: this crosses to the game thread
                        const bool            isPlayer = !g_target.npc.has_value();
                        const RE::ActorHandle handle   = g_target.handle;
                        if (auto* task = SKSE::GetTaskInterface()) {
                            task->AddTask([isPlayer, handle, st]() mutable {
                                auto* const actor = isPlayer
                                                        ? RE::PlayerCharacter::GetSingleton()
                                                        : handle.get().get();
                                if (!actor) {
                                    return;
                                }
                                st.actorId = actor->GetFormID();
                                OutfitDye::SetDyePreview(st);
                                OutfitDye::QueueRepaint(actor->GetHandle());
                            });
                        }
                        break;
                    }
                }
            }

            {
                const std::string markId =
                    frameMarkSwatch ? frameMarkSwatch->id : std::string{};
                if (g_dyeMarkDwell.Rested(frameMarkSwatch != nullptr, markId,
                                          FUCK::GetTime())) {
                    DyeUnlocks::Acknowledge(markId);
                    spdlog::debug("DyeHover: '{}' acknowledged on hover.", markId);
                    if (!DyeUnlocks::Acknowledged(markId)) {
                        spdlog::warn("DyeHover: '{}' stayed unacknowledged after its own "
                                     "dwell (unlocksOn={}). Its gold fold will not clear.",
                                     markId, g_dyeUnlocksOn);
                    }
                }
            }

            // ---- saved schemes ---------------------------------------------
            FUCK::Separator();

            if (FUCK::StickyHeader("$MFR_Dye_Schemes"_T, nullptr, -1, ImGuiTreeNodeFlags_DefaultOpen)) {
                FUCK::SetNextItemWidth(OS::ui::FontSize() * 10.0f);
                FUCK::InputText("##scheme_name", &g_schemeName);
                FUCK::SameLine();
                const bool schemeSaveDisabled = g_schemeName.empty() || !anyOnSlot;
                FUCK::BeginDisabled(schemeSaveDisabled);
                const auto schemeSaveBtn =
                    OS::ui::Button("$MFR_Dye_SchemeSave"_T, schemeSaveDisabled);
                if (schemeSaveBtn.clicked) {
                    DyeScheme s;
                    s.name = g_schemeName;
                    s.colours.assign(here.channels.begin(), here.channels.end());
                    if (DyeSchemes::Save(s)) {
                        g_schemeName.clear();
                        g_schemeSel = -1;
                    } else {
                        spdlog::warn("DyeSchemes: could not save scheme '{}'.", s.name);
                        EditorStyle::PlayUISound("UIMenuCancel");
                    }
                }
                FUCK::EndDisabled();
                if (schemeSaveBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Dye_SchemeSaveTip"_T);
                }

                // Snapshot, not a live read: the store is refreshed on the main
                // thread and this is the render thread.
                const auto schemes = DyeSchemes::Snapshot();
                if (schemes.empty()) {
                    FUCK::TextDisabled("%s", "$MFR_Dye_NoSchemes"_T);
                } else {
                    std::vector<std::string> names;
                    names.reserve(schemes.size());
                    for (const auto& s : schemes) {
                        names.push_back(s.name);
                    }
                    if (g_schemeSel >= static_cast<int>(names.size())) {
                        g_schemeSel = -1;  // a rescan shrank the list
                    }
                    int sel = g_schemeSel < 0 ? 0 : g_schemeSel;
                    FUCK::SetNextItemWidth(OS::ui::FontSize() * 10.0f);
                    if (FUCK::Combo("##scheme_pick", &sel, names)) {
                        g_schemeSel = sel;
                    }
                    const auto& picked = schemes[static_cast<std::size_t>(sel)];

                    FUCK::SameLine();
                    const bool schemeApplyDisabled = shapeCount == 0;
                    FUCK::BeginDisabled(schemeApplyDisabled);
                    const auto schemeApplyBtn = OS::ui::Button(
                        "$MFR_Dye_SchemeApply"_T, schemeApplyDisabled);
                    if (schemeApplyBtn.clicked) {
                        const auto mapped = MapColoursToSlotSkipping(
                            picked.colours, shapeCount, SelectedReflectiveMask(tiles),
                            !Settings::GetSingleton().dyeReflective);
                        auto target = g_dyeSel;
                        for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                            target.channel = static_cast<int>(c);
                            SetStagedDyeChannel(target, mapped.channels[c]);
                        }
                        Push();  // one history entry
                    }
                    FUCK::EndDisabled();
                    if (schemeApplyBtn.hovered) {
                        FUCK::SetTooltip("$MFR_Dye_SchemeApplyTip"_T);
                    }

                    FUCK::SameLine();
                    const auto schemeDeleteBtn =
                        OS::ui::Button("$MFR_Dye_SchemeDelete"_T);
                    if (schemeDeleteBtn.clicked) {
                        if (DyeSchemes::Remove(picked.name)) {
                            g_schemeSel = -1;
                        } else {
                            EditorStyle::PlayUISound("UIMenuCancel");
                        }
                    }
                    if (schemeDeleteBtn.hovered) {
                        FUCK::SetTooltip("$MFR_Dye_SchemeDeleteTip"_T);
                    }
                }
            }  // schemes accordion

            FUCK::EndStickyList();  // dye_sources
            FUCK::EndChild();  // dye_rail
            Tutorial::PublishAnchor(Tutorial::Anchor::kDyePalette,
                                    FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
            FUCK::EndChild();  // dye_body
            FUCK::EndChild();  // dye
        }

        void ForceBodyBaselineCapture(RE::Actor* a_actor) {
            if (!a_actor || a_actor->IsPlayerRef() || !ObodyApi::Available()) {
                return;
            }
            auto&      session = OutfitSession::GetSingleton();
            const auto display = session.DisplayBodyForNpc(a_actor);
            // NpcKey carries only a defaulted operator==, so a default-constructed
            // one is how "no persistent identity" is spelled here.
            if (display.baselineCaptured || display.key == NpcKey{}) {
                return;  // already hers on record, or nothing to key the record on
            }
            ObodyApi::EnsureProcessed(a_actor);
            auto assigned = ObodyApi::AssignedPreset(a_actor);
            session.CaptureNpcBodyBaseline(display.key, assigned);
            spdlog::info("EditorUI: captured '{}' body baseline '{}' before opening the preset browser",
                         a_actor->GetName(), assigned.empty() ? "(none)" : assigned.c_str());
        }

#if defined(FR_BODY_STUDIO)
        [[nodiscard]] BodyStudioProof::ORefitPolicy CurrentBodyPolicy(RE::Actor* a_actor) {
            BodyStudioProof::ORefitPolicy policy;
            if (!a_actor) return policy;
            auto& session = OutfitSession::GetSingleton();
            if (a_actor->IsPlayerRef()) {
                const auto body = session.DisplayBody();
                return { static_cast<int>(body.orefit), body.torsoStyleMask,
                         body.torsoHideMask };
            }
            const auto body = session.DisplayBodyForNpc(a_actor);
            return { static_cast<int>(body.orefit), body.torsoStyleMask,
                     body.torsoHideMask };
        }
#endif

        void RestoreStagedBody(RE::Actor* a_actor) {
            if (!a_actor || !ObodyApi::Available()) {
                return;
            }
#if defined(FR_BODY_STUDIO)
            if (!g_staged.customBodyPresetId.empty()) {
                if (auto preset = BodyPresetStore::GetSingleton().Find(
                        g_staged.customBodyPresetId)) {
                    BodyStudioProof::QueueCustomPreset(
                        a_actor, std::move(*preset), CurrentBodyPolicy(a_actor));
                    return;
                }
            }
#endif
            if (!g_staged.obodyPreset.empty()) {
                // Exact and cheap: the outfit names a preset, so put that back.
#if defined(FR_BODY_STUDIO)
                BodyStudioProof::QueueInstalled(
                    a_actor, g_staged.obodyPreset, CurrentBodyPolicy(a_actor));
#else
                ObodyApi::AssignPreset(a_actor, g_staged.obodyPreset, true);
#endif
                return;
            }
            if (a_actor->IsPlayerRef()) {
                OutfitSession::RequestRefresh();
            } else {
                OutfitSession::RequestRefreshActor(a_actor->GetHandle());
            }
        }

        // The hair page's control that must not scroll with the style list
        void DrawHairFixedControls() {
            DrawEnumStepperRow("$MFR_HairLabel"_T, &g_staged.hair, kHairKeys, kBlank3,
                               "$MFR_HairTip"_T);
            FUCK::Separator();
        }

        // Drawn at the bar's right edge, then the cursor's put back where it began, so what the bar draws after it carries on from the left
        void DrawHideOutfitButtonImpl() {
            const char* const hideLabel = "$MFR_BodyBare"_T;
            const char* const showLabel = "$MFR_BodyBareShow"_T;
            // Sized for the wider label, so flipping it doesn't shove what's beside it out from under the pointer
            const float  widest = std::max(FUCK::CalcTextSize(hideLabel).x, FUCK::CalcTextSize(showLabel).x);
            // As drawn last frame, as a FUCK button pads its label its own way
            static float btnW   = widest + FUCK::GetStyleVarVec(ImGuiStyleVar_FramePadding).x * 2.0f;
            const ImVec2 start       = FUCK::GetCursorPos();
            const float  startScreen = FUCK::GetCursorScreenPos().y;
            g_hideOutfitX            = FUCK::GetWindowSize().x - OS::ui::WindowPadding().x - btnW;
            FUCK::SetCursorPosX(g_hideOutfitX);
            const auto btn = OS::ui::Button(g_hideOutfit ? showLabel : hideLabel, false, widest);
            btnW = btn.max.x - btn.min.x;
            if (btn.clicked) {
                g_hideOutfit = !g_hideOutfit;
            }
            if (btn.hovered) {
                FUCK::SetTooltip(g_hideOutfit ? "$MFR_BodyBareShowTip"_T
                                              : "$MFR_BodyBareTip"_T);
            }
            // The row keeps the button's own height, which a FUCK button's border makes taller than a frame, so a row with
            // nothing else on it still leaves room under the button. At the button's own top, which a row's first button
            // drops by the row's gap, so what follows on the row sits level with it rather than that gap higher
            FUCK::SetCursorPos(ImVec2(start.x, start.y + (btn.min.y - startScreen)));
            FUCK::Dummy(ImVec2(0.0f, (std::max)(FUCK::GetFrameHeight(), btn.max.y - btn.min.y)));
        }

        // The body page's controls that must not scroll with the preset list
        void DrawBodyFixedControls() {
            RE::Actor* const subject = CurrentTargetActor();
            if (!subject || !ObodyApi::Available()) {
                return;
            }
#if defined(FR_BODY_STUDIO)
            {
                const bool  canEdit = OS::BodyWeight::CanEdit(subject);
                const float actual  = OS::BodyWeight::Of(subject);

                static std::uint32_t s_owner{ 0 };
                static float         s_edit{ 0.0f };
                static bool          s_editing{ false };
                static float         s_appliedTo{ 0.0f };  // last value pushed mid-drag

                if (const std::uint32_t owner = subject->GetFormID(); s_owner != owner) {
                    s_owner   = owner;
                    s_editing = false;
                }
                if (!s_editing) {
                    s_edit = actual;
                }

                if (!canEdit) {
                    FUCK::BeginDisabled();
                }
                FUCK::SetNextItemWidth(FUCK::GetContentRegionAvail().x);
                FUCK::SliderFloat("##bodyweight", &s_edit, 0.0f, 100.0f, "$MFR_BodyWeight"_T);
                const bool sliderActive = FUCK::IsItemActive();
                const bool sliderHovered =
                    FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
                if (!canEdit) {
                    FUCK::EndDisabled();
                }
                if (sliderHovered && !canEdit) {
                    FUCK::SetTooltip("$MFR_BodyWeightShared"_T);
                }

                if (sliderActive) {
                    if (!s_editing) {
                        s_editing  = true;
                        s_appliedTo = actual;
                    }
                    if (canEdit && std::lround(s_edit) != std::lround(s_appliedTo)) {
                        s_appliedTo = s_edit;
                        OS::BodyWeight::Set(subject, s_edit);
                        RestoreStagedBody(subject);
                    }
                } else if (s_editing && !FUCK::IsAnyItemActive()) {
                    s_editing = false;
                    if (s_edit != actual) {
                        OS::BodyWeight::Set(subject, s_edit);
                        RestoreStagedBody(subject);
                    }
                }
            }
#endif
            DrawEnumStepperRow("$MFR_BodyORefit"_T, &g_staged.orefit, kORefitKeys, kBlank4,
                               "$MFR_BodyORefitTip"_T);
            auto pushUpFamily = BodyFamily::kUnknown;
            if (auto snap = BodySlideCatalog::GetSingleton().Snapshot()) {
                pushUpFamily = snap->FamilyForMesh(g_builtBodyMesh);
            }
            static BodyFamily s_pushUpHiddenSaid = BodyFamily::kUnknown;
            static bool       s_pushUpEverSaid   = false;
            if (HasPushUpRecipe(pushUpFamily)) {
                const auto before = g_staged.pushUp;
                DrawEnumStepperRow("$MFR_BodyPushUp"_T, &g_staged.pushUp, kPushUpKeys,
                                   kBlank3, "$MFR_BodyPushUpTip"_T);
                if (g_staged.pushUp != before) {
                    spdlog::debug("PushUp: the row moved to mode {} on family {}.",
                                 static_cast<int>(g_staged.pushUp),
                                 static_cast<int>(pushUpFamily));
                }
            } else if (!s_pushUpEverSaid || s_pushUpHiddenSaid != pushUpFamily) {
                s_pushUpEverSaid   = true;
                s_pushUpHiddenSaid = pushUpFamily;
                spdlog::debug("PushUp: the row is hidden because family {} carries no "
                             "recipe, for built body mesh '{}'.",
                             static_cast<int>(pushUpFamily), g_builtBodyMesh);
            }
            FUCK::Separator();
        }

        void DrawBodyTable() {
            RE::Actor* const subject = CurrentTargetActor();
            if (!subject) {
                return;
            }
            if (!ObodyApi::Available()) {
                OS::ui::TextDisabledWrapped("$MFR_BodyBusy"_T);
                return;
            }
            ForceBodyBaselineCapture(subject);
#if defined(FR_BODY_STUDIO)
            RecaptureBuiltBody(subject);
#endif

            struct BodyRow {
                const std::string* installed{ nullptr };
#if defined(FR_BODY_STUDIO)
                const BodyPreset* custom{ nullptr };
#endif
                std::string name;
                std::string key;
                std::string favoriteKey;
            };
            std::vector<BodyRow> rows;
#if defined(FR_BODY_STUDIO)
            const auto customPresets = BodyPresetStore::GetSingleton().Snapshot();
            rows.reserve(g_bodyPresets.size() + customPresets.size());
#else
            rows.reserve(g_bodyPresets.size());
#endif
#if defined(FR_BODY_STUDIO)
            const auto  bodyCatalog = BodySlideCatalog::GetSingleton().Snapshot();
            const bool  actorFemale = g_target.sexIdx == RE::SEXES::kFemale;
            const auto& fit         = BodyFitFilterNow(bodyCatalog.get(), customPresets);
#endif
            for (const auto& p : g_bodyPresets) {
#if defined(FR_BODY_STUDIO)
                if (!BodyInstalledFits(bodyCatalog.get(), fit, p, actorFemale)) {
                    continue;
                }
#endif
                if (BodyNamePasses(p, p)) {
                    rows.push_back({ &p,
#if defined(FR_BODY_STUDIO)
                                     nullptr,
#endif
                                     p, "installed:" + p, p });
                }
            }
#if defined(FR_BODY_STUDIO)
            for (const auto& p : customPresets) {
                if (!BodySexCompatible(p.sex, actorFemale)) {
                    continue;
                }
                if (fit.active &&
                    !BodyFitCompatible(p, bodyCatalog->MeshForSet(p.sourceSet),
                                       fit.built)) {
                    continue;
                }
                if (BodyNamePasses(p.name, "custom/" + p.id)) {
                    rows.push_back({ nullptr, &p, p.name, "custom:" + p.id,
                                     "custom/" + p.id });
                }
            }
#endif

            const BodyRow* frameHover = nullptr;

            enum Col : ImGuiID { kColBodyName = 0, kColBodySource = 1 };

            {
                const bool asc = g_bodySort.asc;
                const auto col = g_bodySort.col;
                std::ranges::sort(rows, [&](const BodyRow& a, const BodyRow& b) {
                    if (col == kColBodySource) {
                        const bool ac = a.installed == nullptr;  // custom
                        const bool bc = b.installed == nullptr;
                        if (ac != bc) {
                            return asc ? ac > bc : bc > ac;
                        }
                    }
                    if (a.name != b.name) {
                        return asc ? a.name < b.name : b.name < a.name;
                    }
                    // Total order, so equal rows never swap on a re-sort.
                    return a.key < b.key;
                });
            }

            bool drewGrid = false;
#if defined(FR_BODY_STUDIO)
            if (Settings::GetSingleton().previewGrid && bodyCatalog) {
                const float side =
                    OS::ui::FontSize() * Settings::GetSingleton().previewCardScale;
                const auto bodyCtx = BodyCardScene::MakeContext(bodyCatalog.get(),
                                                                CurrentTargetActor());
                static const std::vector<BodySliderValue> emptySliders;
                DrawCardGrid(rows.size(), side, [&](std::size_t a_i, float a_side) {
                    const auto& row     = rows[a_i];
                    const bool  current = row.installed
                        ? (g_staged.customBodyPresetId.empty() &&
                           row.name == g_staged.obodyPreset)
                        : (row.custom && row.custom->id == g_staged.customBodyPresetId);

                    PreviewCardDesc d;
                    d.pushId  = static_cast<std::uint32_t>(
                        (PreviewGrid::Fnv1a64(row.key) ^
                         (static_cast<std::uint64_t>(a_i) *
                          0x9E3779B97F4A7C15ull)) & 0xFFFFFFFFull);
                    d.side     = a_side;
                    d.name     = &row.name;
                    d.nameCol  = OS::ui::Col(ImGuiCol_Text);
                    d.selected = current;

                    PreviewGrid::SceneIdentity id;
                    std::string                          setName;
                    const std::vector<BodySliderValue>*  sliders = nullptr;
                    if (row.installed) {
                        if (const auto* item = bodyCatalog->Find(row.name)) {
                            setName = item->seed.sourceSet;
                            sliders = &item->seed.sliders;
                        }
                    } else if (row.custom) {
                        setName = row.custom->sourceSet;
                        sliders = &row.custom->sliders;
                    }
                    const auto scene = BodyCardScene::Build(
                        bodyCtx, row.name, sliders ? *sliders : emptySliders, setName);
                    const char* noCardKey = scene.noCardKey;
                    if (scene.ok) {
                        id      = scene.id;
                        d.scene = &id;
                    }
                    d.orderHint = static_cast<std::uint32_t>(a_i);

                    const auto r = DrawPreviewCard(d);
                    if (r.hovered) {
                        frameHover = &row;
                        if (noCardKey) {
                            std::string tip;
                            if (r.nameTrimmed) {
                                tip = row.name;
                                tip += '\n';
                            }
                            char reason[512]{};
                            std::snprintf(reason, sizeof reason,
                                          FUCK::Translate(noCardKey),
                                          setName.empty() ? "?" : setName.c_str());
                            tip += reason;
                            OS::ui::SetTooltipF("%s", tip.c_str());
                        } else if (r.nameTrimmed) {
                            OS::ui::SetTooltipF("%s", row.name.c_str());
                        }
                    }
                    if (r.clicked) {
                        if (row.installed) {
                            g_staged.obodyPreset = row.name;
                            g_staged.customBodyPresetId.clear();
                        } else if (row.custom) {
                            g_staged.customBodyPresetId = row.custom->id;
                            g_staged.obodyPreset.clear();
                        }
                        Push();
                        g_bodyHoverName.clear();
                        g_bodyHoverPending.clear();
                    }
                });
                drewGrid = true;
            }
#endif
            if (!drewGrid && FUCK::BeginTable("body_tbl", 2,
                                 FUCK::TableFlags::kSortable | FUCK::TableFlags::kRowBg |
                                     FUCK::TableFlags::kBordersInnerH |
                                     FUCK::TableFlags::kSizingStretchProp,
                                 ImVec2(0.0f, 0.0f))) {
                FUCK::TableSetupColumn("$MFR_Name"_T,
                                       FUCK::TableColumnFlags::kWidthStretch |
                                           FUCK::TableColumnFlags::kDefaultSort |
                                           FUCK::TableColumnFlags::kNoHide,
                                       0.0f, kColBodyName);
                FUCK::TableSetupColumn("$MFR_ColSource"_T,
                                       FUCK::TableColumnFlags::kWidthFixed,
                                       OS::ui::FontSize() * 5.5f, kColBodySource);
                FUCK::TableNextRow(kHeaderRow);
                SortHeaderCell("$MFR_Name"_T, kColBodyName, g_bodySort);
                SortHeaderCell("$MFR_ColSource"_T, kColBodySource, g_bodySort);

                for (const auto& row : rows) {
                    FUCK::TableNextRow();
                    FUCK::PushID(row.key.c_str());
                    if (FUCK::TableNextColumn()) {
                        const bool current = row.installed
                            ? (g_staged.customBodyPresetId.empty() &&
                               row.name == g_staged.obodyPreset)
#if defined(FR_BODY_STUDIO)
                            : (row.custom && row.custom->id == g_staged.customBodyPresetId);
#else
                            : false;
#endif
                        bool bodyClicked =
                            FUCK::Selectable("##row", current,
                                             ImGuiSelectableFlags_SpanAllColumns);
                        const bool   bodyHovered = FUCK::IsItemHovered();
                        const ImVec2 brMin       = FUCK::GetItemRectMin();
                        const ImVec2 brMax       = FUCK::GetItemRectMax();
                        const auto bodyKey = Favorites::BodyKey(row.favoriteKey);
                        if (RowFavoriteStar(Favorites::IsFavoriteLine(bodyKey),
                                            bodyHovered) &&
                            bodyClicked) {
                            Favorites::ToggleLine(bodyKey);
                            bodyClicked = false;
                        }
                        if (bodyClicked) {
                            if (row.installed) {
                                g_staged.obodyPreset = row.name;
                                g_staged.customBodyPresetId.clear();
                            }
#if defined(FR_BODY_STUDIO)
                            else if (row.custom) {
                                g_staged.customBodyPresetId = row.custom->id;
                                g_staged.obodyPreset.clear();
                            }
#endif
                            Push();
                            g_bodyHoverName.clear();
                            g_bodyHoverPending.clear();
                        }
                        {
                            const float starW =
                                OS::ui::FontSize() + OS::ui::ItemSpacing().x;
                            const float ny =
                                brMin.y + (brMax.y - brMin.y - OS::ui::FontSize()) * 0.5f;
                            TextWithSearchMatch(ImVec2(brMin.x + starW, ny), row.name,
                                                g_search, OS::ui::Col(ImGuiCol_Text));
                        }
                        if (bodyHovered) {
                            frameHover = &row;
                        }
                    }
                    if (FUCK::TableNextColumn()) {
                        FUCK::TextDisabled("%s", row.installed ? "$MFR_BodyInstalled"_T : "$MFR_BodyCustom"_T);
                    }
                    FUCK::PopID();
                }
                FUCK::EndTable();
            }

            const double now = FUCK::GetTime();
            const std::string selectedKey = !g_staged.customBodyPresetId.empty()
                ? "custom:" + g_staged.customBodyPresetId
                : (!g_staged.obodyPreset.empty()
                       ? "installed:" + g_staged.obodyPreset
                       : std::string{});
            const bool bodyHoverOn = HoverPreviewOn();
            if (bodyHoverOn && frameHover && frameHover->key != selectedKey) {
                if (frameHover->key != g_bodyHoverName) {
                    if (frameHover->key != g_bodyHoverPending) {
                        g_bodyHoverPending      = frameHover->key;
                        g_bodyHoverPendingSince = now;
                    } else if (now - g_bodyHoverPendingSince >= 0.18) {
                        if (frameHover->installed) {
#if defined(FR_BODY_STUDIO)
                            BodyStudioProof::QueueInstalled(
                                subject, frameHover->name, CurrentBodyPolicy(subject));
#else
                            ObodyApi::AssignPreset(subject, frameHover->name, true);
#endif
                        }
#if defined(FR_BODY_STUDIO)
                        else if (frameHover->custom) {
                            BodyStudioProof::QueueCustomPreset(
                                subject, *frameHover->custom,
                                CurrentBodyPolicy(subject));
                        }
#endif
                        g_bodyHoverName = frameHover->key;
                    }
                }
            } else if (!frameHover || !bodyHoverOn) {
                g_bodyHoverPending.clear();
                if (!g_bodyHoverName.empty()) {
                    // Left the rows, or the setting went off under a live
                    // preview: put back what the outfit actually says.
                    RestoreStagedBody(subject);
                    g_bodyHoverName.clear();
                }
            }
        }

        [[nodiscard]] bool CurrentPaneHasUnsavedWork() {
            if (g_paneMode == PaneMode::kShape) {
                return ShapeUI::HasUnsavedChanges();
            }
#if defined(FR_BODY_STUDIO)
            if (g_paneMode == PaneMode::kBodyStudio) {
                return BodyStudioUI::HasUnsavedChanges();
            }
#endif
            return false;
        }

        void SwitchPaneModeNow(OutfitSession& a_session, PaneMode a_to,
                               const char* a_sound);

        void SwitchPaneMode(OutfitSession& a_session, PaneMode a_to,
                            const char* a_sound = "UIMenuFocus") {
            Tutorial::NotifyAction(Tutorial::Action::kOpenedPage);
            if (FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
            }
            if (EditorGate::ShouldWarnOnLeave(CurrentPaneHasUnsavedWork(), g_paneMode,
                                              a_to)) {
                g_pendingPaneMode  = a_to;
                g_pendingPaneSound = a_sound;
                g_requestLeaveWarn = true;
                return;
            }
            if (g_paneMode == PaneMode::kPresets && a_to != PaneMode::kPresets && g_presetPickUnsaved) {
                g_pendingPaneMode    = a_to;
                g_pendingPaneSound   = a_sound;
                g_requestPresetLeave = true;
                g_presetLeaveCloses  = false;
                return;
            }
            SwitchPaneModeNow(a_session, a_to, a_sound);
        }

        void SwitchPaneModeNow(OutfitSession& a_session, PaneMode a_to,
                               const char* a_sound) {
            const PaneMode from = g_paneMode;
            if (from == a_to) {
                return;
            }
#if defined(FR_BODY_STUDIO)
            if (from == PaneMode::kBodyStudio) {
                BodyStudioUI::OnClose(CurrentTargetActor());
                RestoreStagedBody(CurrentTargetActor());
            }
#endif
            if (from == PaneMode::kShape) {
                ShapeUI::OnClose(CurrentTargetActor());
            }
            if (a_to == PaneMode::kShape) {
                ShapeUI::OnOpen(CurrentTargetActor());
            }
            if (a_to == PaneMode::kOverlays) {
                OverlaysUI::OnOpen(CurrentTargetActor());
            }
            const auto plan = OS::EditorGate::PlanPaneTransition(from, a_to);

            g_paneMode = a_to;
            g_closePresetPick.store(false, std::memory_order_relaxed);

            // Shape and Overlays show the body bare, as an outfit covers what's being shaped or painted. Put back as it was on
            // leaving them, unless it was shown again by hand there
            const auto bodyPage = [](PaneMode a_mode) { return a_mode == PaneMode::kShape || a_mode == PaneMode::kOverlays; };
            if (bodyPage(a_to) && !bodyPage(from)) {
                g_hideOutfitBefore = g_hideOutfit;
                g_autoHidden       = !g_hideOutfit;
                g_hideOutfit       = true;
            } else if (!bodyPage(a_to) && bodyPage(from) && g_autoHidden) {
                g_autoHidden = false;
                if (g_hideOutfit) {
                    g_hideOutfit = g_hideOutfitBefore;
                }
            }

            if (a_to == PaneMode::kProfiles && g_targetIndex != 0) {
                SwitchTarget(a_session, 0);
            }
            if (a_to == PaneMode::kProfiles) {
                ProfilesUI::OnOpen(CurrentTargetActor());
            }
            if (a_to == PaneMode::kPresets) {
                g_presetSavedName.clear();
            }

            const auto fromRegion = CurrentFocusRegion();
            ClearBrowseDimensions();
            g_selectionEmpty = true;
            g_dyeSel         = DyeSel{};
            RequestPageChangeShot(fromRegion, a_to);

            if (plan.clearShowcaseSel) {
                g_showcaseSel = -1;
            }
            if (plan.requestShowcaseTabs) {
                ShowcaseTabs::Request(g_showcaseTabs, g_showcaseTabs.source);
            }
            // Switch and no default:, same reason as PlanPaneTransition.
            switch (plan.preview) {
                case OS::EditorGate::PreviewSuppression::kOn:
                    a_session.SetPresetPreviewSuppression(true);
                    break;
                case OS::EditorGate::PreviewSuppression::kOff:
                    a_session.SetPresetPreviewSuppression(false);
                    break;
                case OS::EditorGate::PreviewSuppression::kUnchanged:
                    break;
            }
            if (plan.restageEditBuffer) {
                BeginStagingCurrent(a_session, g_staged);
            }
            if (plan.armDyeDump) {
                OutfitDye::ArmPassDump();
            }
            OS::ScrollReset::Request();
            EditorStyle::PlayUISound(a_sound);
        }

        constexpr float kRailInsetScale   = 0.35f;  // gap each side of the tile

        void DrawEditorFrame() {
            const ImVec2 mn = FUCK::GetItemRectMin();
            const ImVec2 mx = FUCK::GetItemRectMax();
            const float  lw = std::max(1.0f, FUCK::GetResolutionScale());
            FUCK::DrawThemedRect(ImVec2(mn.x + lw, mn.y + lw), ImVec2(mx.x - lw, mx.y - lw),
                                 OS::ui::StyleColor(ImGuiCol_Border), OS::ui::FrameRounding(), lw);
        }

        struct RailTile {
            bool clicked;
            bool hovered;
        };

        [[nodiscard]] RailTile DrawRailTile(const char* a_icon, float, float a_contentW, bool a_active,
                                            bool a_enabled, const ImVec4& a_glyphCol) {
            OS::ui::FullSizeFont fullSize;
            const std::string glyph = std::string(a_icon) + "##tile";
            // FLICK draws every tile at one width whatever the glyph, so centre on the drawn width
            static float s_drawnW = 0.0f;
            const float  w        = s_drawnW > 0.0f ? s_drawnW
                                                    : FUCK::CalcTextSize(a_icon).x + OS::ui::FramePadding().x * 2.0f;
            // From the line's start, as the rail's padding sits on both sides of a_contentW
            FUCK::SetCursorPosX(FUCK::GetCursorPos().x + std::max(0.0f, (a_contentW - w) * 0.5f));
            OS::ui::PushStyleColor(ImGuiCol_Text, a_glyphCol);
            FUCK::BeginDisabled(!a_enabled);
            const bool clicked = FUCK::Button(glyph.c_str(), a_active);
            s_drawnW           = FUCK::GetItemRectSize().x;
            FUCK::EndDisabled();
            FUCK::PopStyleColor();
            const bool hovered = FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
            return RailTile{ a_enabled && clicked, hovered };
        }

        void DrawModeRail(OutfitSession& a_session, float a_tile, bool a_focusRail) {
            const auto drawTile = [&](const char* a_icon, float a_size, float a_contentW, bool a_active,
                                      bool a_enabled, const ImVec4& a_glyphCol) {
                const auto tile = DrawRailTile(a_icon, a_size, a_contentW, a_active, a_enabled, a_glyphCol);
                if (a_focusRail && a_active && a_enabled)
                    FUCK::SetKeyboardFocusHere(-1);
                return tile;
            };

            std::array<PaneMode, 8> pageOrder{};
            std::size_t             pageCount = 0;
            const auto              notePage  = [&](PaneMode a_page) {
                if (pageCount < pageOrder.size()) {
                    pageOrder[pageCount++] = a_page;
                }
            };

            // Captured before the first item. Every tile centres against this,
            // and GetContentRegionAvail() shrinks as items are submitted.
            const float contentW  = FUCK::GetContentRegionAvail().x;
            const float railInset = OS::ui::FontSize() * kRailInsetScale;

            FUCK::SetCursorPosY(FUCK::GetCursorPos().y + railInset);

            const auto& wantedPages = OS::Settings::GetSingleton().pages;
            const auto  wanted      = [&](PaneMode a_page) {
                return OS::PagePolicy::Wanted(wantedPages, a_page);
            };

            const bool hasPresets   = PresetStore::GetSingleton().Count() > 0;
            const bool rulesEnabled = TargetIsPlayer();
            const auto rulesState   = OS::RuleStore::GetEngineState();
            const bool rulesLive = rulesState.engineEnabled && !rulesState.pinned;

            const ImVec4 normal   = OS::ui::StyleColor(ImGuiCol_Text);
            const ImVec4 disabled = OS::ui::StyleColor(ImGuiCol_TextDisabled);

            if (wanted(PaneMode::kStyles)) {
            FUCK::PushID("rail_styles");
            {
                notePage(PaneMode::kStyles);
                const auto t = drawTile(ICON_FA_SHIRT, a_tile, contentW,
                                        g_paneMode == PaneMode::kStyles, true, normal);
                if (t.clicked) {
                    SwitchPaneMode(a_session, PaneMode::kStyles);
                }
                if (t.hovered) {
                    FUCK::SetTooltip("$MFR_Rail_StylesTip"_T);
                }
            }
            FUCK::PopID();
            }  // wanted kStyles

            if (wanted(PaneMode::kDye)) {
            FUCK::PushID("rail_dye");
            {
                notePage(PaneMode::kDye);
                const auto t = drawTile(ICON_FA_DROPLET, a_tile, contentW,
                                        g_paneMode == PaneMode::kDye, true, normal);
                if (t.clicked) {
                    SwitchPaneMode(a_session, PaneMode::kDye);
                }
                if (t.hovered) {
                    FUCK::SetTooltip("$MFR_Rail_DyeTip"_T);
                }
            }
            FUCK::PopID();
            }  // wanted kDye

#if defined(FR_BODY_STUDIO)
            if (ObodyApi::Present()) {
            if (wanted(PaneMode::kBodyStudio)) {
            FUCK::PushID("rail_body_studio");
            {
                const bool ready = BodyStudioProof::Enabled();
                notePage(PaneMode::kBodyStudio);
                const auto t = drawTile(ICON_FA_PERSON_DRESS, a_tile, contentW,
                                        g_paneMode == PaneMode::kBodyStudio,
                                        ready, ready ? normal : disabled);
                if (t.clicked) {
                    SwitchPaneMode(a_session, PaneMode::kBodyStudio);
                }
                if (t.hovered) {
                    FUCK::SetTooltip(ready ? "$MFR_Rail_BodiesTip"_T
                                           : "$MFR_Rail_BodiesTipOff"_T);
                }
            }
            FUCK::PopID();
            }  // wanted kBodyStudio
            }  // ObodyApi::Present
#endif

            if (wanted(PaneMode::kShape)) {
            FUCK::PushID("rail_shape");
            {
                notePage(PaneMode::kShape);
                const auto t = drawTile(ICON_FA_SLIDERS, a_tile, contentW,
                                        g_paneMode == PaneMode::kShape, true, normal);
                if (t.clicked) {
                    SwitchPaneMode(a_session, PaneMode::kShape);
                }
                if (t.hovered) {
                    FUCK::SetTooltip("$MFR_Rail_ShapeTip"_T);
                }
            }
            FUCK::PopID();
            }  // wanted kShape

            if (wanted(PaneMode::kOverlays)) {
            FUCK::PushID("rail_overlays");
            {
                // Without this the trigger cycle skips Overlays.
                notePage(PaneMode::kOverlays);
                const auto t = drawTile(ICON_FA_LAYER_GROUP, a_tile, contentW,
                                        g_paneMode == PaneMode::kOverlays, true, normal);
                if (t.clicked) {
                    SwitchPaneMode(a_session, PaneMode::kOverlays);
                }
                if (t.hovered) {
                    FUCK::SetTooltip("$MFR_Rail_OverlaysTip"_T);
                }
            }
            FUCK::PopID();
            }  // wanted kOverlays

            if (hasPresets) {
                if (wanted(PaneMode::kPresets)) {
                FUCK::PushID("rail_presets");
                notePage(PaneMode::kPresets);
                const auto t = drawTile(ICON_FA_BOOK, a_tile, contentW,
                                        g_paneMode == PaneMode::kPresets, true, normal);
                if (t.clicked) {
                    SwitchPaneMode(a_session, PaneMode::kPresets);
                }
                if (t.hovered) {
                    FUCK::SetTooltip("$MFR_Rail_PresetsTip"_T);
                }
                FUCK::PopID();
                }  // wanted kPresets
            }

            if (wanted(PaneMode::kProfiles)) {
            FUCK::PushID("rail_looks");
            {
                notePage(PaneMode::kProfiles);
                const auto t = drawTile(ICON_FA_IMAGE_PORTRAIT, a_tile, contentW,
                                        g_paneMode == PaneMode::kProfiles, true, normal);
                if (t.clicked) {
                    SwitchPaneMode(a_session, PaneMode::kProfiles);
                }
                if (t.hovered) {
                    FUCK::SetTooltip("$MFR_Rail_LooksTip"_T);
                }
            }
            FUCK::PopID();
            }  // wanted kProfiles

            if (wanted(PaneMode::kRules)) {
            FUCK::PushID("rail_rules");
            {
                const ImVec4 rulesCol = (rulesEnabled && rulesLive) ? normal : disabled;  // greyed while nothing will change your outfit
                notePage(PaneMode::kRules);
                const auto   t        = drawTile(ICON_FA_DIAGRAM_PROJECT, a_tile, contentW,
                                                 g_paneMode == PaneMode::kRules,
                                                 rulesEnabled, rulesCol);
                if (t.clicked) {
                    SwitchPaneMode(a_session, PaneMode::kRules);
                }
                if (t.hovered) {
                    if (!rulesEnabled) {
                        FUCK::SetTooltip("$MFR_Rail_RulesTipNpc"_T);
                    } else if (!rulesState.engineEnabled) {
                        FUCK::SetTooltip("$MFR_Rail_RulesTipOff"_T);
                    } else if (rulesState.pinned) {
                        FUCK::SetTooltip("$MFR_Rail_RulesTipPaused"_T);
                    } else {
                        FUCK::SetTooltip("$MFR_Rail_RulesTipOn"_T);
                    }
                }
            }
            FUCK::PopID();
            }  // wanted kRules

            if (const auto fix = OS::PagePolicy::Correction(
                    std::span<const PaneMode>{ pageOrder.data(), pageCount }, g_paneMode)) {
                SwitchPaneMode(a_session, *fix);
            }

            if (!FUCK::IsPluginWindowOpen("Menu Studio", "MS_ActionBar")) {
                FUCK::Separator();
                if (OS::Settings::GetSingleton().showRaceMenuButton) {
                    FUCK::PushID("rail_racemenu");
                    const auto race = drawTile(ICON_FA_USER, a_tile, contentW, false, true, normal);
                    if (race.clicked) {
                        EditorWindow::RequestCloseAsking(true);
                    }
                    if (race.hovered) {
                        FUCK::SetTooltip("$MFR_Rail_RaceMenuTip"_T);
                    }
                    FUCK::PopID();
                }

                FUCK::PushID("rail_settings");
                const bool settingsOpen = SettingsUI::IsWindowOpen();
                const auto settings = drawTile(ICON_FA_GEAR, a_tile, contentW, settingsOpen, true, normal);
                Tutorial::PublishAnchor(Tutorial::Anchor::kRailSettings, FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
                if (settings.clicked) {
                    SettingsUI::SetWindowOpen(!settingsOpen);
                }
                if (settings.hovered) {
                    FUCK::SetTooltip("$MFR_Rail_SettingsTip"_T);
                }
                FUCK::PopID();
            }

            // The child must not end on a dangling SetCursorPos
            FUCK::Dummy(ImVec2(0.0f, 0.0f));

            if constexpr (OS::ControllerSupport::kEnabled) {
                if (pageCount > 1 && FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
                    const bool prev = FUCK::IsKeyPressed(ImGuiKey_GamepadL2, false);
                    const bool next = FUCK::IsKeyPressed(ImGuiKey_GamepadR2, false);
                    if (prev != next) {
                        std::size_t here = 0;
                        for (std::size_t i = 0; i < pageCount; ++i) {
                            if (pageOrder[i] == g_paneMode) {
                                here = i;
                                break;
                            }
                        }
                        const std::size_t to =
                            next ? (here + 1) % pageCount : (here + pageCount - 1) % pageCount;
                        if (pageOrder[to] != g_paneMode) {
                            SwitchPaneMode(a_session, pageOrder[to]);
                        }
                    }
                }
            }
        }

    }  // namespace

    void DrawHideOutfitButton() { DrawHideOutfitButtonImpl(); }

    bool DrawColourPicker(const char* a_id, float a_rgb[3]) {
        FUCK::PushID(a_id);
        const bool changed = DrawCompactPicker(a_rgb);
        FUCK::PopID();
        return changed;
    }

    void Draw(bool a_focusRail) {

        OS::ScrollReset::Tick();

        PumpCharFlash();

        OutfitSession::GetSingleton().SetBareBodyPreview(g_hideOutfit, TargetIsPlayer());

        NpcHair::TickPendingSmpChecks();

        UpdateShotFocus();
        if (!FUCK::IsAnyItemActive()) {
            g_dragStepOpen = false;  // the gesture ended, so the next edit is a new step
        }

        auto& session = OutfitSession::GetSingleton();
        const auto snap = CurrentLibrarySnapshot(session);
        const bool away = g_target.npc.has_value() && !g_target.loaded;
        bool       actualGear = snap.ActiveIndex() < 0;
        const bool browseCollectedOnly = EditorGate::BrowseCollectedOnly(
            Settings::GetSingleton().collectionOnly);

        if (g_paneMode == PaneMode::kRules && !TargetIsPlayer()) {
            g_paneMode = PaneMode::kStyles;
        }

        auto* editorFont = FUCK::GetFont(FUCK::Font::kRegular);
        if (editorFont) {
            FUCK::PushFontScaled(editorFont, g_uiScale);
        }

        FUCK::BeginChild("editor_fixed_root", ImVec2(0, 0), false,
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        if (a_focusRail) {
            FUCK::SetWindowFocus();
            FUCK::SetNavCursorVisible(true);
        }
        FUCK::Dummy(ImVec2(1.0f, 1.0f));

        const float tile = [] {
            OS::ui::FullSizeFont fullSize;
            return FUCK::CalcTextSize(ICON_FA_LAYER_GROUP).x * 1.25f + OS::ui::FramePadding().x * 2.0f;
        }();
        const float  railW   = tile + OS::ui::FontSize() * kRailInsetScale * 2.0f;
        const float  railGap = OS::ui::ItemSpacing().x;
        const float frameInset = OS::ui::FontSize() * kRailInsetScale;

        const ImVec2 railTop = FUCK::GetCursorPos();
        const float  availW  = FUCK::GetContentRegionAvail().x;

        FUCK::SetCursorPos(railTop);
        const ImVec2 railMin = FUCK::GetCursorScreenPos();
        const ImVec2 railMax{ railMin.x + railW,
                              railMin.y + FUCK::GetContentRegionAvail().y };
        const ImVec4 railWash{ 1.0f, 1.0f, 1.0f, 0.07f };
        FUCK::DrawThemedRectFilled(railMin, railMax, railWash,
                                   std::min(OS::ui::FrameRounding(), (railMax.x - railMin.x) * 0.5f),
                                   ImDrawFlags_RoundCornersLeft);
        OS::ui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        FUCK::BeginChildEx("mode_rail", ImVec2(railW, 0), ImGuiChildFlags_NavFlattened,
                           ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        FUCK::PopStyleColor();
        DrawModeRail(session, tile, a_focusRail);
        FUCK::EndChild();
        Tutorial::PublishAnchor(Tutorial::Anchor::kRail, FUCK::GetItemRectMin(),
                                FUCK::GetItemRectMax());

        FUCK::SetCursorPos(ImVec2(railTop.x + railW + railGap, railTop.y + frameInset));

        FUCK::BeginChildEx("editor_body", ImVec2(availW - railW - railGap, -frameInset), ImGuiChildFlags_NavFlattened,
                           ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        if (Tutorial::ShowRailOnly()) {
            Tutorial::DrawBanner();
            Tutorial::Draw(g_paneMode, /*pageReady*/ true);
            FUCK::EndChild();  // editor_body
            FUCK::EndChild();  // editor_fixed_root
            DrawEditorFrame();
            if (editorFont) {
                FUCK::PopFont();
            }
            return;
        }

        const char* const paneTitle = g_paneMode == PaneMode::kPresets ? "PRESETS"
                                      : g_paneMode == PaneMode::kDye   ? "DYE"
                                      : g_paneMode == PaneMode::kRules ? "RULES"
                                      : g_paneMode == PaneMode::kShape ? "SHAPE"
                                      : g_paneMode == PaneMode::kOverlays ? "OVERLAYS"
                                      : g_paneMode == PaneMode::kProfiles ? "LOOKS"
                                      : g_paneMode == PaneMode::kBodyStudio ? "BODIES"
                                                                            : "OUTFITS";
        const float titleStartX = FUCK::GetCursorPos().x;
        float       titleW      = 0.0f;
        float titleH = 0.0f;
        if (auto* titleFont = FUCK::GetFont(FUCK::Font::kLarge)) {
            FUCK::PushFontScaled(titleFont, g_uiScale);
            FUCK::AlignTextToFramePadding();
            const ImVec2 titleSize = FUCK::CalcTextSize(paneTitle);
            titleW                 = titleSize.x;
            titleH                 = titleSize.y;
            FUCK::TextUnformatted(paneTitle);
            FUCK::PopFont();
        } else {
            FUCK::AlignTextToFramePadding();
            const ImVec2 titleSize = FUCK::CalcTextSize(paneTitle);
            titleW                 = titleSize.x;
            titleH                 = titleSize.y;
            FUCK::TextUnformatted(paneTitle);
        }

        // The title row carries the roster and nothing else; the modes and the
        // gear are on the rail.
        const auto targetList = g_targetList.load(std::memory_order_acquire);
        const bool showTarget = targetList && targetList->size() > 1 &&
                                g_paneMode != PaneMode::kProfiles;

        // The editing target sits on the title row, which saves a full vertical
        // row when followers are present.
        if (showTarget) {
            const int cur = (g_targetIndex >= 0 &&
                             g_targetIndex < static_cast<int>(targetList->size()))
                                ? g_targetIndex
                                : 0;
            const std::string& curLabel = (*targetList)[static_cast<std::size_t>(cur)].label;
            // A label and a combo box as wide as its longest name, at the row's right
            float widest = 0.0f;
            for (const auto& t : *targetList) {
                widest = std::max(widest, FUCK::CalcTextSize(t.label.c_str()).x);
            }
            const char* editingLabel = "$MFR_Editing"_T;
            const float comboW   = widest + OS::ui::FramePadding().x * 2.0f + FUCK::GetFrameHeight() + OS::ui::FontSize() * 0.5f;
            const float labelW   = FUCK::CalcTextSize(editingLabel).x;
            const float rowRight = FUCK::GetCursorPos().x + FUCK::GetContentRegionAvail().x;
            const float rosterW  = labelW + OS::ui::ItemSpacing().x + comboW;
            const float targetX  = std::max(titleStartX + titleW + OS::ui::ItemSpacing().x * 2.0f,
                                            rowRight - rosterW - OS::ui::ItemSpacing().x);
            FUCK::SameLine(targetX);
            const float rosterDrop =
                std::max(0.0f, OS::ui::FramePadding().y +
                                   (titleH - OS::ui::ButtonHeight()) * 0.5f);
            FUCK::SetCursorPosY(FUCK::GetCursorPos().y + rosterDrop);
            FUCK::PushID("editing_target");
            FUCK::AlignTextToFramePadding();
            FUCK::TextUnformatted(editingLabel);
            FUCK::SameLine();
            // The box's rect from where it's drawn, as an open dropdown is the current window after BeginComboStyled
            const ImVec2 rosterMin  = FUCK::GetCursorScreenPos();
            const ImVec2 rosterMax  = ImVec2(rosterMin.x + comboW, rosterMin.y + OS::ui::ButtonHeight());
            const bool   rosterOpen = FUCK::BeginComboStyled("##editing_target", curLabel.c_str(), comboW,
                                                             static_cast<int>(targetList->size()));
            if (rosterOpen && FUCK::IsWindowAppearing()) {
                Tutorial::NotifyAction(Tutorial::Action::kOpenedRoster);
            }
            Tutorial::PublishAnchor(Tutorial::Anchor::kTargetName, rosterMin, rosterMax);
            int pendingSwitch = -1;
            if (rosterOpen) {
                const bool anyFollower = std::any_of(
                    targetList->begin(), targetList->end(),
                    [](const EditTarget& a_t) { return a_t.npc.has_value(); });
                if (!anyFollower) {
                    FUCK::Separator();
                    FUCK::Selectable("$MFR_Target_NoneExample"_T, false,
                                     ImGuiSelectableFlags_Disabled);
                    if (FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        FUCK::SetTooltip("$MFR_Target_NoneExampleTip"_T);
                    }
                }
                for (std::size_t i = 0; i < targetList->size(); ++i) {
                    const auto& t = (*targetList)[i];
                    const bool unreachable = t.loaded && !t.inShot;
                    const bool awayRow     = t.npc.has_value() && !t.loaded;
                    FUCK::PushID(static_cast<int>(i));
                    if (FUCK::Selectable(t.label.c_str(), static_cast<int>(i) == cur,
                                         (unreachable || awayRow)
                                             ? ImGuiSelectableFlags_Disabled
                                             : 0) &&
                        static_cast<int>(i) != g_targetIndex) {
                        pendingSwitch = static_cast<int>(i);
                    }
                    if (awayRow && FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        FUCK::SetTooltip("$MFR_Target_AwayTip"_T);
                    }
                    FUCK::PopID();
                }
                FUCK::EndCombo();
            }
            // After the dropdown, which is the current window while it's open, so the ID comes off the window it went on
            FUCK::PopID();
            if (pendingSwitch >= 0) {
                SwitchTarget(session, pendingSwitch);
            }
        }

        FUCK::Spacing();

        const bool rulesOpen = g_paneMode == PaneMode::kRules;
        if (rulesOpen != g_rulesModeApplied) {
            g_rulesModeApplied = rulesOpen;
            if (rulesOpen) {
                session.DiscardStaging();  // back to the active outfit
            } else {
                if (!g_dirty) {
                    const auto saved = session.SnapshotLibrary();
                    if (const auto* active = saved.Active()) {
                        g_staged = *active;
                    } else {
                        g_staged      = Outfit{};
                        g_staged.name = "$MFR_StateEquipped"_T;
                    }
                    g_history.Reset(g_staged);  // undo is per-outfit; this is a different one
                    RefreshStagedClaims();
                    g_forceSelect = OutfitTabs::ForcedSelectionForActive(saved.ActiveIndex());
                }
                BeginStagingCurrent(session, g_staged);
            }
            OS::WorldWatch::SetRulesViewOpen(rulesOpen);
        }

        Tutorial::DrawBanner();

        bool requestDeletePopup = false;
        bool requestManage      = false;
        bool requestTabMenu = false;
        int  tabMenuIndex   = -1;
        bool requestAddMenu = false;
        const auto createOutfit = [&](Outfit a_fresh) {
            a_fresh.name = OS::ui::FormatF("$MFR_OutfitN"_T, static_cast<int>(snap.Count() + 1));
            bool created = false;
            WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                const int idx = lib.Create(a_fresh.name);
                if (idx >= 0) {
                    if (auto* dst = lib.At(static_cast<std::size_t>(idx))) {
                        *dst = a_fresh;
                    }
                    lib.Activate(static_cast<std::size_t>(idx));
                    created = true;
                }
            });
            if (created) {
                g_staged = a_fresh;
                BeginStagingCurrent(session, g_staged);
                actualGear = false;
                g_dirty    = false;
                g_history.Reset(g_staged);
                RefreshStagedClaims();  // a seed has claims, an empty one none
                // A create-and-activate is a user pick just like a tab click,
                // so it pins.
                PinManualPick(a_fresh.name);
            }
        };
        // The strip's band, for the wheel test and the tutorial ring.
        float tabTop    = 0.0f;
        float tabHeight = 0.0f;
        if (g_paneMode != PaneMode::kPresets && g_paneMode != PaneMode::kRules &&
            g_paneMode != PaneMode::kBodyStudio && g_paneMode != PaneMode::kShape &&
            g_paneMode != PaneMode::kOverlays && g_paneMode != PaneMode::kProfiles) {
            const std::string equippedLabel =
                std::string(ICON_FA_ROTATE_LEFT) + " " + "$MFR_StateEquipped"_T;
            const bool        canAdd   = snap.Count() < kMaxOutfits;
            const std::string addLabel = FUCK::IconText(ICON_FA_PLUS, "$MFR_AddOutfitTab"_T);

            std::vector<std::string> labels;
            labels.reserve(snap.Count() + 1);
            labels.push_back(equippedLabel);
            for (std::size_t i = 0; i < snap.Count(); ++i) {
                labels.push_back(snap.At(i)->name);
            }

            const int selectedSlot =
                OutfitTabs::LogicalFromActive(actualGear ? -1 : snap.ActiveIndex());

            const ImVec2 rowOrigin  = FUCK::GetCursorScreenPos();
            const float  fullW      = FUCK::GetContentRegionAvail().x;
            static float s_addW  = 0.0f;
            static float s_addDy = 0.0f;
            const float  inset   = OS::ui::ItemSpacing().x;
            const float  addW    = s_addW > 0.0f ? s_addW : FUCK::CalcTextSize(addLabel.c_str()).x + OS::ui::FontSize();
            const float  stripSpace = std::max(0.0f, fullW - addW - inset * 2.0f);

            static int s_shownSlot = -2;
            const bool forced      = s_shownSlot != selectedSlot;
            int        clickedSlot = -1;
            if (FUCK::BeginTabBarWithTrailing("##outfit_tabs", addW + inset, ImGuiTabBarFlags_NoTooltip | ImGuiTabBarFlags_FittingPolicyScroll)) {
                for (std::size_t i = 0; i < labels.size(); ++i) {
                    FUCK::PushID(static_cast<int>(i));  // by position, so outfits sharing a name don't collide
                    const int  flags = forced && static_cast<int>(i) == selectedSlot ? ImGuiTabItemFlags_SetSelected : 0;
                    const bool open  = FUCK::BeginTabItem(labels[i].c_str(), flags);
                    if (i == 0) {
                        tabTop    = FUCK::GetItemRectMin().y;
                        tabHeight = FUCK::GetItemRectSize().y;
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_ResetOutfitTip"_T);
                        }
                    }
                    if (i > 0 && (OS::ui::ItemRightClicked() ||
                                  (FUCK::IsItemFocused() && FUCK::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false)))) {
                        requestTabMenu = true;
                        tabMenuIndex   = static_cast<int>(i - 1);
                    }
                    if (open) {
                        if (!forced && static_cast<int>(i) != selectedSlot) {
                            clickedSlot = static_cast<int>(i);
                        }
                        FUCK::EndTabItem();
                    }
                    FUCK::PopID();
                }
                FUCK::EndTabBar();
            }
            s_shownSlot = selectedSlot;
            if (tabHeight <= 0.0f) {
                tabTop    = rowOrigin.y;
                tabHeight = FUCK::GetFrameHeight();
            }
            const ImVec2 afterBar = FUCK::GetCursorScreenPos();

            // Inset from the frame as the Editing button is, its bottom level
            // with the tabs'
            const float addTop = tabTop + tabHeight - FUCK::GetFrameHeight();
            FUCK::SetCursorScreenPos(ImVec2(rowOrigin.x + fullW - addW - inset, addTop + s_addDy));
            FUCK::PushID("add_outfit");
            const auto   addBtn     = OS::ui::Button(addLabel.c_str(), !canAdd);
            const ImVec2 addMin     = addBtn.min;
            const ImVec2 addMax     = addBtn.max;
            const bool   addPressed = addBtn.clicked;
            s_addW  = addMax.x - addMin.x;
            s_addDy = std::clamp(s_addDy + (tabTop + tabHeight) - addMax.y, -FUCK::GetFrameHeight(), FUCK::GetFrameHeight());
            if (canAdd && addBtn.hovered && FUCK::IsMouseClicked(1)) {
                requestAddMenu = true;
            }
            if (addBtn.hovered) {
                FUCK::SetTooltip(canAdd ? "$MFR_AddOutfitTip"_T : "$MFR_OutfitsFullTip"_T);
            }
            FUCK::PopID();
            FUCK::SetCursorScreenPos(afterBar);
            const ImVec2 stripOrigin = rowOrigin;
            const float  viewW       = stripSpace;

            int wantSlot = clickedSlot;
            if (wantSlot < 0 && g_forceSelect != OutfitTabs::kNoForcedSelection) {
                wantSlot = OutfitTabs::LogicalFromActive(
                    g_forceSelect == OutfitTabs::kForceEquippedGear ? -1 : g_forceSelect);
                g_forceSelect = OutfitTabs::kNoForcedSelection;
            }
            // addPressed is the button's own, not a slot index.
            if (addPressed) {
                createOutfit(Outfit{});  // empty, as the press has always made
            } else if (wantSlot >= 0 && !g_justOpened && !g_renaming) {
                const int wantActive = OutfitTabs::ActiveFromLogical(wantSlot);
                if (wantActive < 0 && snap.ActiveIndex() >= 0) {
                    SelectEquippedGear(session);
                    actualGear = true;
                    PinManualPick("");
                } else if (wantActive >= 0 &&
                           static_cast<std::size_t>(wantActive) < snap.Count() &&
                           snap.ActiveIndex() != wantActive) {
                    if (g_dirty) {
                        g_pendingOutfitTab  = wantActive;
                        g_requestOutfitWarn = true;
                    } else {
                        const auto* o =
                            snap.At(static_cast<std::size_t>(wantActive));
                        WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                            lib.Activate(static_cast<std::size_t>(wantActive));
                        });
                        g_staged = *o;  // from this frame's snapshot copy
                        BeginStagingCurrent(session, g_staged);
                        actualGear = false;
                        g_dirty    = false;
                        g_history.Reset(g_staged);  // undo is per-outfit - fresh timeline
                        RefreshStagedClaims();
                        PinManualPick(o->name);
                    }
                }
            }

            {
                const float  stripMinX = stripOrigin.x;
                const float  stripMaxX = stripOrigin.x + viewW;
                const float  rowMinX   = rowOrigin.x;
                const float  rowMaxX   = rowOrigin.x + stripSpace;
                const ImVec2 mouse     = FUCK::GetMousePos();
                const bool   stripHovered =
                    mouse.x >= stripMinX && mouse.x <= stripMaxX &&
                    mouse.y >= tabTop && mouse.y <= tabTop + tabHeight;
                Tutorial::PublishAnchor(Tutorial::Anchor::kOutfitTabs,
                                        ImVec2(rowMinX, tabTop),
                                        ImVec2(rowMaxX, tabTop + tabHeight));
                Tutorial::PublishAnchor(Tutorial::Anchor::kAddOutfitTab, addMin, addMax);
                // The wheel over the tabs cycles the outfit, wrap and all
                const float wheel = FUCK::GetMouseWheel();
                {
                    const auto request = OutfitTabs::WheelCycleRequest(
                        actualGear ? -1 : CurrentLibrarySnapshot(session).ActiveIndex(),
                        static_cast<int>(snap.Count()), wheel, stripHovered);
                    if (request) {
                        g_forceSelect = OutfitTabs::ForcedSelectionForActive(*request);
                    }
                }
            }
            g_justOpened = false;  // the open-frame mute lasts one strip pass
        }

        if (g_requestLeaveWarn) {
            g_requestLeaveWarn = false;
            OS::ui::OpenModal("leave_unsaved");
        }
        if (OS::ui::BeginModal("leave_unsaved")) {
            FUCK::TextWrapped("$MFR_LeaveUnsaved"_T);
            FUCK::Spacing();
            OS::ui::CentreTwoButtons("$MFR_LeaveAnyway"_T, "$MFR_Stay"_T);
            if (OS::ui::Button("$MFR_LeaveAnyway"_T).clicked) {
                SwitchPaneModeNow(session, g_pendingPaneMode, g_pendingPaneSound);
                FUCK::CloseCurrentPopup();
            }
            FUCK::SameLine();
            if (OS::ui::Button("$MFR_Stay"_T).clicked) {
                FUCK::CloseCurrentPopup();
            }
            FUCK::EndPopup();
        }

        if (g_requestCloseWarn) {
            g_requestCloseWarn = false;
            // An unkept preset pick asks the Presets page's own question
            if (g_paneMode == PaneMode::kPresets && g_presetPickUnsaved) {
                g_requestPresetLeave = true;
                g_presetLeaveCloses  = true;
            } else if (g_closeWouldLose.load(std::memory_order_relaxed)) {
                OS::ui::OpenModal("close_unsaved");
            } else {
                EditorWindow::RequestClose(g_closeForRaceMenu);
            }
        }
        if (OS::ui::BeginModal("close_unsaved")) {
            FUCK::TextWrapped(g_closeUnaffordable.load(std::memory_order_relaxed)
                                  ? "$MFR_CloseUnaffordable"_T
                                  : "$MFR_CloseUnsaved"_T);
            FUCK::Spacing();
            OS::ui::CentreTwoButtons("$MFR_CloseAnyway"_T, "$MFR_Stay"_T);
            if (OS::ui::Button("$MFR_CloseAnyway"_T).clicked) {
                FUCK::CloseCurrentPopup();
                EditorWindow::RequestClose(g_closeForRaceMenu);
            }
            FUCK::SameLine();
            if (OS::ui::Button("$MFR_Stay"_T).clicked) {
                FUCK::CloseCurrentPopup();
            }
            FUCK::EndPopup();
        }

        if (g_requestOutfitWarn) {
            g_requestOutfitWarn = false;
            OS::ui::OpenModal("switch_unsaved");
        }
        if (OS::ui::BeginModal("switch_unsaved")) {
            FUCK::TextWrapped("$MFR_SwitchUnsaved"_T);
            FUCK::Spacing();
            OS::ui::CentreTwoButtons("$MFR_SwitchAnyway"_T, "$MFR_Stay"_T);
            if (OS::ui::Button("$MFR_SwitchAnyway"_T).clicked) {
                const int want = g_pendingOutfitTab;
                if (want >= 0 && want < static_cast<int>(snap.Count())) {
                    const auto idx = static_cast<std::size_t>(want);
                    if (const auto* o = snap.At(idx)) {
                        WithCurrentLibrary(session,
                                           [&](OutfitLibrary& lib) { lib.Activate(idx); });
                        g_staged = *o;
                        BeginStagingCurrent(session, g_staged);
                        actualGear = false;
                        g_dirty    = false;
                        g_history.Reset(g_staged);
                        RefreshStagedClaims();
                        g_forceSelect = want;
                        PinManualPick(o->name);
                    }
                }
                g_pendingOutfitTab = -1;
                FUCK::CloseCurrentPopup();
            }
            FUCK::SameLine();
            if (OS::ui::Button("$MFR_Stay"_T).clicked) {
                // The tab was already pinned back when the click was refused,
                // so staying needs nothing undone.
                g_pendingOutfitTab = -1;
                FUCK::CloseCurrentPopup();
            }
            FUCK::EndPopup();
        }

        if (requestTabMenu) {
            g_tabMenuOutfit = tabMenuIndex;
            OS::ui::OpenContextMenu("outfit_tab");
        }
        if (OS::ui::BeginContextMenu("outfit_tab")) {
            const auto* subject = g_tabMenuOutfit >= 0
                                      ? snap.At(static_cast<std::size_t>(g_tabMenuOutfit))
                                      : nullptr;
            FUCK::TextDisabled("%s", subject ? subject->name.c_str() : "?");
            FUCK::Separator();

            // Disabled rather than hidden at the cap: a menu whose rows come
            // and go teaches nobody where the action lives.
            FUCK::BeginDisabled(!subject || snap.Count() >= kMaxOutfits);
            if (OS::ui::ContextMenuItem("$MFR_OutfitDuplicate"_T)) {
                Outfit copy;
                int    newIndex = -1;
                WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                    const auto* src = lib.At(static_cast<std::size_t>(g_tabMenuOutfit));
                    if (!src) {
                        return;
                    }
                    copy = *src;
                    const std::string base = copy.name + " copy";
                    std::string       name = base;
                    for (int n = 2; n < 100; ++n) {
                        bool taken = false;
                        for (std::size_t k = 0; k < lib.Count(); ++k) {
                            const auto* other = lib.At(k);
                            if (other && other->name == name) {
                                taken = true;
                                break;
                            }
                        }
                        if (!taken) {
                            break;
                        }
                        name = base + " " + std::to_string(n);
                    }
                    copy.name       = name;
                    const int made = lib.Create(name);
                    if (made < 0) {
                        return;  // the cap, which the disable above already covers
                    }
                    if (auto* dst = lib.At(static_cast<std::size_t>(made))) {
                        *dst = copy;
                    }
                    lib.Activate(static_cast<std::size_t>(made));
                    newIndex = made;
                });
                if (newIndex >= 0) {
                    g_staged = copy;
                    BeginStagingCurrent(session, g_staged);
                    actualGear = false;
                    g_dirty    = false;
                    g_history.Reset(g_staged);
                    RefreshStagedClaims();
                    g_forceSelect = newIndex;
                    PinManualPick(copy.name);
                } else {
                    EditorStyle::PlayUISound("UIMenuCancel");
                }
            }
            FUCK::EndDisabled();

            FUCK::BeginDisabled(!subject);
            if (OS::ui::ContextMenuItem("$MFR_Delete"_T)) {
                g_pendingDelete    = g_tabMenuOutfit;
                requestDeletePopup = true;
            }
            FUCK::EndDisabled();
            FUCK::BeginDisabled(snap.Count() == 0);
            if (OS::ui::ContextMenuItem("$MFR_ManageOutfits"_T)) {
                requestManage = true;
            }
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_ManageOutfitsTip"_T);
            }
            FUCK::EndDisabled();
            OS::ui::EndContextMenu();
        }

        if (requestAddMenu) {
            OS::ui::OpenContextMenu("add_outfit");
        }
        if (OS::ui::BeginContextMenu("add_outfit")) {
            if (OS::ui::ContextMenuItem("$MFR_AddOutfitFromBase"_T)) {
                createOutfit(SnapshotEquippedArmor(CurrentTargetActor()));
            }
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_AddOutfitFromBaseTip"_T);
            }
            if (OS::ui::ContextMenuItem("$MFR_AddOutfitEmpty"_T)) {
                createOutfit(Outfit{});
            }
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_AddOutfitEmptyTip"_T);
            }
            FUCK::BeginDisabled(snap.Count() == 0);
            if (OS::ui::ContextMenuItem("$MFR_ManageOutfits"_T)) {
                requestManage = true;
            }
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_ManageOutfitsTip"_T);
            }
            FUCK::EndDisabled();
            OS::ui::EndContextMenu();
        }

        if (requestDeletePopup) {
            OS::ui::OpenModal("delete_outfit");
        }
        // After outfits are deleted: stage whichever is active now, or Base Gear when none is left
        const auto restageAfterDelete = [&](int a_newActive) {
            const auto s2 = CurrentLibrarySnapshot(session);
            if (const auto* a2 = s2.Active()) {
                g_staged = *a2;
                BeginStagingCurrent(session, g_staged);
                actualGear   = false;
                g_dirty      = false;
                g_history.Reset(g_staged);
                RefreshStagedClaims();
                g_forceSelect = OutfitTabs::ForcedSelectionForActive(a_newActive);
            } else {
                // The deleted outfit must not survive in the staged NPC channel for the rest of this frame
                SelectEquippedGear(session);
                actualGear = true;
            }
        };

        if (OS::ui::BeginModal("delete_outfit")) {
            const auto* victim = g_pendingDelete >= 0
                                     ? snap.At(static_cast<std::size_t>(g_pendingDelete))
                                     : nullptr;
            FUCK::Text("$MFR_DeleteConfirm"_T, victim ? victim->name.c_str() : "?");
            FUCK::Spacing();
            OS::ui::CentreTwoButtons("$MFR_Delete"_T, "$MFR_Cancel"_T);
            if (OS::ui::Button("$MFR_Delete"_T).clicked) {
                const int del       = g_pendingDelete;
                int       newActive = -1;
                const std::string deletedName = victim ? victim->name : std::string{};
                WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                    newActive = lib.ActiveIndex();
                    if (del < 0 || del >= static_cast<int>(lib.Count())) {
                        return;
                    }
                    newActive =
                        lib.RemoveAndSelectNeighbor(static_cast<std::size_t>(del));
                });
                if (TargetIsPlayer()) {
                    OS::WorldWatch::NotifyOutfitDeleted(deletedName);
                }
                restageAfterDelete(newActive);
                g_pendingDelete = -1;
                FUCK::CloseCurrentPopup();
            }
            FUCK::SameLine();
            if (OS::ui::Button("$MFR_Cancel"_T).clicked) {
                g_pendingDelete = -1;
                FUCK::CloseCurrentPopup();
            }
            FUCK::EndPopup();
        }

        // Every outfit in one list, ticked to delete several at once, as one popup per outfit is slow to clear a library with
        static std::vector<std::uint8_t> s_manageMarks;
        if (requestManage) {
            s_manageMarks.assign(snap.Count(), 0);
            OS::ui::OpenModal("manage_outfits");
        }
        if (OS::ui::BeginModal("manage_outfits")) {
            if (s_manageMarks.size() != snap.Count()) {
                s_manageMarks.assign(snap.Count(), 0);
            }
            OS::ui::TextDisabledWrapped("$MFR_ManageOutfitsNote"_T);
            FUCK::Spacing();
            const float rowH  = FUCK::GetFrameHeightWithSpacing();
            const float listH = std::min(rowH * static_cast<float>(std::max<std::size_t>(snap.Count(), 1)) + OS::ui::WindowPadding().y * 2.0f,
                                         OS::ui::FontSize() * 18.0f);
            FUCK::BeginChild("manage_list", ImVec2(OS::ui::FontSize() * 20.0f, listH), true);
            for (std::size_t i = 0; i < snap.Count(); ++i) {
                const auto* o = snap.At(i);
                if (!o) {
                    continue;
                }
                FUCK::PushID(static_cast<int>(i));
                bool marked = s_manageMarks[i] != 0;
                const std::string label = o->name.empty() ? std::string("?") : o->name;
                if (FUCK::Checkbox(label.c_str(), &marked)) {
                    s_manageMarks[i] = marked ? 1 : 0;
                }
                FUCK::PopID();
            }
            FUCK::EndChild();

            const auto marked = static_cast<int>(std::ranges::count(s_manageMarks, std::uint8_t{ 1 }));
            const bool allMarked = marked == static_cast<int>(s_manageMarks.size());
            if (OS::ui::Button(allMarked ? "$MFR_SelectNone"_T : "$MFR_SelectAll"_T).clicked) {
                std::ranges::fill(s_manageMarks, allMarked ? std::uint8_t{ 0 } : std::uint8_t{ 1 });
            }
            FUCK::SameLine();
            const std::string delLabel = OS::ui::FormatF("$MFR_DeleteSelected"_T, marked) + "###del_marked";
            if (OS::ui::Button(delLabel.c_str(), marked == 0).clicked && marked > 0) {
                std::vector<std::string> names;
                int                      newActive = -1;
                WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                    int  nearest       = -1;
                    bool removedActive = false;
                    // From the end, so the indices still to go don't shift
                    for (std::size_t i = std::min(s_manageMarks.size(), lib.Count()); i-- > 0;) {
                        if (!s_manageMarks[i]) {
                            continue;
                        }
                        if (const auto* o = lib.At(i)) {
                            names.push_back(o->name);
                        }
                        removedActive = removedActive || lib.ActiveIndex() == static_cast<int>(i);
                        nearest       = static_cast<int>(i);
                        lib.Remove(i);
                    }
                    // A deleted active outfit hands over to the one now where it was, as a single delete does
                    if (removedActive && lib.Count() > 0) {
                        lib.Activate(std::min(static_cast<std::size_t>(std::max(nearest, 0)), lib.Count() - 1));
                    }
                    newActive = lib.ActiveIndex();
                });
                if (TargetIsPlayer()) {
                    for (const auto& name : names) {
                        OS::WorldWatch::NotifyOutfitDeleted(name);
                    }
                }
                restageAfterDelete(newActive);
                s_manageMarks.clear();
                FUCK::CloseCurrentPopup();
            }
            FUCK::SameLine();
            if (OS::ui::Button("$MFR_Close"_T).clicked) {
                s_manageMarks.clear();
                FUCK::CloseCurrentPopup();
            }
            FUCK::EndPopup();
        }

        const bool tutorialPageReady =
            (g_paneMode != PaneMode::kShape || NodeTransformApi::Available()) &&
            (g_paneMode != PaneMode::kOverlays || OverlayApi::Available());
        Tutorial::Draw(g_paneMode, tutorialPageReady);

        if (g_paneMode == PaneMode::kStyles && !actualGear && snap.ActiveIndex() >= 0) {
            const auto isBlank = [](const std::string& s) {
                return s.find_first_not_of(" \t\r\n") == std::string::npos;
            };
            FUCK::PushID(snap.ActiveIndex());
            FUCK::AlignTextToFramePadding();
            FUCK::TextUnformatted("$MFR_Name"_T);
            FUCK::SameLine();
            {
                const float rCpy   = FUCK::CalcTextSize(ICON_FA_COPY).x +
                                     OS::ui::FramePadding().x * 2.0f;
                const float rExp   = FUCK::CalcTextSize(ICON_FA_BOOK).x +
                                     OS::ui::FramePadding().x * 2.0f;
                const float rHide  = FUCK::CalcTextSize(ICON_FA_EYE_SLASH).x +
                                     OS::ui::FramePadding().x * 2.0f;
                const float rTrash = FUCK::CalcTextSize(ICON_FA_TRASH).x +
                                     OS::ui::FramePadding().x * 2.0f;
                const float clusterLeft = FUCK::GetWindowSize().x - rCpy - rExp - rHide -
                                          rTrash - 4.0f * OS::ui::ItemSpacing().x -
                                          OS::ui::WindowPadding().x;
                const float nameW =
                    std::max(220.0f, clusterLeft - FUCK::GetCursorPos().x - OS::ui::ItemSpacing().x);
                FUCK::SetNextItemWidth(nameW);
            }
            const bool nameEdited = FUCK::InputText("##Name", &g_staged.name);
            if (nameEdited && !isBlank(g_staged.name)) {
                WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                    if (lib.ActiveIndex() >= 0) {
                        const auto  idx = static_cast<std::size_t>(lib.ActiveIndex());
                        std::string oldName;
                        if (const auto* o = lib.At(idx)) {
                            oldName = o->name;
                        }
                        lib.Rename(idx, g_staged.name);
                        if (TargetIsPlayer()) {
                            OS::WorldWatch::NotifyOutfitRenamed(oldName, g_staged.name);
                        }
                    }
                });
            }
            g_renaming = FUCK::IsItemActive();
            if (FUCK::IsItemDeactivatedAfterEdit() && isBlank(g_staged.name)) {
                if (const auto* a = snap.At(static_cast<std::size_t>(snap.ActiveIndex()))) {
                    g_staged.name = a->name;  // last committed (non-blank) name
                }
                if (isBlank(g_staged.name)) {
                    g_staged.name = "$MFR_OutfitDefault"_T;
                }
                WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                    if (lib.ActiveIndex() >= 0) {
                        const auto  idx = static_cast<std::size_t>(lib.ActiveIndex());
                        std::string oldName;
                        if (const auto* o = lib.At(idx)) {
                            oldName = o->name;
                        }
                        lib.Rename(idx, g_staged.name);
                        if (TargetIsPlayer()) {
                            OS::WorldWatch::NotifyOutfitRenamed(oldName, g_staged.name);
                        }
                    }
                });
            }
            FUCK::PopID();
        }
        if (g_paneMode == PaneMode::kStyles && !actualGear) {
            const std::string trashLabel = ICON_FA_TRASH;
            const bool canDelete =
                OutfitTabs::CanDeleteSaved(snap.ActiveIndex(), snap.Count());
            const std::uint32_t editableBits = EditableHideMask();
            const bool allHidden = AllSlotsHidden(g_staged, editableBits);
            // Symbols, not words.
            const std::string copyGlyph = ICON_FA_COPY;
            const std::string expGlyph  = ICON_FA_BOOK;
            const std::string hideGlyph =
                allHidden ? ICON_FA_EYE : ICON_FA_EYE_SLASH;
            const char* hideLabel = allHidden ? "$MFR_ShowAll"_T : "$MFR_HideAll"_T;
            const bool  libFull = snap.Count() >= kMaxOutfits;
            const float cpyW  = FUCK::CalcTextSize(copyGlyph.c_str()).x + OS::ui::FramePadding().x * 2.0f;
            const float expW  = FUCK::CalcTextSize(expGlyph.c_str()).x + OS::ui::FramePadding().x * 2.0f;
            const float hideW = FUCK::CalcTextSize(hideGlyph.c_str()).x + OS::ui::FramePadding().x * 2.0f;
            const float delW  = canDelete
                ? FUCK::CalcTextSize(trashLabel.c_str()).x + OS::ui::FramePadding().x * 2.0f
                : 0.0f;
            // The spacing count is gaps, not buttons: three fixed buttons have
            // two gaps between them and four have three.
            const float groupW = cpyW + expW + hideW + delW +
                                 (canDelete ? 3.0f : 2.0f) * OS::ui::ItemSpacing().x;
            const float rowRight = FUCK::GetWindowSize().x - OS::ui::WindowPadding().x -
                                   OS::ui::ItemSpacing().x;
            if (snap.ActiveIndex() >= 0) {
                const ImVec2 nextLine = FUCK::GetCursorPos();
                FUCK::SameLine();  // stay on the name row when there is room
                if (FUCK::GetCursorPos().x + groupW > rowRight) {
                    FUCK::SetCursorPos(nextLine);
                }
            }
            FUCK::SetCursorPosX(std::max(FUCK::GetCursorPos().x, rowRight - groupW));
            FUCK::BeginDisabled(libFull);
            const auto copyOutfitBtn =
                OS::ui::Button(copyGlyph.c_str(), libFull);
            if (copyOutfitBtn.clicked) {
                Outfit copy = g_staged;
                copy.name   = g_staged.name + " copy";
                copy.favorite = false;
                bool created  = false;
                int  newIdx   = -1;
                WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                    // Create only takes a name, so the body is assigned over the
                    // fresh entry it appends.
                    const int idx = lib.Create(copy.name);
                    if (idx >= 0) {
                        if (auto* o = lib.At(static_cast<std::size_t>(idx))) {
                            *o = copy;
                        }
                        lib.Activate(static_cast<std::size_t>(idx));
                        created = true;
                        newIdx  = idx;
                    }
                });
                if (created) {
                    g_staged = copy;
                    BeginStagingCurrent(session, g_staged);
                    actualGear = false;
                    g_dirty    = false;
                    g_history.Reset(g_staged);
                    RefreshStagedClaims();
                    g_forceSelect = newIdx;
                    PinManualPick(copy.name);
                }
            }
            FUCK::EndDisabled();
            if (copyOutfitBtn.hovered) {
                if (libFull) {
                    OS::ui::SetTooltipF("$MFR_LibraryFull"_T, kMaxOutfits, kMaxOutfits);
                } else {
                    FUCK::SetTooltip((std::string("$MFR_CopyOutfit"_T) + "\n" +
                                      "$MFR_CopyOutfitTip"_T)
                                         .c_str());
                }
            }
            FUCK::SameLine();
            const auto exportOutfitBtn = OS::ui::Button(expGlyph.c_str());
            if (exportOutfitBtn.clicked) {
                const auto path = PresetStore::ExportOutfit(g_staged);
                g_footNote = FooterNotice::ExportResult(
                    path, "$MFR_ExportedNote"_T, "$MFR_ExportFail"_T);
                g_footNoteUntil = FUCK::GetTime() + (path.empty() ? 6.0 : 3.0);
                if (!path.empty()) {
                    PresetStore::RequestRescan();
                    // Make the new reusable preset the source shown next time
                    // the player opens Presets, without interrupting editing.
                    ShowcaseTabs::Request(g_showcaseTabs, ShowcaseTabs::kExported);
                }
            }
            if (FUCK::IsItemHovered()) {
                OS::ui::SetTooltipF((std::string("$MFR_Export"_T) + "\n" +
                                     "$MFR_ExportTip"_T)
                                        .c_str());
            }
            FUCK::SameLine();
            const auto hideAllBtn = OS::ui::Button(hideGlyph.c_str());
            if (hideAllBtn.clicked) {
                CrashGuard::ClearPreviewing();
                if (allHidden) {
                    ShowSlots(g_staged, editableBits);
                } else {
                    HideSlots(g_staged, editableBits);
                }
                Push();  // preview -> all hidden / all shown, dirty, undoable
            }
            if (FUCK::IsItemHovered()) {
                OS::ui::SetTooltipF((std::string(hideLabel) + "\n" +
                                     (allHidden ? "$MFR_ShowAllTip"_T
                                                : "$MFR_HideAllTip"_T))
                                        .c_str());
            }
            if (canDelete) {
                FUCK::SameLine();
                const auto trashBtn = OS::ui::Button(trashLabel.c_str());
                if (trashBtn.clicked) {
                    g_pendingDelete = snap.ActiveIndex();
                    OS::ui::OpenModal("delete_outfit");
                }
                if (trashBtn.hovered) {
                    FUCK::SetTooltip("$MFR_DeleteOutfitTip"_T);
                }
            }
        }

        if (g_paneMode == PaneMode::kStyles && !actualGear) {
            FUCK::Separator();
        }
        // The bar under the page, fitted to it as drawn. Showcases, Base gear and the editing pages each lay theirs
        // out differently, so each keeps its own
        static OS::ui::FooterFit s_showcaseFooter;
        static OS::ui::FooterFit s_baseGearFooter;
        static OS::ui::FooterFit s_editFooter;
        OS::ui::FooterFit&       footer  = g_paneMode == PaneMode::kPresets ? s_showcaseFooter
                                           : actualGear                     ? s_baseGearFooter
                                                                            : s_editFooter;
        const float              footerH = footer.Height();

#if defined(FR_BODY_STUDIO)
        if (g_paneMode == PaneMode::kBodyStudio) {
            auto* subject = CurrentTargetActor();
            BodyStudioProof::ORefitPolicy policy;
            if (subject) {
                if (subject->IsPlayerRef()) {
                    const auto body = session.DisplayBody();
                    policy = { static_cast<int>(body.orefit), body.torsoStyleMask,
                               body.torsoHideMask };
                } else {
                    const auto body = session.DisplayBodyForNpc(subject);
                    policy = { static_cast<int>(body.orefit), body.torsoStyleMask,
                               body.torsoHideMask };
                }
            }
            BodyStudioUI::Draw(subject,
                               g_target.sexIdx == RE::SEXES::kFemale, policy,
                               g_staged.obodyPreset, g_staged.customBodyPresetId);
            FUCK::EndChild();  // editor_body
            FUCK::EndChild();  // editor_fixed_root
            DrawEditorFrame();
            if (editorFont) FUCK::PopFont();
            return;
        }
#endif

        if (g_paneMode == PaneMode::kShape) {
            ShapeUI::Draw(CurrentTargetActor());
            FUCK::EndChild();  // editor_body
            FUCK::EndChild();  // editor_fixed_root
            DrawEditorFrame();
            if (editorFont) FUCK::PopFont();
            return;
        }

        if (g_paneMode == PaneMode::kOverlays) {
            OverlaysUI::Draw(CurrentTargetActor());
            ArmOverlayFlash(OverlaysUI::TakeChangedNode());
            FUCK::EndChild();  // editor_body
            FUCK::EndChild();  // editor_fixed_root
            DrawEditorFrame();
            if (editorFont) FUCK::PopFont();
            return;
        }

        if (g_paneMode == PaneMode::kProfiles) {
            ProfilesUI::Draw(CurrentTargetActor());
            FUCK::EndChild();  // editor_body
            FUCK::EndChild();  // editor_fixed_root
            DrawEditorFrame();
            if (editorFont) FUCK::PopFont();
            return;
        }

        if (g_paneMode == PaneMode::kRules) {
            std::vector<std::string> ruleBaseOutfitNames;
            ruleBaseOutfitNames.reserve(snap.Count());
            for (std::size_t i = 0; i < snap.Count(); ++i) {
                if (const auto* o = snap.At(i)) {
                    ruleBaseOutfitNames.push_back(o->name);
                }
            }
            RulesUI::Draw(ruleBaseOutfitNames);
            FUCK::EndChild();  // editor_body
            FUCK::EndChild();  // editor_fixed_root
            DrawEditorFrame();
            if (editorFont) {
                FUCK::PopFont();
            }
            return;
        }

        if (g_paneMode == PaneMode::kPresets) {
            const auto presets = CurrentPresetSnapshot();
            if (g_showcaseSel >= static_cast<int>(presets.size())) {
                g_showcaseSel = -1;  // a rescan shrank the list
            }
            DrawShowcases(session, presets, footerH);

            footer.Pin();
            FUCK::Separator();
            DrawHideOutfitButtonImpl();
            FUCK::SameLine();
            const bool haveSel = g_showcaseSel >= 0 &&
                                 g_showcaseSel < static_cast<int>(presets.size());
            const bool full           = snap.Count() >= kMaxOutfits;
            const bool collectionOnly = Settings::GetSingleton().collectionOnly;
            PresetOwnership ownership;
            if (haveSel && collectionOnly) {
                ownership = OwnedPieces(presets[static_cast<std::size_t>(g_showcaseSel)].outfit);
            }
            const bool ownsEveryPiece = !collectionOnly || ownership.Complete();
            const bool canSave = EditorGate::CanSaveShowcase(
                haveSel, full, collectionOnly, ownsEveryPiece);
            FUCK::BeginDisabled(!canSave);
            const char* savePresetLabel =
                EditorGate::PresetSaveLabel(TargetIsPlayer());
            const auto savePresetBtn =
                OS::ui::Button(savePresetLabel, !canSave);
            const auto savePresetAt = [&](std::size_t a_i) {
                const auto& p      = presets[a_i];
                g_presetSavedName.clear();
                int         newIdx = -1;
                WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                    newIdx = lib.Create(p.name);
                    if (newIdx >= 0) {
                        *lib.At(static_cast<std::size_t>(newIdx)) = p.outfit;
                        lib.Activate(static_cast<std::size_t>(newIdx));
                    }
                });
                if (newIdx >= 0) {
                    g_staged      = p.outfit;
                    g_dirty       = false;
                    g_forceSelect = newIdx;
                    g_history.Reset(g_staged);
                    RefreshStagedClaims();
                    BeginStagingCurrent(session, g_staged);
                    // Saving a Showcase preset as a new outfit and switching
                    // to it is a hand pick, same as "+".
                    PinManualPick(g_staged.name);
                    char note[192]{};
                    std::snprintf(note, sizeof(note), "$MFR_PresetSavedNote"_T,
                                  p.name.c_str());
                    g_footNote      = note;
                    g_footNoteUntil = FUCK::GetTime() + 6.0;
                    g_presetSavedName = p.name;
                }
                return newIdx >= 0;
            };
            if (savePresetBtn.clicked) {
                savePresetAt(static_cast<std::size_t>(g_showcaseSel));
            }
            FUCK::EndDisabled();
            if (savePresetBtn.hovered) {
                if (full) {
                    OS::ui::SetTooltipF("$MFR_LibraryFull"_T, kMaxOutfits, kMaxOutfits);
                } else if (haveSel && collectionOnly && !ownsEveryPiece) {
                    OS::ui::SetTooltipF("$MFR_PresetPartial"_T, ownership.owned, ownership.total);
                }
            }

            g_presetPickUnsaved =
                haveSel && presets[static_cast<std::size_t>(g_showcaseSel)].name != g_presetSavedName;
            g_closePresetPick.store(g_presetPickUnsaved, std::memory_order_relaxed);
            if (g_requestPresetLeave) {
                g_requestPresetLeave = false;
                OS::ui::OpenModal("leave_preset");
            }
            if (OS::ui::BeginModal("leave_preset")) {
                FUCK::TextWrapped("$MFR_LeavePresetPick"_T);
                FUCK::Spacing();
                OS::ui::CentreThreeButtons(savePresetLabel, "$MFR_LeaveAnyway"_T, "$MFR_Stay"_T);
                const auto keep = OS::ui::Button(savePresetLabel, !canSave);
                if (keep.hovered && full) {
                    OS::ui::SetTooltipF("$MFR_LibraryFull"_T, kMaxOutfits, kMaxOutfits);
                } else if (keep.hovered && haveSel && collectionOnly && !ownsEveryPiece) {
                    OS::ui::SetTooltipF("$MFR_PresetPartial"_T, ownership.owned, ownership.total);
                }
                FUCK::SameLine();
                const bool leave = OS::ui::Button("$MFR_LeaveAnyway"_T).clicked;
                FUCK::SameLine();
                const bool stay = OS::ui::Button("$MFR_Stay"_T).clicked;
                const bool kept = keep.clicked && haveSel && savePresetAt(static_cast<std::size_t>(g_showcaseSel));
                if (stay || leave || kept) {
                    FUCK::CloseCurrentPopup();
                }
                if ((leave || kept) && g_presetLeaveCloses) {
                    EditorWindow::RequestClose(g_closeForRaceMenu);
                } else if (leave || kept) {
                    SwitchPaneModeNow(session, g_pendingPaneMode, g_pendingPaneSound);
                }
                FUCK::EndPopup();
            }
            if (g_showcaseMenuAsk) {
                g_showcaseMenuAsk = false;
                if (g_showcaseMenuPreset >= 0 &&
                    g_showcaseMenuPreset < static_cast<int>(presets.size())) {
                    OS::ui::OpenContextMenu("preset_card");
                }
            }
            if (OS::ui::BeginContextMenu("preset_card")) {
                const bool menuValid =
                    g_showcaseMenuPreset >= 0 &&
                    g_showcaseMenuPreset < static_cast<int>(presets.size());
                if (menuValid) {
                    const auto  mi = static_cast<std::size_t>(g_showcaseMenuPreset);
                    const auto& mp = presets[mi];
                    FUCK::TextDisabled("%s", mp.name.c_str());
                    FUCK::Separator();
                    PresetOwnership menuOwn;
                    if (collectionOnly) {
                        menuOwn = OwnedPieces(mp.outfit);
                    }
                    const bool menuOwnsAll = !collectionOnly || menuOwn.Complete();
                    const bool menuCanSave = EditorGate::CanSaveShowcase(
                        true, full, collectionOnly, menuOwnsAll);
                    FUCK::BeginDisabled(!menuCanSave);
                    if (OS::ui::ContextMenuItem(savePresetLabel)) {
                        savePresetAt(mi);
                    }
                    FUCK::EndDisabled();
                    if (!menuCanSave) {
                        if (full) {
                            FUCK::TextDisabled("$MFR_LibraryFull"_T, kMaxOutfits,
                                               kMaxOutfits);
                        } else {
                            FUCK::TextDisabled("$MFR_PresetPartial"_T, menuOwn.owned, menuOwn.total);
                        }
                    }
                }
                OS::ui::EndContextMenu();
            }
            if (g_showcaseTabs.source == ShowcaseTabs::kExported) {
                const bool liveHaveSel =
                    g_showcaseSel >= 0 &&
                    g_showcaseSel < static_cast<int>(presets.size());
                FUCK::SameLine();
                FUCK::BeginDisabled(!liveHaveSel);
                if (OS::ui::Button("$MFR_DeleteExport"_T, !liveHaveSel).clicked) {
                    g_pendingExportDelete =
                        presets[static_cast<std::size_t>(g_showcaseSel)].file;
                    OS::ui::OpenModal("delete_export");
                }
                FUCK::EndDisabled();
            }
            if (OS::ui::BeginModal("delete_export")) {
                FUCK::Text("$MFR_DeleteExportConfirm"_T, g_pendingExportDelete.c_str());
                FUCK::Spacing();
                OS::ui::CentreTwoButtons("$MFR_Delete"_T, "$MFR_Cancel"_T);
                if (OS::ui::Button("$MFR_Delete"_T).clicked) {
                    const bool removed =
                        PresetStore::DeleteExport(g_pendingExportDelete);
                    g_footNote = removed ? "$MFR_ExportDeleted"_T : "$MFR_ExportDeleteFailed"_T;
                    g_footNoteUntil = FUCK::GetTime() + 6.0;
                    if (removed) {
                        PresetStore::RequestRescan();
                        g_showcaseSel = -1;
                        g_showcaseHover = -1;
                        g_showcaseHoverPending = -1;
                        BeginStagingCurrent(session, g_staged);
                    }
                    g_pendingExportDelete.clear();
                    FUCK::CloseCurrentPopup();
                }
                FUCK::SameLine();
                if (OS::ui::Button("$MFR_Cancel"_T).clicked) {
                    g_pendingExportDelete.clear();
                    FUCK::CloseCurrentPopup();
                }
                FUCK::EndPopup();
            }
            FUCK::SameLine();
            FUCK::AlignTextToFramePadding();  // sit the status text on the button baseline (like Apply/Saved)
            if (full) {
                FUCK::Text("$MFR_LibraryFull"_T, kMaxOutfits, kMaxOutfits);
            } else if (g_showcaseSel >= 0 && g_showcaseSel < static_cast<int>(presets.size())) {
                const auto& tried = presets[static_cast<std::size_t>(g_showcaseSel)];
                const auto tally = TallyPreviewOnly(
                    g_showcaseStyleMask, g_showcaseCoverage, g_wornMask,
                    Settings::GetSingleton().requireWornForStyles,
                    /*shieldConjurable*/ false);
                if (tally.bare > 0) {
                    FUCK::Text("$MFR_TryingOnBare"_T, tried.name.c_str(), tally.bare,
                               tally.pieces);
                } else {
                    FUCK::Text("$MFR_TryingOn"_T, tried.name.c_str());
                }
            } else {
                FUCK::TextDisabled("%s", "$MFR_ClickPreset"_T);
            }
            DrawFootNote();
            // How many outfits the page found, just left of Hide Outfit at the row's right end, where there's room for it
            {
                const std::string count = OS::ui::FormatF("$MFR_PresetCount"_T, static_cast<int>(presets.size()));
                const float       countW = FUCK::CalcTextSize(count.c_str()).x;
                FUCK::SameLine();
                const float avail = g_hideOutfitX - OS::ui::ItemSpacing().x * 2.0f - FUCK::GetCursorPos().x;
                if (avail > countW) {
                    FUCK::SetCursorPosX(FUCK::GetCursorPos().x + avail - countW);
                    FUCK::AlignTextToFramePadding();
                    FUCK::TextDisabled("%s", count.c_str());
                } else {
                    FUCK::Dummy(ImVec2(0.0f, 0.0f));  // ends the row the SameLine above left open
                }
            }

            footer.Fit();
            FUCK::EndChild();  // editor_body
            FUCK::EndChild();  // editor_fixed_root
            DrawEditorFrame();
            if (editorFont) {
                FUCK::PopFont();
            }
            return;
        }

        if (actualGear) {
            // What the character really wears, as cards, with the ways to start an outfit from here, so the page says what it is
            // and what to do next rather than standing empty
            FUCK::BeginChild("equipped_baseline", ImVec2(0, -footerH), true);
            if (OS::ScrollReset::Pending()) {
                FUCK::SetScrollHereY(0.0f);
            }
            OS::ui::TextDisabledWrapped("$MFR_BaseGearNote"_T);
            FUCK::Spacing();

            const auto fromThis = OS::ui::Button("$MFR_BaseGearFromThis"_T);
            if (fromThis.clicked) {
                createOutfit(SnapshotEquippedArmor(CurrentTargetActor()));
            }
            if (fromThis.hovered) {
                FUCK::SetTooltip("$MFR_AddOutfitFromBaseTip"_T);
            }
            FUCK::SameLine();
            const auto empty = OS::ui::Button("$MFR_BaseGearEmpty"_T);
            if (empty.clicked) {
                createOutfit(Outfit{});
            }
            if (empty.hovered) {
                FUCK::SetTooltip("$MFR_AddOutfitEmptyTip"_T);
            }
            FUCK::Spacing();
            FUCK::SeparatorText("$MFR_BaseGearWorn"_T);

            // Each piece once, however many slots it fills, with its models for this character's race and sex for a picture,
            // read from the piece itself, as what's worn needn't be the variant the catalogue lists
            struct Worn {
                RE::TESObjectARMO*                                      armo{ nullptr };
                const StyleItem*                                        item{ nullptr };
                std::string                                             name;
                StyleRefKey                                             key;
                std::vector<std::string>                                modelPaths;
                std::vector<std::vector<PreviewGrid::TextureSwapEntry>> swaps;
            };
            std::vector<Worn> worn;
            if (auto* const actor = CurrentTargetActor()) {
                std::unordered_set<RE::TESObjectARMO*> seen;
                using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
                for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
                    auto* armo = actor->GetWornArmor(static_cast<Slot>(1u << bit));
                    if (!armo || !seen.insert(armo).second) {
                        continue;
                    }
                    Worn w;
                    w.armo = armo;
                    for (const auto& item : StyleCatalog::GetSingleton().Items()) {
                        if (item.form == armo) {
                            w.item = &item;
                            break;
                        }
                    }
                    if (StyleRef::Make(armo, w.key)) {
                        StyleCatalog::CollectArmourPaths(armo, actor->GetRace(), StyleCatalog::SexIdxOf(actor->GetActorBase()),
                                                         w.modelPaths, w.swaps);
                    }
                    const char* full = armo->GetFullName();
                    w.name           = full && *full ? full : (w.item ? w.item->name : std::string{});
                    if (w.name.empty()) {
                        w.name = fmt::format("{:08X}", armo->GetFormID());
                    }
                    worn.push_back(std::move(w));
                }
            }
            if (worn.empty()) {
                OS::ui::TextDisabledWrapped("$MFR_BaseGearNothing"_T);
            } else {
                const float side = OS::ui::FontSize() * Settings::GetSingleton().previewCardScale;
                DrawCardGrid(worn.size(), side, [&](std::size_t a_i, float a_side) {
                    const auto&     w = worn[a_i];
                    PreviewCardDesc d;
                    d.pushId  = w.armo->GetFormID();
                    d.side    = a_side;
                    d.name    = &w.name;
                    d.nameCol = OS::ui::Col(ImGuiCol_Text);
                    PreviewGrid::SceneIdentity id;
                    if (!w.modelPaths.empty() && !w.key.modName.empty()) {
                        id.plugin      = w.key.modName;
                        id.localFormId = w.key.localFormID;
                        if (const char* edid = w.armo->GetFormEditorID(); edid && *edid) {
                            id.editorId = edid;
                        }
                        id.modelPaths = w.modelPaths;
                        id.swaps      = w.swaps;
                        id.slotMask   = static_cast<std::uint32_t>(w.armo->GetSlotMask().underlying());
                        d.scene       = &id;
                    }
                    d.orderHint = static_cast<std::uint32_t>(a_i);
                    // Its name and plugin, as a style's card has, which brings up the card's picture large over them
                    if (DrawPreviewCard(d).hovered) {
                        const std::string plugin = PluginName(w.item ? w.item->source : w.key.modName);
                        OS::ui::SetTooltipF("%s\n%s", w.name.c_str(), plugin.c_str());
                    }
                });
            }
            FUCK::EndChild();

            footer.Pin();
            FUCK::Separator();
            DrawHideOutfitButtonImpl();
            DrawFootNote();
            footer.Fit();
            FUCK::EndChild();  // editor_body
            FUCK::EndChild();  // editor_fixed_root
            DrawEditorFrame();
            if (editorFont) {
                FUCK::PopFont();
            }
            return;
        }

        if constexpr (OS::ControllerSupport::kEnabled) {
            if (FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
                OS::ui::TextDisabledWrapped("$MFR_ControllerHints"_T);
                FUCK::Spacing();
            }
        }

        const float slotsW = BodyStudioLayout::LibraryWidth(0.0f, OS::ui::FontSize());
        const bool readOnly = away || actualGear;
        FUCK::BeginDisabled(readOnly);
        const bool searching = g_search[0] != '\0';
        const bool hideUnfit = Settings::GetSingleton().browserHideUnfit;
        if (searching &&
            (g_lastMatchQuery != g_search ||
             g_lastMatchCollected != browseCollectedOnly ||
             g_lastMatchArmorType != g_armorType || g_lastMatchFavorites != g_favoritesOnly ||
             g_lastMatchHideUnfit != hideUnfit)) {
            g_lastMatchQuery     = g_search;
            g_lastMatchCollected = browseCollectedOnly;
            g_lastMatchArmorType = g_armorType;
            g_lastMatchFavorites = g_favoritesOnly;
            g_lastMatchHideUnfit = hideUnfit;
            g_matchMask          = StyleCatalog::GetSingleton().MatchMask(
                g_search, browseCollectedOnly, g_armorType, g_favoritesOnly, hideUnfit);
        }

        if (g_paneMode != PaneMode::kDye) {
        // A sticky list, so each section's header stays in view over its rows
        FUCK::BeginStickyList("slots", ImVec2(slotsW, -footerH));
        if (OS::ScrollReset::Pending()) {
            FUCK::SetScrollHereY(0.0f);
        }
        // At the top, as it changes what the whole list shows
        static_cast<void>(FUCK::Checkbox("$MFR_ShowEmpty"_T, &g_showEmpty, /*alignFar*/ false));
        if (FUCK::IsItemHovered()) {
            FUCK::SetTooltip("$MFR_ShowEmptyTip"_T);
        }

        const auto isRegular = [](std::uint32_t a_bit) {
            return ((kDefaultSlotMask >> a_bit) & 1u) != 0;
        };

        // Slots with something to pick for this character, the browser's filters but no search. Worked out again when those or the
        // catalogue change, and each second, as a piece newly collected changes it too
        static std::uint32_t s_availMask  = 0;
        static std::uint32_t s_weaponMask = 0;  // weapon classes the same way
        static std::string   s_availKey;
        static double        s_availAt   = -1.0;
        {
            const std::string key = std::to_string(StyleCatalog::GetSingleton().Size()) + ":" +
                                    std::to_string(browseCollectedOnly) + ":" + std::to_string(g_armorType) + ":" +
                                    std::to_string(hideUnfit) + ":" + std::to_string(g_targetIndex);
            if (key != s_availKey || FUCK::GetTime() - s_availAt > 1.0) {
                s_availKey  = key;
                s_availAt   = FUCK::GetTime();
                s_availMask  = StyleCatalog::GetSingleton().MatchMask("", browseCollectedOnly, g_armorType, false, hideUnfit);
                s_weaponMask = StyleCatalog::GetSingleton().WeaponMatchMask(browseCollectedOnly);
            }
        }
        // A slot with nothing to pick and nothing set isn't listed, as there's nothing to do there, even with gear worn in it
        const auto worthListing = [](std::uint32_t a_bit) {
            return g_showEmpty || ((s_availMask >> a_bit) & 1u) != 0 ||
                   g_staged.EntryFor(a_bit).kind != SlotEntry::Kind::kPassthrough;
        };
        // And a weapon class the same way, only one that's equipped, set in either hand or picked counting as something set, so one set
        // while another's equipped can still be cleared
        const auto weaponWorthListing = [](WeaponClass a_class) {
            const auto bit = static_cast<std::uint32_t>(a_class);
            return g_showEmpty || g_selectedWeapon == a_class ||
                   (((s_weaponMask & g_engineWeaponMask) >> bit) & 1u) != 0 ||
                   g_staged.WeaponEntryFor(a_class).kind != SlotEntry::Kind::kPassthrough ||
                   g_staged.WeaponOverrideFor(a_class, WeaponHand::Right).has_value() ||
                   g_staged.WeaponOverrideFor(a_class, WeaponHand::Left).has_value();
        };
        const auto weaponFolded = [&](WeaponClass a_class) {
            return !weaponWorthListing(a_class) && ((s_weaponMask >> static_cast<std::uint32_t>(a_class)) & 1u) != 0;
        };

        const auto goreHidden = [](std::uint32_t a_bit) {
            if (a_bit != kBitDecapHead && a_bit != kBitDecapitate) {
                return false;
            }
            if ((g_wornMask & (1u << a_bit)) != 0) {
                return false;
            }
            return g_staged.EntryFor(a_bit).kind == SlotEntry::Kind::kPassthrough;
        };

        const float slotRowH  = FUCK::GetFrameHeight();
        const float slotIconW = OS::ui::FontSize() * 1.6f;
        const float slotClearW = OS::ui::FontSize() * 1.0f;

        const float slotIconInset = (slotIconW - OS::ui::FontSize()) * 0.5f;

        const auto drawCenteredGlyphIn = [&](const ImVec2& a_p0, float a_w,
                                             const char* a_glyph, const ImVec4& a_col,
                                             bool a_leftAlign = false) {
            const std::string g   = a_glyph;
            ImVec2             gsz = FUCK::CalcTextSize(g.c_str());
            const float glyphMargin = 3.0f * std::max(1.0f, FUCK::GetResolutionScale());
            const float glyphAvail  = a_w - glyphMargin * 2.0f;
            auto* const glyphFont   = FUCK::GetFont(FUCK::Font::kRegular);
            const bool  shrink =
                !a_leftAlign && glyphFont && glyphAvail > 0.0f && gsz.x > glyphAvail;
            if (shrink) {
                FUCK::PushFontScaled(glyphFont,
                                     g_uiScale * std::max(0.5f, glyphAvail / gsz.x));
                gsz = FUCK::CalcTextSize(g.c_str());
            }
            const float x = a_leftAlign ? a_p0.x + slotIconInset
                                        : a_p0.x + (a_w - gsz.x) * 0.5f;
            OS::ui::TextAt(ImVec2(x, a_p0.y + (slotRowH - OS::ui::FontSize()) * 0.5f),
                           OS::ui::Col(a_col), g.c_str(), g.c_str() + g.size());
            if (shrink) {
                FUCK::PopFont();
            }
        };
        const auto drawCenteredGlyph = [&](const ImVec2& a_p0, const char* a_glyph,
                                           const ImVec4& a_col) {
            drawCenteredGlyphIn(a_p0, slotIconW, a_glyph, a_col, /*leftAlign*/ true);
        };

        const auto sealIconBox = [&](const ImVec2& a_p0, float a_w) {
            FUCK::SetCursorScreenPos(a_p0);
            FUCK::Dummy(ImVec2(a_w, slotRowH));
        };

        const auto drawCenteredIconIn = [&](const ImVec2& a_p0, float a_w, const char* a_gameIcon,
                                            const char* a_glyph, const ImVec4& a_col,
                                            bool a_leftAlign = false) {
            if (!a_gameIcon) {
                drawCenteredGlyphIn(a_p0, a_w, a_glyph, a_col, a_leftAlign);
                return;
            }
            const float side = OS::ui::FontSize();
            const float w    = GameIcons::Width(a_gameIcon, side);
            const float x    = a_leftAlign ? a_p0.x + slotIconInset : a_p0.x + (a_w - w) * 0.5f;
            GameIcons::DrawAt(a_gameIcon, ImVec2(x, a_p0.y + (slotRowH - side) * 0.5f), side, OS::ui::Col(a_col));
        };

        const auto glyphButtonW = [&](const char* a_id, float a_w, const char* a_glyph,
                                      const ImVec4& a_col, const char* a_tip,
                                      const char* a_gameIcon = nullptr, bool a_ownHoverFill = true,
                                      bool a_quiet = false,
                                      bool* a_hovered = nullptr) -> bool {
            const ImVec2 p0 = FUCK::GetCursorScreenPos();
            const ImVec2 p1(p0.x + a_w, p0.y + slotRowH);
            FUCK::PushItemFlag(FUCK::ItemFlags::kNoNav, true);
            const bool clicked = FUCK::InvisibleButton(a_id, ImVec2(a_w, slotRowH));
            FUCK::PopItemFlag();
            const bool hovered = FUCK::IsItemHovered();
            if (a_hovered) {
                *a_hovered = hovered;
            }
            if (hovered) {
                OS::ui::SetTooltipF("%s", a_tip);
                if (a_ownHoverFill) {
                    OS::ui::FrameFilled(p0, p1, OS::ui::Col(ImGuiCol_ButtonHovered));
                }
            }
            if (a_quiet) {
                const ImVec4 border =
                    hovered ? a_col : ImVec4(a_col.x, a_col.y, a_col.z, a_col.w * 0.45f);
                FUCK::DrawThemedRect(ImVec2(p0.x + 1.0f, p0.y + 1.0f),
                               ImVec2(p1.x - 1.0f, p1.y - 1.0f), border, OS::ui::FrameRounding(), 1.0f);
            }
            drawCenteredIconIn(p0, a_w, a_gameIcon, a_glyph, a_col,
                               /*leftAlign*/ a_w == slotIconW);
            sealIconBox(p0, a_w);
            return clicked;
        };

        const auto rowBand = [&](const ImVec2& a_p0, float a_w, bool a_selected) -> bool {
            const ImVec2 p1(a_p0.x + a_w, a_p0.y + slotRowH);
            const ImVec2 mouse   = FUCK::GetMousePos();
            const bool   hovered = !(mouse.x < a_p0.x || mouse.x > p1.x || mouse.y < a_p0.y ||
                                   mouse.y > p1.y);
            if (hovered) {
                OS::ui::FrameFilled(a_p0, p1, OS::ui::Col(ImGuiCol_HeaderHovered));
            } else if (a_selected) {
                OS::ui::FrameFilled(a_p0, p1, OS::ui::Col(ImGuiCol_Header));
            }
            return hovered;
        };

        const auto glyphButton = [&](const char* a_id, const char* a_glyph,
                                     const ImVec4& a_col, const char* a_tip,
                                     const char* a_gameIcon = nullptr, bool a_ownHoverFill = true,
                                     bool a_quiet = false,
                                     bool* a_hovered = nullptr) -> bool {
            return glyphButtonW(a_id, slotIconW, a_glyph, a_col, a_tip, a_gameIcon,
                                a_ownHoverFill, a_quiet, a_hovered);
        };

        const auto elide = [&](const std::string& a_text, float a_w, bool& a_cut) -> std::string {
            return ElideToWidth(a_text, a_w, a_cut);
        };

        const auto rulesPublished = OS::WorldWatch::GetPublished();
        const auto ruleEngineState = OS::RuleStore::GetEngineState();
        // A pin means nothing is being composed, and the decision's overlay is
        // left over from before it. Treat it as "no rules touching anything".
        const bool rulesLiveNow = ruleEngineState.engineEnabled && !ruleEngineState.pinned;
        std::map<std::string, std::string> ruleNamesById;
        if (rulesLiveNow && !rulesPublished.decision.overlaySource.empty()) {
            for (const auto& r : OS::RuleStore::Merged()) {
                ruleNamesById.emplace(r.id, r.name);
            }
        }

        const bool requireWornForStyles = Settings::GetSingleton().requireWornForStyles;

        const auto drawSlotRow = [&](const SlotRow& row) {
            const auto& entry    = g_staged.EntryFor(row.bit);
            const bool  hasEntry = entry.kind != SlotEntry::Kind::kPassthrough;
            const bool  hidden   = entry.kind == SlotEntry::Kind::kHide;
            const bool  allowHide = !StyleRequiresWornItem(row.bit);

            const auto ruleIt = rulesLiveNow ? rulesPublished.decision.activeOverlay.find(row.bit)
                                             : rulesPublished.decision.activeOverlay.end();
            const bool ruleTouches =
                ruleIt != rulesPublished.decision.activeOverlay.end() &&
                ruleIt->second.kind != SlotEntry::Kind::kPassthrough;
            const bool ruleHides =
                ruleTouches && ruleIt->second.kind == SlotEntry::Kind::kHide;

            FUCK::PushID(static_cast<int>(row.bit));

            if (g_stagedClaims.IsCovered(row.bit)) {
                const std::uint32_t ownerBit = g_stagedClaims.owner[row.bit];
                std::string         ownerName;
                if (auto* armo = StyleRef::Resolve(g_staged.EntryFor(ownerBit).style)) {
                    const char* nm = armo->GetName();  // guard: std::string + null is UB
                    ownerName = nm ? nm : "";
                }
                if (ownerName.empty()) {
                    for (const auto& ownerRow : kSlots) {
                        if (ownerRow.bit == ownerBit) {
                            ownerName = FUCK::Translate(ownerRow.key);
                            break;
                        }
                    }
                }

                const ImVec2 coveredP0 = FUCK::GetCursorScreenPos();
                FUCK::Dummy(ImVec2(FUCK::GetContentRegionAvail().x, slotRowH));
                const bool coveredHovered = FUCK::IsItemHovered();
                drawCenteredGlyph(coveredP0, ICON_FA_LINK, kCoveredText);
                if (coveredHovered) {
                    // The tooltip names the slot as well as the owner: nothing
                    // else on the row says which slot it is.
                    OS::ui::SetTooltipF("$MFR_SlotCoveredTip"_T,
                                        FUCK::Translate(row.key), row.bit + 30,
                                        ownerName.c_str());
                }
                FUCK::PopID();
                return;
            }

            std::string caption        = KindLabel(entry);
            const bool  hasStyle      = entry.kind == SlotEntry::Kind::kStyle;
            bool        styleResolves = false;
            if (hasStyle) {
                if (auto* armo = StyleRef::Resolve(entry.style)) {
                    styleResolves  = true;
                    const char* nm = armo->GetName();  // guard: std::string + null is UB
                    caption        = nm ? nm : "";
                } else {
                    caption = "$MFR_MissingShort"_T;
                }
            }

            std::string ruleCause;
            if (ruleTouches) {
                const auto srcIt = rulesPublished.decision.overlaySource.find(row.bit);
                if (srcIt != rulesPublished.decision.overlaySource.end()) {
                    const auto nameIt = ruleNamesById.find(srcIt->second);
                    if (nameIt != ruleNamesById.end()) {
                        ruleCause = nameIt->second;
                    }
                }
                caption += "   ";
                caption += ruleHides ? "$MFR_RowHiddenByRule"_T : "$MFR_RowSetByRule"_T;
            }

            const bool canApplyHere = CanApplyStyleBit(
                row.bit, g_wornMask, g_stagedCoverage[row.bit], requireWornForStyles,
                ShieldStyleMayConjure(g_shieldObjectFree, true), /*previewing*/ true);
            const bool canApplyOutside = CanApplyStyleBit(
                row.bit, g_wornMask, g_stagedCoverage[row.bit], requireWornForStyles,
                /*shieldConjurable*/ false, /*previewing*/ false);
            const bool noGearUnder =
                EditorGate::ShouldWarnNoWornGear(hasStyle, styleResolves, canApplyHere);
            // Drawn here by the preview alone: the worn rule is on, nothing is
            // worn under this piece, and it goes the moment the editor closes.
            const bool previewOnly = EditorGate::ShouldWarnPreviewOnly(
                hasStyle, styleResolves, canApplyHere, canApplyOutside);
            if (noGearUnder) {
                caption += "   ";
                caption += "$MFR_RowNothingUnder"_T;
            } else if (previewOnly) {
                caption += "   ";
                caption += "$MFR_RowPreviewOnly"_T;
            }

            const bool matched = searching && ((g_matchMask >> row.bit) & 1u);
            const bool empty   = !hasEntry && !((g_wornMask >> row.bit) & 1u);

            const auto clearSlot = [&] {
                CrashGuard::ClearPreviewing();
                ClearSlot(g_staged, row.bit);
                Push();
                EditorStyle::PlayUISound("UIMenuCancel");
            };
            const auto toggleHide = [&] {
                CrashGuard::ClearPreviewing();
                ToggleHideSlot(g_staged, row.bit);
                Push();
                EditorStyle::PlayUISound("UIMenuOK");
            };
            const auto selectSlot = [&] {
                ClearBrowseDimensions();  // armour takes back precedence
                g_selectedBit = row.bit;
                // A tutorial step may be waiting for exactly this. A no-op when
                // none is, so no guard belongs here.
                Tutorial::NotifyAction(Tutorial::Action::kSelectedSlot);
                if (FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
                }
            };

            const ImVec2 bandP0 = FUCK::GetCursorScreenPos();
            rowBand(bandP0, FUCK::GetContentRegionAvail().x,
                    ArmourDimensionLive() && g_selectedBit == row.bit);

            const ImVec4 iconCol = ruleTouches            ? kGold
                                   : (hidden || noGearUnder) ? kUnfitText
                                               : FUCK::GetStyleColorVec4(ImGuiCol_Text);
            const std::string slotName =
                OS::ui::FormatF("$MFR_SlotTip"_T, FUCK::Translate(row.key), row.bit + 30);
            const std::string shieldIconTip = slotName + "\n" + "$MFR_IconOpensTip"_T;
            bool iconHovered = false;
            if (allowHide) {
                const std::string visTip =
                    slotName + "\n" + "$MFR_SlotOpenTip"_T + "\n" +
                    (hidden ? "$MFR_SlotShowTip"_T : "$MFR_SlotHideTip"_T);
                if (glyphButton("##vis", row.icon, iconCol, visTip.c_str(),
                                GameIcons::ForSlotBit(row.bit),
                                /*ownHoverFill*/ false, /*quiet*/ false, &iconHovered)) {
                    // Selects. One rule for every row: left click anywhere
                    // opens it, right click hides.
                    selectSlot();
                }
            } else {
                if (glyphButton("##icon", row.icon, iconCol, shieldIconTip.c_str(),
                                /*gameIcon*/ nullptr,
                                /*ownHoverFill*/ false)) {
                    selectSlot();
                }
            }

            FUCK::SameLine(0, OS::ui::ItemSpacing().x);
            const float labelW = FUCK::GetContentRegionAvail().x -
                                 (hasEntry ? slotClearW + OS::ui::ItemSpacing().x + OS::ui::EdgeClearance()
                                           : 0.0f);
            bool              captionCut = false;
            const std::string shown      = elide(caption, labelW, captionCut);
            ImVec4 labelCol = FUCK::GetStyleColorVec4(ImGuiCol_Text);
            if (matched) {
                labelCol = kGold;  // gold: search hit
            } else if (hidden || noGearUnder) {
                labelCol = kUnfitText;
            } else if (empty) {
                labelCol = FUCK::GetStyleColorVec4(ImGuiCol_TextDisabled);
            }
            const ImVec2 labelP0 = ImVec2(FUCK::GetCursorScreenPos().x, bandP0.y);
            FUCK::SetCursorScreenPos(labelP0);
            bool rowClicked = FUCK::InvisibleButton(
                "##row", ImVec2(labelW > 1.0f ? labelW : 1.0f, slotRowH));
            const bool rowHovered = FUCK::IsItemHovered();

            if (rowClicked) {
                selectSlot();
            }
            if ((rowHovered || iconHovered) && allowHide && FUCK::IsMouseClicked(1)) {
                toggleHide();
            }
            if (rowHovered) {
                const auto withFullName = [&](std::string a_tip) {
                    if (captionCut) {
                        a_tip += "\n";
                        a_tip += caption;
                    }
                    FUCK::SetTooltip(a_tip.c_str());
                };
                if (ruleTouches) {
                    const std::string because =
                        ruleCause.empty()
                            ? std::string(ruleHides ? "$MFR_RowRuleHides"_T : "$MFR_RowRuleSets"_T)
                            : OS::ui::FormatF(ruleHides ? "$MFR_RowRuleHidesNamed"_T : "$MFR_RowRuleSetsNamed"_T,
                                              ruleCause.c_str());
                    withFullName(OS::ui::FormatF("$MFR_SlotTip"_T, FUCK::Translate(row.key), row.bit + 30) + "\n\n" +
                                 because + "\n" + "$MFR_RowRuleKept"_T);
                } else if (noGearUnder) {
                    withFullName(allowHide ? "$MFR_RowNothingUnderTip"_T : "$MFR_RowShieldBusyTip"_T);
                } else if (previewOnly) {
                    // The preview is carrying this piece; say where it stops.
                    withFullName("$MFR_RowPreviewOnlyTip"_T);
                } else {
                    withFullName(OS::ui::FormatF("$MFR_SlotTip"_T, FUCK::Translate(row.key),
                                                 row.bit + 30));  // number for mod pages
                }
            }

            if (rowHovered && hasEntry &&
                OS::ControllerSupport::kEnabled &&
                        FUCK::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)) {  // Y
                clearSlot();
            }

            if (hasEntry) {
                const std::string clrTip = slotName + "\n" + "$MFR_ClearToBaseTip"_T;
                FUCK::SetCursorScreenPos(
                    ImVec2(labelP0.x + labelW + OS::ui::ItemSpacing().x, labelP0.y));
                if (glyphButtonW("##clr", slotClearW, ICON_FA_ROTATE_LEFT,
                                 FUCK::GetStyleColorVec4(ImGuiCol_Text),
                                 clrTip.c_str(),
                                 /*gameIcon*/ nullptr,
                                 /*ownHoverFill*/ false, /*quiet*/ true)) {
                    clearSlot();
                }
            }
            OS::ui::TextAt(
                ImVec2(labelP0.x, labelP0.y + (slotRowH - OS::ui::FontSize()) * 0.5f),
                OS::ui::Col(labelCol), shown.c_str());
            FUCK::PopID();
        };

        const auto drawWeaponRow = [&](WeaponClass a_class) {
            const bool selectedClass = g_selectedWeapon == a_class;
            const auto editHand =
                selectedClass && SupportsHandOverrides(a_class)
                    ? g_selectedWeaponHand
                    : WeaponHand::Both;
            const auto& entry =
                g_staged.ResolvedWeaponEntryFor(a_class, editHand);
            const bool hasEntry =
                entry.kind != SlotEntry::Kind::kPassthrough;
            const bool hasHandOverride =
                editHand != WeaponHand::Both &&
                g_staged.WeaponOverrideFor(a_class, editHand).has_value();
            const bool showClear = hasEntry || hasHandOverride;

            const char* label = FUCK::Translate(ClassLabelKey(a_class));

            std::string caption;
            if (editHand == WeaponHand::Right) {
                caption = std::string("[") + "$MFR_HandRight"_T + "] ";
            } else if (editHand == WeaponHand::Left) {
                caption = std::string("[") + "$MFR_HandLeft"_T + "] ";
            }
            bool styleResolved = false;
            if (entry.kind == SlotEntry::Kind::kStyle) {
                const bool  isAmmo   = a_class == WeaponClass::Arrows || a_class == WeaponClass::Bolts;
                bool        resolved = false;
                const char* nm       = nullptr;
                if (isAmmo) {
                    if (auto* ammo = StyleRef::ResolveAmmo(entry.style)) {
                        resolved = true;
                        nm       = ammo->GetName();
                    }
                } else if (auto* weap = StyleRef::ResolveWeapon(entry.style)) {
                    resolved = true;
                    nm       = weap->GetName();
                }
                caption += resolved ? (nm ? nm : "") : "$MFR_MissingShort"_T;  // nm null guard: std::string + null is UB
                styleResolved = resolved;
            } else {
                caption += "$MFR_StateEquipped"_T;
            }
            if (editHand != WeaponHand::Both &&
                !g_staged.WeaponOverrideFor(a_class, editHand)) {
                caption += " (";
                caption += "$MFR_HandInherited"_T;
                caption += ")";
            }

            const bool noWeaponHere = EditorGate::ShouldWarnNoEngineWeapon(
                entry.kind == SlotEntry::Kind::kStyle, styleResolved,
                ((g_engineWeaponMask >> static_cast<std::uint32_t>(a_class)) & 1u) != 0);
            // Not equipped shows as the name in amber, with the reason in the tooltip, as a word after it was cut off in a
            // narrow list

            const auto clearEntry = [&] {
                CrashGuard::ClearPreviewing();
                if (ClearWeaponHandActionFor(editHand, hasHandOverride) ==
                    WeaponHandClearAction::InheritBoth) {
                    g_staged.ClearWeaponHandOverride(a_class, editHand);
                } else {
                    g_staged.SetWeaponPassthroughForSelection(
                        a_class, editHand);
                }
                Push();
                EditorStyle::PlayUISound("UIMenuCancel");
            };

            FUCK::PushID(static_cast<int>(a_class));

            const ImVec2 wBandP0 = FUCK::GetCursorScreenPos();
            rowBand(wBandP0, FUCK::GetContentRegionAvail().x, g_selectedWeapon == a_class);

            const auto selectWeapon = [&] {
                Tutorial::NotifyAction(Tutorial::Action::kSelectedSlot);
                if (g_selectedWeapon != a_class) {
                    g_selectedWeaponHand = WeaponHand::Both;
                }
                ClearBrowseDimensions();
                g_selectedWeapon = a_class;  // takes precedence over the armour slot
                if (FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
                }
            };
            const std::string wIconTip =
                OS::ui::FormatF("$MFR_WSlotTip"_T, label, BipedSlotForClass(a_class)) + "\n" +
                "$MFR_IconOpensTip"_T;
            if (glyphButton("##icon", kWeaponIcon[static_cast<std::size_t>(a_class)],
                            FUCK::GetStyleColorVec4(ImGuiCol_Text), wIconTip.c_str(),
                            GameIcons::ForWeapon(a_class),
                            /*ownHoverFill*/ false)) {
                selectWeapon();
            }

            // --- label: the row's single nav stop; click/A selects the class ---
            FUCK::SameLine(0, OS::ui::ItemSpacing().x);
            const float labelW = FUCK::GetContentRegionAvail().x -
                                 (showClear ? slotClearW + OS::ui::ItemSpacing().x + OS::ui::EdgeClearance()
                                            : 0.0f);
            bool              captionCut = false;
            const std::string shown      = elide(caption, labelW, captionCut);
            const ImVec2 labelP0 = ImVec2(FUCK::GetCursorScreenPos().x, wBandP0.y);
            FUCK::SetCursorScreenPos(labelP0);
            const bool weaponRowHit = FUCK::InvisibleButton(
                "##row", ImVec2(labelW > 1.0f ? labelW : 1.0f, slotRowH));
            const bool rowHovered = FUCK::IsItemHovered();
            const bool weaponRowClicked = weaponRowHit;
            if (weaponRowClicked) {
                selectWeapon();
            }
            if (rowHovered) {
                std::string tip = OS::ui::FormatF("$MFR_WSlotTip"_T, label,
                                                  BipedSlotForClass(a_class));
                if (noWeaponHere) {
                    tip += "\n\n";
                    tip += "$MFR_WNotEquippedTip"_T;
                }
                if (captionCut) {
                    tip += "\n";
                    tip += caption;
                }
                FUCK::SetTooltip(tip.c_str());
            }

            // Gamepad: Y = clear only. Weapon rows have nothing to hide (spec
            // §3a).
            if (rowHovered && showClear &&
                OS::ControllerSupport::kEnabled &&
                        FUCK::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)) {
                clearEntry();
            }

            // --- X: hand overrides inherit Both, else the real weapon ---
            if (showClear) {
                const char* clearTip =
                    ClearWeaponHandActionFor(editHand, hasHandOverride) ==
                            WeaponHandClearAction::InheritBoth
                        ? "$MFR_ClearHandOverrideTip"_T
                        : "$MFR_ClearToRealWeaponTip"_T;
                FUCK::SetCursorScreenPos(
                    ImVec2(labelP0.x + labelW + OS::ui::ItemSpacing().x, labelP0.y));
                if (glyphButtonW("##clr", slotClearW, ICON_FA_ROTATE_LEFT,
                                 FUCK::GetStyleColorVec4(ImGuiCol_Text), clearTip,
                                 /*gameIcon*/ nullptr,
                                 /*ownHoverFill*/ false, /*quiet*/ true)) {
                    clearEntry();
                }
            }

            const ImVec4 kNotEquipped{ 0.95f, 0.75f, 0.25f, 1.0f };
            OS::ui::TextAt(
                ImVec2(labelP0.x, labelP0.y + (slotRowH - OS::ui::FontSize()) * 0.5f),
                OS::ui::Col(noWeaponHere ? kNotEquipped : FUCK::GetStyleColorVec4(ImGuiCol_Text)), shown.c_str());
            FUCK::PopID();
        };

        if (FUCK::StickyHeader("$MFR_Sec_Appearance"_T, nullptr, -1,
                               ImGuiTreeNodeFlags_DefaultOpen)) {
            FUCK::PushID("appearance");

            if (RE::Actor* const subjectActor = CurrentTargetActor()) {
                const auto subject = HeadPart::OfferKeyFor(subjectActor);
                if (subject.Valid() && g_hairStylesFor != subject) {
                    g_hairStyles    = HairStyle::AvailableFor(subjectActor);
                    g_hairSources.clear();
                    for (const auto& e : g_hairStyles) {
                        if (!e.source.empty()) {
                            g_hairSources.push_back(e.source);
                        }
                    }
                    std::ranges::sort(g_hairSources);
                    g_hairSources.erase(
                        std::unique(g_hairSources.begin(), g_hairSources.end()),
                        g_hairSources.end());
                    g_hairSourceSel = -1;
                    g_hairStylesFor = subject;
                    std::map<std::string, std::size_t> bySource;
                    for (const auto& e : g_hairStyles) {
                        ++bySource[e.source.empty() ? "$MFR_NoPlugin"_T : e.source];
                    }
                    spdlog::info("HairStyle: {} hair part(s) offered for actor {:08X} "
                                 "(race {:08X}, sex {}), from {} plugin(s).",
                                 g_hairStyles.size(), subject.actor, subject.race,
                                 subject.sex, bySource.size());
                    for (const auto& [src, n] : bySource) {
                        spdlog::info("HairStyle:   {:>5} from {}", n, src);
                    }
                }

                auto* const currentPart = StagedHairStylePart();
                std::string current     = "$MFR_HairStyleNone"_T;
                for (const auto& e : g_hairStyles) {
                    if (e.part == currentPart) {
                        current = e.name;
                        break;
                    }
                }
                auto caption = current;
                const ImVec2 hBandP0 = FUCK::GetCursorScreenPos();
                rowBand(hBandP0, FUCK::GetContentRegionAvail().x, g_selectedHair);
                const auto selectHair = [&] {
                    Tutorial::NotifyAction(Tutorial::Action::kSelectedSlot);
                    ClearBrowseDimensions();
                    g_selectedHair       = true;
                    if (FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
                    }
                    EditorStyle::PlayUISound("UIMenuFocus");
                };
                const std::string hairIconTip =
                    std::string("$MFR_HairStyleTip"_T) + "\n" + "$MFR_IconOpensTip"_T;
                if (glyphButton("##hairicon", ICON_FA_USER,
                                FUCK::GetStyleColorVec4(ImGuiCol_Text), hairIconTip.c_str(),
                                GameIcons::ForHair(),
                                /*ownHoverFill*/ false)) {
                    selectHair();
                }
                FUCK::SameLine(0, OS::ui::ItemSpacing().x);
                const bool  hairCanClear = !g_staged.hairStyle.Empty();
                const float hairLabelW =
                    FUCK::GetContentRegionAvail().x -
                    (hairCanClear
                         ? slotClearW + OS::ui::ItemSpacing().x + OS::ui::EdgeClearance()
                         : 0.0f);
                bool              hairCut   = false;
                const std::string hairShown = elide(caption, hairLabelW, hairCut);
                const ImVec2 hairP0 = ImVec2(FUCK::GetCursorScreenPos().x, hBandP0.y);
                FUCK::SetCursorScreenPos(hairP0);
                const bool hairRowHit = FUCK::InvisibleButton(
                    "##row", ImVec2(hairLabelW > 1.0f ? hairLabelW : 1.0f, slotRowH));
                const bool hairHovered    = FUCK::IsItemHovered();
                const bool hairRowClicked = hairRowHit;
                const bool hairClearAsked =
                    hairHovered && hairCanClear &&
                    OS::ControllerSupport::kEnabled &&
                        FUCK::IsKeyPressed(ImGuiKey_GamepadFaceUp, false);
                if (hairRowClicked) {
                    selectHair();
                }
                if (hairHovered) {
                    std::string tip = "$MFR_HairStyleTip"_T;
                    if (hairCut) {
                        tip += "\n";
                        tip += caption;
                    }
                    if (const auto why =
                            SkippedDefaultReason(CurrentTargetActor(), HeadPart::Kind::kHair)) {
                        tip += "\n";
                        tip += *why == HeadPartPlan::Reject::kWrongSex
                                   ? "$MFR_DefaultWrongSex"_T
                                   : "$MFR_DefaultWrongRace"_T;
                    }
                    FUCK::SetTooltip(tip.c_str());
                }
                if (hairCanClear) {
                    FUCK::SetCursorScreenPos(
                        ImVec2(hairP0.x + hairLabelW + OS::ui::ItemSpacing().x, hairP0.y));
                    if (glyphButtonW("##clrhair", slotClearW, ICON_FA_ROTATE_LEFT,
                                     FUCK::GetStyleColorVec4(ImGuiCol_Text),
                                     "$MFR_HairClearTip"_T,
                                     /*gameIcon*/ nullptr,
                                     /*ownHoverFill*/ false, /*quiet*/ true) ||
                        hairClearAsked) {
                        g_staged.hairStyle = StyleRefKey{};
                        g_hairHoverKey     = StyleRefKey{};
                        Push();
                        if (subjectActor && !subjectActor->IsPlayerRef()) {
                            RestoreHairStyleOf(subjectActor);
                        }
                        EditorStyle::PlayUISound("UIMenuFocus");
                    }
                }
                const bool hairMatched =
                    HeadListHasSearchHit(g_hairStyles, g_hairSourceSel, g_hairSources);
                OS::ui::TextAt(
                    ImVec2(hairP0.x, hairP0.y + (slotRowH - OS::ui::FontSize()) * 0.5f),
                    OS::ui::Col(hairMatched ? kGold
                                            : FUCK::GetStyleColorVec4(ImGuiCol_Text)),
                    hairShown.c_str());

                const auto headPartRow = [&](HeadPart::Kind a_kind, bool& a_selected,
                                             HeadPartPane& a_pane, const char* a_glyph,
                                             const char* a_tipKey, const char* a_noneText) {
                    FUCK::PushID(HeadPart::KindName(a_kind));
                    auto* const shown = StagedHeadPart(a_kind);
                    std::string caption = a_noneText;
                    for (const auto& e : a_pane.parts) {
                        if (e.part == shown) {
                            caption = e.name;
                            break;
                        }
                    }
                    const ImVec2 bandP0 = FUCK::GetCursorScreenPos();
                    rowBand(bandP0, FUCK::GetContentRegionAvail().x, a_selected);
                    const auto selectPart = [&] {
                        Tutorial::NotifyAction(Tutorial::Action::kSelectedSlot);
                        ClearBrowseDimensions();
                        a_selected       = true;
                        if (FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
                        }
                        EditorStyle::PlayUISound("UIMenuFocus");
                    };
                    const std::string partIconTip =
                        std::string(a_tipKey) + "\n" + "$MFR_IconOpensTip"_T;
                    if (glyphButton("##icon", a_glyph,
                                    FUCK::GetStyleColorVec4(ImGuiCol_Text),
                                    partIconTip.c_str(),
                                    /*gameIcon*/ nullptr,
                                    /*ownHoverFill*/ false)) {
                        selectPart();
                    }
                    FUCK::SameLine(0, OS::ui::ItemSpacing().x);
                    const bool canClear = !StagedHeadPartKey(a_kind).Empty();
                    const float labelW = FUCK::GetContentRegionAvail().x -
                                         (canClear ? slotClearW + OS::ui::ItemSpacing().x +
                                                           OS::ui::EdgeClearance()
                                                   : 0.0f);
                    bool              cut   = false;
                    const std::string shownText = elide(caption, labelW, cut);
                    const ImVec2 p0 = ImVec2(FUCK::GetCursorScreenPos().x, bandP0.y);
                    FUCK::SetCursorScreenPos(p0);
                    const bool partHit     = FUCK::InvisibleButton(
                        "##row", ImVec2(labelW > 1.0f ? labelW : 1.0f, slotRowH));
                    const bool partHovered = FUCK::IsItemHovered();
                    const bool partClicked = partHit;
                    const bool partClearAsked =
                        partHovered && canClear &&
                        OS::ControllerSupport::kEnabled &&
                        FUCK::IsKeyPressed(ImGuiKey_GamepadFaceUp, false);
                    if (partClicked) {
                        selectPart();
                    }
                    if (FUCK::IsItemHovered()) {
                        std::string tip = a_tipKey;
                        if (cut) {
                            tip += "\n";
                            tip += caption;
                        }
                        if (const auto why =
                                SkippedDefaultReason(CurrentTargetActor(), a_kind)) {
                            tip += "\n";
                            tip += *why == HeadPartPlan::Reject::kWrongSex
                                       ? "$MFR_DefaultWrongSex"_T
                                       : "$MFR_DefaultWrongRace"_T;
                        }
                        FUCK::SetTooltip(tip.c_str());
                    }
                    if (canClear) {
                        FUCK::SetCursorScreenPos(
                            ImVec2(p0.x + labelW + OS::ui::ItemSpacing().x, p0.y));
                        if (glyphButtonW("##clr", slotClearW, ICON_FA_ROTATE_LEFT,
                                         FUCK::GetStyleColorVec4(ImGuiCol_Text),
                                         "$MFR_HeadPartClearTip"_T,
                                         /*gameIcon*/ nullptr,
                                         /*ownHoverFill*/ false, /*quiet*/ true) ||
                            partClearAsked) {
                            StagedHeadPartKey(a_kind) = StyleRefKey{};
                            a_pane.hoverShown         = nullptr;
                            Push();
                            EditorStyle::PlayUISound("UIMenuFocus");
                        }
                    }
                    const bool partMatched = HeadListHasSearchHit(
                        a_pane.parts, a_pane.sourceSel, a_pane.sources);
                    OS::ui::TextAt(
                        ImVec2(p0.x, p0.y + (slotRowH - OS::ui::FontSize()) * 0.5f),
                        OS::ui::Col(partMatched ? kGold
                                                : FUCK::GetStyleColorVec4(ImGuiCol_Text)),
                        shownText.c_str());
                    FUCK::PopID();
                };

                const bool playerHead = HeadPart::CanEdit(subjectActor);
                const bool npcRoute   = !playerHead && NpcHair::Handles(HeadPart::Kind::kFacialHair);
                const auto subjectKey = HeadPart::OfferKeyFor(subjectActor);
                for (auto&& [pane, kind] :
                     { std::pair{ &g_eyesPane, HeadPart::Kind::kEyes },
                       std::pair{ &g_browsPane, HeadPart::Kind::kBrows },
                       std::pair{ &g_facialPane, HeadPart::Kind::kFacialHair } }) {
                    if (!playerHead && !(npcRoute && kind == HeadPart::Kind::kFacialHair)) {
                        continue;  // not offered on her, so not built for her
                    }
                    if (subjectKey.Valid() && pane->partsFor != subjectKey) {
                        pane->parts = HeadPart::AvailableFor(subjectActor, kind);
                        pane->sources.clear();
                        for (const auto& e : pane->parts) {
                            if (!e.source.empty()) {
                                pane->sources.push_back(e.source);
                            }
                        }
                        std::ranges::sort(pane->sources);
                        pane->sources.erase(
                            std::unique(pane->sources.begin(), pane->sources.end()),
                            pane->sources.end());
                        pane->sourceSel = -1;
                        pane->partsFor  = subjectKey;
                    }
                }
                const bool npcBeard = npcRoute && !g_facialPane.parts.empty();
                if (!playerHead && !npcBeard) {
                    if (AnyHeadPartSelected() && !g_selectedHair) {
                        ClearBrowseDimensions();
                        g_selectionEmpty = true;
                    }
                } else {
                if (!playerHead && (g_selectedEyes || g_selectedBrows)) {
                    // A follower's eyes and brows have no row, so a selection
                    // carried over from the player cannot stay lit.
                    ClearBrowseDimensions();
                    g_selectionEmpty = true;
                }

                if (playerHead) {
                    headPartRow(HeadPart::Kind::kEyes, g_selectedEyes, g_eyesPane,
                                ICON_FA_EYE, "$MFR_EyesTip"_T, "$MFR_EyesNone"_T);
                    headPartRow(HeadPart::Kind::kBrows, g_selectedBrows, g_browsPane,
                                ICON_FA_FACE_SMILE, "$MFR_BrowsTip"_T, "$MFR_BrowsNone"_T);
                }
                // Only with beards to offer this character, so most women's lists don't carry an empty row
                if (!g_facialPane.parts.empty() || g_showEmpty) {
                    headPartRow(HeadPart::Kind::kFacialHair, g_selectedFacial, g_facialPane,
                                ICON_FA_FACE_SMILE, "$MFR_FacialHairTip"_T, "$MFR_FacialHairNone"_T);
                }
                }  // end the gate on the eye, brow and facial hair rows
            }
            bool bodyChoicesAvailable = ObodyApi::Present() && !g_bodyPresets.empty();
#if defined(FR_BODY_STUDIO)
            const auto customBodyPresets = BodyPresetStore::GetSingleton().Snapshot();
            bodyChoicesAvailable = bodyChoicesAvailable ||
                                   (ObodyApi::Present() && !customBodyPresets.empty());
            const bool bodyMatched = BodyListHasSearchHit(customBodyPresets);
#else
            const bool bodyMatched = BodyListHasSearchHit();
#endif
            if (bodyChoicesAvailable) {
                FUCK::PushID("body");
                if (!ObodyApi::Available()) {
                    OS::ui::TextDisabledWrapped("$MFR_BodyBusy"_T);
                } else {
                    int cur = 0;
                    for (std::size_t i = 0; i < g_bodyPresets.size(); ++i) {
                        if (g_bodyPresets[i] == g_staged.obodyPreset) {
                            cur = static_cast<int>(i) + 1;
                            break;
                        }
                    }
                    const ImVec2 bBandP0 = FUCK::GetCursorScreenPos();
                    rowBand(bBandP0, FUCK::GetContentRegionAvail().x, g_selectedBody);
                    const auto selectBody = [&] {
                        Tutorial::NotifyAction(Tutorial::Action::kSelectedSlot);
                        ClearBrowseDimensions();
                        g_selectedBody = true;
                        if (FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
                        }
                    };
                    const std::string bodyIconTip =
                        std::string("$MFR_BodyTip"_T) + "\n" + "$MFR_IconOpensTip"_T;
                    if (glyphButton("##icon", ICON_FA_PERSON_DRESS,
                                    FUCK::GetStyleColorVec4(ImGuiCol_Text),
                                    bodyIconTip.c_str(),
                                    /*gameIcon*/ nullptr,
                                    /*ownHoverFill*/ false)) {
                        selectBody();
                    }
                    FUCK::SameLine(0, OS::ui::ItemSpacing().x);
#if defined(FR_BODY_STUDIO)
                    const auto currentCustom = g_staged.customBodyPresetId.empty()
                        ? std::optional<BodyPreset>{}
                        : BodyPresetStore::GetSingleton().Find(
                              g_staged.customBodyPresetId);
#endif
                    const std::string bodyCaption =
#if defined(FR_BODY_STUDIO)
                        currentCustom
                            ? currentCustom->name + "  " + "$MFR_BodyCustomTag"_T
                            : (!g_staged.customBodyPresetId.empty()
                                   ? std::string{ "$MFR_BodyCustomMissing"_T }
                                   : (g_staged.obodyPreset.empty()
                                          ? std::string{ "$MFR_BodyNoChange"_T }
                                          : g_staged.obodyPreset));
#else
                        g_staged.obodyPreset.empty()
                            ? std::string{ "$MFR_BodyNoChange"_T }
                            : g_staged.obodyPreset;
#endif
                    // Reserve the clear X, or the X drawn after a full-width
                    // label lands past the right edge and is clipped away.
                    const bool  bodyCanClear = !g_staged.obodyPreset.empty()
#if defined(FR_BODY_STUDIO)
                        || !g_staged.customBodyPresetId.empty()
#endif
                        ;
                    const float bodyLabelW =
                        FUCK::GetContentRegionAvail().x -
                        (bodyCanClear
                             ? slotClearW + OS::ui::ItemSpacing().x + OS::ui::EdgeClearance()
                             : 0.0f);
                    bool              bodyCut = false;
                    const std::string bodyShown = elide(bodyCaption, bodyLabelW, bodyCut);
                    const ImVec2 bodyP0 = ImVec2(FUCK::GetCursorScreenPos().x, bBandP0.y);
                    FUCK::SetCursorScreenPos(bodyP0);
                    const bool bodyRowHit = FUCK::InvisibleButton(
                        "##row", ImVec2(bodyLabelW > 1.0f ? bodyLabelW : 1.0f, slotRowH));
                    const bool bodyHovered    = FUCK::IsItemHovered();
                    const bool bodyRowClicked = bodyRowHit;
                    const bool bodyClearAsked =
                        bodyHovered &&
                        OS::ControllerSupport::kEnabled &&
                        FUCK::IsKeyPressed(ImGuiKey_GamepadFaceUp, false);
                    if (bodyRowClicked) {
                        selectBody();
                    }
                    if (bodyHovered) {
                        std::string tip = "$MFR_BodyTip"_T;
                        if (bodyCut) {
                            tip += "\n";
                            tip += bodyCaption;
                        }
#if defined(FR_BODY_STUDIO)
                        if (currentCustom) {
                            tip += "\n";
                            tip += "$MFR_BodyCustomTip"_T;
                        }
#endif
                        FUCK::SetTooltip(tip.c_str());
                    }
                    if (bodyCanClear) {
                        FUCK::SetCursorScreenPos(
                            ImVec2(bodyP0.x + bodyLabelW + OS::ui::ItemSpacing().x, bodyP0.y));
                        if (glyphButtonW("##clrbody", slotClearW, ICON_FA_ROTATE_LEFT,
                                         FUCK::GetStyleColorVec4(ImGuiCol_Text),
                                         "$MFR_BodyClearTip"_T,
                                         /*gameIcon*/ nullptr,
                                         /*ownHoverFill*/ false, /*quiet*/ true) ||
                            bodyClearAsked) {
                            g_staged.obodyPreset.clear();
#if defined(FR_BODY_STUDIO)
                            g_staged.customBodyPresetId.clear();
#endif
                            g_bodyHoverName.clear();
                            g_bodyHoverPending.clear();
                            Push();
                            RestoreStagedBody(CurrentTargetActor());
                            EditorStyle::PlayUISound("UIMenuFocus");
                        }
                    }
                    OS::ui::TextAt(
                        ImVec2(bodyP0.x, bodyP0.y + (slotRowH - OS::ui::FontSize()) * 0.5f),
                        OS::ui::Col(bodyMatched ? kGold
                                                : FUCK::GetStyleColorVec4(ImGuiCol_Text)),
                        bodyShown.c_str());
                }
                FUCK::PopID();
            }
            FUCK::PopID();
        }
        if (RE::Actor* const slotSubject = CurrentTargetActor();
            slotSubject && HeadPart::CanEdit(slotSubject) &&
            !HeadPart::DiscoveredSlots().empty()) {
            const auto subjectKey = HeadPart::OfferKeyFor(slotSubject);
            // Built before the header is drawn, because whether the header
            // appears at all depends on what is in it.
            bool anyOffered = false;
            for (const auto& slot : HeadPart::DiscoveredSlots()) {
                auto& pane = g_slotPanes[slot.type];
                if (subjectKey.Valid() && pane.partsFor != subjectKey) {
                    pane.parts    = HeadPart::AvailableForSlot(slotSubject, slot.type);
                    pane.partsFor = subjectKey;
                }
                if (!pane.parts.empty()) {
                    anyOffered = true;
                }
            }
            if (anyOffered && FUCK::StickyHeader("$MFR_Sec_HeadExtras"_T)) {
                FUCK::PushID("headextras");
            for (const auto& slot : HeadPart::DiscoveredSlots()) {
                auto& pane = g_slotPanes[slot.type];
                if (pane.parts.empty()) {
                    continue;
                }
                FUCK::PushID(static_cast<int>(slot.type));

                // The part the outfit names, resolved fresh every frame: the list rebuilds whenever the subject's race
                // or sex changes, so anything remembered beside it goes stale silently
                const auto  staged = g_staged.CustomHeadPart(slot.type);
                const auto* worn   = ResolveStyleRefHeadPart(staged);
                const bool  active = g_selectedSlot && *g_selectedSlot == slot.type;

                std::string label = ICON_FA_FACE_SMILE;
                label += "  ";
                label += slot.label;
                if (worn) {
                    for (const auto& e : pane.parts) {
                        if (e.part == worn) {
                            label += "  -  ";
                            label += e.name;
                            break;
                        }
                    }
                }
                bool slotRowPicked = FUCK::Selectable(label.c_str(), active);
                const bool resetByMouse = FUCK::IsItemClicked(1);
                bool       resetByPad   = false;
                if (FUCK::IsItemHovered()) {
                    resetByPad = OS::ControllerSupport::kEnabled &&
                                 FUCK::IsKeyPressed(ImGuiKey_GamepadFaceUp, false);
                }
                if (resetByMouse || resetByPad) {
                    StyleRefKey none;
                    if (auto* const placeholder =
                            HeadPart::PlaceholderForSlot(slotSubject, slot.type);
                        placeholder && !StyleRef::Make(placeholder, none)) {
                        none = StyleRefKey{};  // no defining file: cannot be staged
                    }
                    const bool wearingNone = !none.Empty() && staged == none;
                    // Take it off, unless it is already off or there is no
                    // "off" to stage; either of those clears instead.
                    const StyleRefKey next = (wearingNone || none.Empty()) ? StyleRefKey{} : none;
                    if (!(next.Empty() && staged.Empty())) {
                        g_staged.SetCustomHeadPart(slot.type, next);
                        pane.hoverShown = nullptr;
                        Push();
                        EditorStyle::PlayUISound("UIMenuFocus");
                    }
                }
                // Its whole name over the advice, as the row cuts it short
                if (FUCK::IsItemHovered()) {
                    const std::string whole = label.substr(label.find("  ") + 2);
                    OS::ui::SetTooltipF("%s\n%s", whole.c_str(), "$MFR_HeadExtraRowTip"_T);
                }
                if (slotRowPicked) {
                    const bool wasActive = active;
                    ClearBrowseDimensions();
                    g_selectedSlot = wasActive ? std::nullopt
                                               : std::optional<HeadPart::Slot>(slot.type);
                    g_selectionEmpty = !g_selectedSlot.has_value();
                    // Gamepad gated like the four named head-part rows.
                    if (g_selectedSlot &&
                        FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad) {
                    }
                }
                FUCK::PopID();
            }
                FUCK::PopID();
            }
        }
        {
            struct RegionSection {
                SlotRegion  region;
                const char* key;
            };
            // Head first and Other last: the order is head to toe, and the
            // bucket that is not a body part belongs after the ones that are.
            constexpr RegionSection kSections[] = {
                { SlotRegion::kHead, "$MFR_Sec_SlotsHead" },
                { SlotRegion::kTorso, "$MFR_Sec_SlotsTorso" },
                { SlotRegion::kArms, "$MFR_Sec_SlotsArms" },
                { SlotRegion::kLegs, "$MFR_Sec_SlotsLegs" },
                { SlotRegion::kOther, "$MFR_Sec_SlotsOther" },
            };
            for (const auto& section : kSections) {
                const auto inSection = [&](const SlotRow& a_row) {
                    return a_row.region == section.region && a_row.bit != kBitShield &&
                           !goreHidden(a_row.bit) && worthListing(a_row.bit);
                };
                bool hasCommon = false;
                bool hasActive = false;
                bool hasAny    = false;
                for (const auto& row : kSlots) {
                    if (!inSection(row)) {
                        continue;
                    }
                    hasAny = true;
                    if (isRegular(row.bit)) {
                        hasCommon = true;
                    }
                    if (g_staged.EntryFor(row.bit).kind != SlotEntry::Kind::kPassthrough) {
                        hasActive = true;
                    }
                }
                if (!hasAny) {
                    continue;  // every row in it was hidden; draw no empty header
                }
                if (!FUCK::StickyHeader(FUCK::Translate(section.key), nullptr, -1,
                                            (hasCommon || hasActive)
                                                ? ImGuiTreeNodeFlags_DefaultOpen
                                                : 0)) {
                    continue;
                }
                for (const auto& row : kSlots) {
                    if (inSection(row) && isRegular(row.bit)) {
                        drawSlotRow(row);
                    }
                }
                for (const auto& row : kSlots) {
                    if (inSection(row) && !isRegular(row.bit)) {
                        drawSlotRow(row);
                    }
                }
            }
        }

        // As the armour sections, rows with nothing to pick aren't listed, and the header goes with the last of them
        // The shield only with one on, as the weapons only when equipped, or something set there
        const bool listShield = g_showEmpty || g_staged.EntryFor(kBitShield).kind != SlotEntry::Kind::kPassthrough ||
                                (worthListing(kBitShield) && ((g_wornMask >> kBitShield) & 1u) != 0);
        bool       anyWeapon  = listShield;
        for (std::size_t i = 0; i < kWeaponClassCount && !anyWeapon; ++i) {
            anyWeapon = weaponWorthListing(static_cast<WeaponClass>(i));
        }
        const bool foldShield = !listShield && worthListing(kBitShield);
        bool       anyFolded  = foldShield;
        for (std::size_t i = 0; i < kWeaponClassCount && !anyFolded; ++i) {
            anyFolded = weaponFolded(static_cast<WeaponClass>(i));
        }
        if ((anyWeapon || anyFolded) && FUCK::StickyHeader("$MFR_Sec_Weapons"_T, nullptr, -1,
                                                           ImGuiTreeNodeFlags_DefaultOpen)) {
            FUCK::PushID("weapons");
            for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
                if (weaponWorthListing(static_cast<WeaponClass>(i))) {
                    drawWeaponRow(static_cast<WeaponClass>(i));
                }
            }
            FUCK::PushID("shield");
            for (const auto& row : kSlots) {
                if (listShield && row.bit == kBitShield) {
                    drawSlotRow(row);
                    break;
                }
            }
            FUCK::PopID();

            FUCK::PopID();

            if (anyFolded) {
                FUCK::PushID("other_weapons");
                const std::string more = std::string(g_showMoreWeapons ? "$MFR_ShowLess"_T : "$MFR_ShowMore"_T) + "###more";
                const bool        open = FUCK::TreeNode(more.c_str());
                if (open != g_showMoreWeapons) {
                    g_showMoreWeapons = open;
                    EditorStyle::PlayUISound("UIMenuFocus");
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_ShowMoreWeaponsTip"_T);
                }
                if (open) {
                    for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
                        if (weaponFolded(static_cast<WeaponClass>(i))) {
                            drawWeaponRow(static_cast<WeaponClass>(i));
                        }
                    }
                    // Its own scope, as the shield's slot bit and the arrows' class are both 9
                    FUCK::PushID("shield");
                    for (const auto& row : kSlots) {
                        if (foldShield && row.bit == kBitShield) {
                            drawSlotRow(row);
                            break;
                        }
                    }
                    FUCK::PopID();
                    FUCK::TreePop();
                }
                FUCK::PopID();
            }
        }

        FUCK::Dummy(ImVec2(0.0f, 0.0f));
        FUCK::EndStickyList();
        // The whole list rather than one row, which is what the card is about:
        // ringing the first row alone would say the shape belongs to that slot.
        Tutorial::PublishAnchor(Tutorial::Anchor::kSlotRow, FUCK::GetItemRectMin(),
                                FUCK::GetItemRectMax());

        FUCK::SameLine();
        }  // end of the slot panel, skipped above in the dye station

        if (g_paneMode == PaneMode::kDye) {
            DrawDyePane(footerH);
        } else {
        FUCK::BeginChild("styles", ImVec2(0, -footerH), true,
                          ImGuiWindowFlags_NoScrollbar |
                              ImGuiWindowFlags_NoScrollWithMouse);
        if (OS::ScrollReset::Pending()) {
            FUCK::SetScrollHereY(0.0f);
        }

        // Target-switch fit gate: the browser reads item->fitsBody / fitReason, which the main-thread re-cache
        // (RefreshFitFor) rewrites on a target switch
        if (!g_fitReady.load(std::memory_order_acquire)) {
            FUCK::AlignTextToFramePadding();
            FUCK::TextDisabled("$MFR_SwitchingTo"_T, g_target.displayName.c_str());
        } else {
        if (g_paneMode == PaneMode::kStyles) {
            DrawStyleSearchBar();
        }
        if (!g_selectionEmpty) {
        (void)FUCK::Checkbox("$MFR_Favorites"_T, &g_favoritesOnly, false, false);
        if (FUCK::IsItemHovered()) {
            FUCK::SetTooltip("$MFR_FavoritesTip"_T);
        }
        if (!g_selectedWeapon && !g_selectedBody && !AnyHeadPartSelected()) {
            FUCK::SameLine();
            const char* kTypeLabels[] = { "$MFR_TypeAll"_T, "$MFR_TypeLight"_T, "$MFR_TypeHeavy"_T,
                                          "$MFR_TypeClothing"_T };
            int         typeCombo = g_armorType + 1;  // -1..2 -> 0..3
            FUCK::SetNextItemWidth(FilterComboWidth());
            if (FUCK::Combo("##armortype", &typeCombo, kTypeLabels, IM_ARRAYSIZE(kTypeLabels))) {
                g_armorType = typeCombo - 1;
            }
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_TypeTip"_T);
            }
        }

        if (g_selectedHair && !g_hairSources.empty()) {
            FUCK::SameLine();
            const auto labels      = BuildPluginFilterLabels(g_hairSources, FilterComboWidth());
            int        sourceCombo = g_hairSourceSel + 1;  // -1..n-1 -> 0..n
            FUCK::SetNextItemWidth(labels.width);
            if (FUCK::Combo("##hairsource", &sourceCombo, labels.ptrs.data(),
                            static_cast<int>(labels.ptrs.size()))) {
                g_hairSourceSel = sourceCombo - 1;
            }
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip(
                    PluginFilterTip("$MFR_HairSourceTip"_T, g_hairSources,
                                    g_hairSourceSel, labels)
                        .c_str());
            }
        }
        HeadPartPane* const filterPane =
            SelectedHeadPartKind()  ? HeadPartPaneFor(*SelectedHeadPartKind())
            : g_selectedSlot        ? &g_slotPanes[*g_selectedSlot]
                                    : nullptr;
        if (HeadPartPane* const panePtr = filterPane) {
            HeadPartPane& pane = *panePtr;
            if (!pane.sources.empty()) {
                FUCK::SameLine();
                const auto labels      = BuildPluginFilterLabels(pane.sources, FilterComboWidth());
                int        sourceCombo = pane.sourceSel + 1;  // -1..n-1 -> 0..n
                FUCK::SetNextItemWidth(labels.width);
                if (FUCK::Combo("##headpartsource", &sourceCombo, labels.ptrs.data(),
                                static_cast<int>(labels.ptrs.size()))) {
                    pane.sourceSel = sourceCombo - 1;
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip(
                        PluginFilterTip("$MFR_HairSourceTip"_T, pane.sources,
                                        pane.sourceSel, labels)
                            .c_str());
                }
            }
        }

        if (const auto selectedDim = SelectedHeadPartDim()) {
            const HeadPartDim& dim     = *selectedDim;
            auto* const        subject = CurrentTargetActor();
            // The two halves of "what is this character's usual", asked through
            // the dimension so the slot arm cannot be forgotten at one of them.
            const auto readDefault = [&]() -> StyleRefKey {
                if (!subject) {
                    return {};
                }
                return dim.kind ? DefaultLook::For(subject, DefaultLook::PartFor(*dim.kind))
                                : DefaultLook::ForSlot(subject, dim.slot);
            };
            const auto writeDefault = [&](const StyleRefKey& a_key) {
                if (dim.kind) {
                    DefaultLook::Set(subject, DefaultLook::PartFor(*dim.kind), a_key);
                } else {
                    DefaultLook::SetSlot(subject, dim.slot, a_key);
                }
            };
            const StyleRefKey staged  = dim.Staged();
            const auto        current = readDefault();
            const StyleRefKey effective = staged.Empty() ? current : staged;
            const bool  isDefault = !current.Empty() && current == effective;
            const bool  canSet    = subject && !staged.Empty();
            const LookBill bill      = OneLookBill();
            const bool     mustPay   = !isDefault && bill.charging;
            const bool     cantAfford = mustPay && !bill.affordable;

            FUCK::SameLine();
            const bool lookDefaultDisabled = (!isDefault && !canSet) || cantAfford;
            FUCK::BeginDisabled(lookDefaultDisabled);
            const auto lookDefaultBtn = OS::ui::Button(
                (isDefault ? ICON_FA_XMARK : ICON_FA_THUMBTACK),
                lookDefaultDisabled);
            FUCK::EndDisabled();
            if (lookDefaultBtn.clicked) {
                if (mustPay) {
                    TakePayment(bill.mode, bill.gold, bill.charge);
                }
                if (isDefault) {
                    writeDefault(StyleRefKey{});
                    if (dim.Staged().Empty() && dim.kind != HeadPart::Kind::kHair) {
                        if (!dim.kind) {
                            HeadPart::RestoreSlot(subject, dim.slot);
                        } else if (NpcHeadPartRoute(subject, *dim.kind)) {
                            NpcHair::Restore(subject, *dim.kind);
                        } else {
                            HeadPart::Restore(subject, *dim.kind);
                        }
                    }
                } else {
                    writeDefault(staged);
                    dim.Commit(StyleRefKey{});
                    Push();
                }
            }
            if (lookDefaultBtn.hovered) {
                // The name first, since the button has stopped saying it.
                std::string tip = isDefault ? "$MFR_ClearDefaultLook"_T
                                            : "$MFR_SetDefaultLook"_T;
                tip += "\n";
                tip += isDefault ? "$MFR_ClearDefaultLookTip"_T
                       : canSet  ? "$MFR_SetDefaultLookTip"_T
                                 : "$MFR_SetDefaultLookNoneTip"_T;
                if (mustPay) {
                    tip += "\n\n";
                    tip += DefaultLookPriceLine(bill, cantAfford);
                }
                FUCK::SetTooltip(tip.c_str());
            }
        }
#if defined(FR_BODY_STUDIO)
        if (g_selectedBody) {
            auto* const subject = CurrentTargetActor();
            if (subject) {
                const auto current      = OS::DefaultBody::For(subject);
                const bool hasCustom    = !g_staged.customBodyPresetId.empty();
                const bool hasInstalled = !g_staged.obodyPreset.empty();
                const bool outfitNames = hasCustom || hasInstalled;
                const bool isDefault =
                    outfitNames ? (hasCustom ? current.customId == g_staged.customBodyPresetId
                                             : (current.customId.empty() &&
                                                current.installed == g_staged.obodyPreset))
                                : !current.Empty();
                const bool canSet = outfitNames;
                const LookBill bill       = OneLookBill();
                const bool     mustPay    = !isDefault && bill.charging;
                const bool     cantAfford = mustPay && !bill.affordable;

                FUCK::SameLine();
                const bool bodyDefaultDisabled = (!isDefault && !canSet) || cantAfford;
                FUCK::BeginDisabled(bodyDefaultDisabled);
                const auto bodyDefaultBtn = OS::ui::Button(
                    (isDefault ? ICON_FA_XMARK : ICON_FA_THUMBTACK),
                    bodyDefaultDisabled);
                FUCK::EndDisabled();
                if (bodyDefaultBtn.clicked) {
                    if (mustPay) {
                        TakePayment(bill.mode, bill.gold, bill.charge);
                    }
                    if (isDefault) {
                        OS::DefaultBody::Clear(subject);
                    } else {
                        OS::DefaultBody::Set(subject,
                                             hasCustom ? "" : g_staged.obodyPreset,
                                             hasCustom ? g_staged.customBodyPresetId : "");
                        g_staged.obodyPreset.clear();
                        g_staged.customBodyPresetId.clear();
                    }
                    Push();
                }
                if (bodyDefaultBtn.hovered) {
                    // The name first, since the button has stopped saying it.
                    std::string tip = isDefault ? "$MFR_ClearDefaultLook"_T
                                                : "$MFR_SetDefaultLook"_T;
                    tip += "\n";
                    tip += isDefault ? "$MFR_ClearDefaultBodyTip"_T
                           : canSet  ? "$MFR_SetDefaultBodyTip"_T
                                     : "$MFR_SetDefaultBodyNoneTip"_T;
                    if (mustPay) {
                        tip += "\n\n";
                        tip += DefaultLookPriceLine(bill, cantAfford);
                    }
                    FUCK::SetTooltip(tip.c_str());
                }
            }
        }
#endif

        {
            const std::string randLabel = ICON_FA_DICE;
            const float        randW     = OS::ui::ButtonHeight();
            FUCK::SameLine();
            const float trailingFrameClearance = OS::ui::FramePadding().x;
            FUCK::SetCursorPosX(std::max(FUCK::GetCursorPos().x,
                                          (FUCK::GetCursorPos().x +
                                           FUCK::GetContentRegionAvail().x) -
                                              randW - trailingFrameClearance));
            FUCK::BeginDisabled(g_selectionEmpty);
            const auto randomBtn =
                OS::ui::Button(randLabel.c_str(), g_selectionEmpty);
            if (randomBtn.clicked) {
                static std::uint32_t s_rng = 0;
                if (s_rng == 0) {
                    s_rng = ::GetTickCount() | 1u;
                }
                s_rng = s_rng * 1664525u + 1013904223u;  // LCG - plenty for a dice roll
                if (g_selectedHair) {
                    auto* const subj = CurrentTargetActor();
                    std::vector<const HairStyle::Entry*> pool;
                    for (const auto& e : g_hairStyles) {
                        // A style the follower's mechanism has already declined
                        // can be shown greyed, but must never be rolled into.
                        if (subj && !subj->IsPlayerRef() && NpcHair::IsUnsupported(e.part)) {
                            continue;
                        }
                        if (g_favoritesOnly && !Favorites::IsFavorite(KeyOfHeadPart(e.part))) {
                            continue;
                        }
                        if (g_hairSourceSel >= 0 &&
                            g_hairSourceSel < static_cast<int>(g_hairSources.size()) &&
                            e.source !=
                                g_hairSources[static_cast<std::size_t>(g_hairSourceSel)]) {
                            continue;
                        }
                        pool.push_back(&e);
                    }
                    if (pool.empty()) {
                        g_footNote      = "$MFR_Random_None"_T;
                        g_footNoteUntil = FUCK::GetTime() + 4.0;
                        EditorStyle::PlayUISound("UIMenuCancel");
                    } else {
                        g_staged.hairStyle = KeyOfHeadPart(pool[s_rng % pool.size()]->part);
                        g_hairHoverKey     = StyleRefKey{};  // the roll ends any preview
                        Push();
                    }
                } else if (AnyHeadPartSelected() && !g_selectedHair) {
                    const auto    kind = *SelectedHeadPartKind();
                    HeadPartPane& pane = *HeadPartPaneFor(kind);
                    auto* const   subj = CurrentTargetActor();
                    std::vector<const HeadPart::Entry*> pool;
                    for (const auto& e : pane.parts) {
                        if (g_favoritesOnly && !Favorites::IsFavorite(KeyOfHeadPart(e.part))) {
                            continue;
                        }
                        if (pane.sourceSel >= 0 &&
                            pane.sourceSel < static_cast<int>(pane.sources.size()) &&
                            e.source !=
                                pane.sources[static_cast<std::size_t>(pane.sourceSel)]) {
                            continue;
                        }
                        pool.push_back(&e);
                    }
                    if (pool.empty() || !CanEditHeadPartKind(subj, kind)) {
                        g_footNote      = "$MFR_Random_None"_T;
                        g_footNoteUntil = FUCK::GetTime() + 4.0;
                        EditorStyle::PlayUISound("UIMenuCancel");
                    } else {
                        StagedHeadPartKey(kind) =
                            KeyOfHeadPart(pool[s_rng % pool.size()]->part);
                        pane.hoverShown = nullptr;  // the roll ends any preview
                        Push();
                    }
                } else if (g_selectedBody) {
                    struct BodyPick {
                        std::string name;
                        std::string customId;
                    };
                    std::vector<BodyPick> pool;
                    for (const auto& b : g_bodyPresets) {
                        if (g_favoritesOnly &&
                            !Favorites::IsFavoriteLine(Favorites::BodyKey(b))) {
                            continue;
                        }
                        pool.push_back({ b, {} });
                    }
#if defined(FR_BODY_STUDIO)
                    for (const auto& b : BodyPresetStore::GetSingleton().Snapshot()) {
                        if (!BodySexCompatible(
                                b.sex, g_target.sexIdx == RE::SEXES::kFemale)) {
                            continue;
                        }
                        const auto favoriteKey = "custom/" + b.id;
                        if (g_favoritesOnly && !Favorites::IsFavoriteLine(
                                Favorites::BodyKey(favoriteKey))) {
                            continue;
                        }
                        pool.push_back({ b.name, b.id });
                    }
#endif
                    if (pool.empty()) {
                        g_footNote      = "$MFR_Random_None"_T;
                        g_footNoteUntil = FUCK::GetTime() + 4.0;
                        EditorStyle::PlayUISound("UIMenuCancel");
                    } else {
                        const auto& pick = pool[s_rng % pool.size()];
                        g_staged.obodyPreset = pick.customId.empty() ? pick.name : std::string{};
#if defined(FR_BODY_STUDIO)
                        g_staged.customBodyPresetId = pick.customId;
#endif
                        g_bodyHoverName.clear();
                        g_bodyHoverPending.clear();
                        Push();
                    }
                } else {
                const auto all = StyleCatalog::GetSingleton().Query(
                    g_selectedBit, "", browseCollectedOnly, g_armorType,
                    g_favoritesOnly, g_selectedWeapon);
                std::vector<const StyleItem*> ok;
                for (const auto* s : all) {
                    if (s->fitsBody && s->fitReason != FitReason::kCrashed) {
                        ok.push_back(s);
                    }
                }
                if (!ok.empty()) {
                    CrashGuard::ClearPreviewing();
                    const auto& picked = *ok[s_rng % ok.size()];
                    std::uint32_t cleared = 0;
                    if (g_selectedWeapon) {
                        g_staged.SetWeaponStyleForSelection(
                            *g_selectedWeapon, picked.key, g_selectedWeaponHand);
                    } else {
                        const auto coverage = StyleClaimCoverageOf(StyleRef::Resolve(picked.key), g_selectedBit);
                        cleared             = AssignStyleWithCoverage(
                            g_staged, g_selectedBit, picked.key, coverage, g_stagedClaimCoverage);
                    }
                    Push();
                    NoteClearedCoveredSlots(cleared);
                } else {
                    g_footNote      = "$MFR_NoFitting"_T;
                    g_footNoteUntil = FUCK::GetTime() + 4.0;
                    EditorStyle::PlayUISound("UIMenuCancel");
                }
                }  // armour / weapon roll
            }
            FUCK::EndDisabled();
            if (randomBtn.hovered) {
                FUCK::SetTooltip("$MFR_RandomTip"_T);
            }
        }
        FUCK::Separator();
        }  // !g_selectionEmpty - the filter row above

        if (g_selectedWeapon && SupportsHandOverrides(*g_selectedWeapon)) {
            DrawEnumStepperRow("$MFR_WeaponHand"_T, &g_selectedWeaponHand, kHandKeys,
                               kBlank3, "$MFR_WeaponHandTip"_T, false);
            FUCK::Separator();
        }

        auto results = g_selectedHair
                           ? std::vector<const StyleItem*>{}
                           : StyleCatalog::GetSingleton().Query(
                                 g_selectedBit, g_search, browseCollectedOnly, g_armorType,
                                 g_favoritesOnly, g_selectedWeapon);
        if (Settings::GetSingleton().browserHideUnfit) {  // hide body-unfit (red) rows; crashers stay (blocked on click).
                             // A no-op for weapons: they are always kFits, with
                             // no armature to fail.
            std::erase_if(results, [](const StyleItem* s) { return !s->fitsBody; });
        }
        if (!TargetIsPlayer() && !g_target.framed && g_selectedWeapon &&
            !PlayerMannequinHasWeaponClass(*g_selectedWeapon)) {
            FUCK::TextColored(kUnfitText, "$MFR_MannequinNeedsWeapon"_T,
                              FUCK::Translate(ClassLabelKey(*g_selectedWeapon)));
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_MannequinNeedsWeaponTip"_T);
            }
        }
        const auto classLabel = [](const StyleItem* a_item) -> const char* {
            if (a_item->IsWeapon()) {
                return FUCK::Translate(ClassLabelKey(*a_item->weaponClass));
            }
            switch (a_item->armorType) {
                case 0:  return "$MFR_TypeLight"_T;
                case 1:  return "$MFR_TypeHeavy"_T;
                default: return "$MFR_TypeClothing"_T;
            }
        };

        // Hover-preview: the row hovered this frame (skipping crashers) drives a transient preview once the mouse rests
        // on it (resolved after the table)
        StyleRefKey frameHoverKey;
        bool        frameAnyHover = false;

        const StyleItem* frameMarkItem = nullptr;
        StyleRefKey      frameMarkKey;

        const auto commitStylePick = [&](const StyleItem* a_item) {
            AcknowledgeLook(*a_item);
            if (a_item->fitReason == FitReason::kCrashed) {
                // This style has crashed the skinning pass, so block the
                // re-preview (delete crashed_styles.txt to re-enable).
                RE::SendHUDMessage::ShowHUDMessage("$MFR_StyleCrashedBlocked"_T);
                EditorStyle::PlayUISound("UIMenuCancel");
                return;
            }
            // Blame this style if the rebuild it triggers crashes the engine's skinning (CrashGuard marks it pending
            // around the kick; a survived crash flags it next launch)
            CrashGuard::SetPreviewing(a_item->key);
            std::uint32_t cleared = 0;
            if (g_selectedWeapon) {
                g_staged.SetWeaponStyleForSelection(*g_selectedWeapon, a_item->key,
                                                    g_selectedWeaponHand);
            } else {
                const auto coverage = StyleClaimCoverageOf(StyleRef::Resolve(a_item->key), g_selectedBit);
                cleared = AssignStyleWithCoverage(g_staged, g_selectedBit, a_item->key,
                                                  coverage, g_stagedClaimCoverage);
            }
            Push();
            NoteClearedCoveredSlots(cleared);
            g_hoverKey     = StyleRefKey{};
            g_hoverPending = StyleRefKey{};
            spdlog::debug("EditorUI: staged style '{}' ({}) fit={}.", a_item->name,
                          a_item->source, a_item->fitsBody);
        };

        const auto isStagedPick = [&](const StyleItem* a_item) {
            return g_selectedWeapon
                       ? g_staged.ResolvedWeaponEntryFor(*g_selectedWeapon,
                                                         g_selectedWeaponHand).style ==
                             a_item->key
                       : g_staged.EntryFor(g_selectedBit).style == a_item->key;
        };

        const auto drawStyleCard = [&](const StyleItem* a_item, float a_side,
                                       bool a_selected, std::uint32_t a_orderHint) {
            PreviewCardDesc d;
            d.pushId  = a_item->form->GetFormID();
            d.side    = a_side;
            d.name    = &a_item->name;
            d.nameCol = a_item->fitsBody ? OS::ui::Col(ImGuiCol_Text)
                                         : OS::ui::Col(kUnfitText);
            PreviewGrid::SceneIdentity id;
            if (a_item->HasPreviewScene()) {
                id.plugin      = a_item->key.modName;
                id.localFormId = a_item->key.localFormID;
                id.editorId    = a_item->edid;
                id.modelPaths  = a_item->modelPaths;
                id.swaps       = a_item->swaps;  // variant colours
                id.slotMask    = a_item->slotMask;
                if (a_item->weaponClass) {
                    id.weaponClass = static_cast<std::int8_t>(*a_item->weaponClass);
                }
                d.scene        = &id;
            }
            d.orderHint = a_orderHint;
            d.selected  = a_selected;

            d.showStar  = true;
            d.favourite = Favorites::IsFavorite(a_item->key);
            const bool lookIsNew =
                Settings::GetSingleton().collectionOnly && LookIsNew(*a_item);
            d.isNew = lookIsNew;

            const auto r = DrawPreviewCard(d);
            if (r.hovered && lookIsNew) {
                frameMarkItem = a_item;
                frameMarkKey  = a_item->key;
            }
            if (r.favouriteAsked) {
                Favorites::Toggle(a_item->key);
                return;
            }
            if (r.hovered && a_item->fitReason != FitReason::kCrashed) {
                frameHoverKey = a_item->key;  // inherits the 0.18s hover preview
                frameAnyHover = true;
            }
            if (r.hovered) {
                // The name above the plugin, as the card's caption may be cut short
                std::string tip = a_item->name;
                tip += "\n";
                tip += PluginName(a_item->source);
                if (lookIsNew) {
                    tip += "\n";
                    tip += "$MFR_NewFound"_T;
                }
                OS::ui::SetTooltipF("%s", tip.c_str());
            }
            if (r.clicked) {
                commitStylePick(a_item);
            }
        };

        const auto drawStyleGrid = [&](const std::vector<const StyleItem*>& a_results) {
            const float side =
                OS::ui::FontSize() * Settings::GetSingleton().previewCardScale;
            DrawCardGrid(
                a_results.size(), side,
                [&](std::size_t a_i, float a_side) {
                    const auto* item = a_results[a_i];
                    drawStyleCard(item, a_side, isStagedPick(item),
                                  static_cast<std::uint32_t>(a_i));
                });
        };

        enum Col : ImGuiID { kColName = 0, kColClass = 1, kColSource = 2 };
        const int  nCols       = 1 + (Settings::GetSingleton().browserShowClass ? 1 : 0) + (Settings::GetSingleton().browserShowPlugin ? 1 : 0);
        const auto kTableFlags = FUCK::TableFlags::kSortable | FUCK::TableFlags::kRowBg |
                                 FUCK::TableFlags::kBordersInnerH |
                                 FUCK::TableFlags::kSizingStretchProp;
        if (g_selectedBody) {
            DrawBodyFixedControls();
        } else if (g_selectedHair) {
            DrawHairFixedControls();
        }

        FUCK::BeginChild("styles_list", ImVec2(0, 0), false);
        if (OS::ScrollReset::Pending()) {
            FUCK::SetScrollHereY(0.0f);
        }
        if (g_stylesSort.col != kColName || !g_stylesSort.asc) {
            const bool asc = g_stylesSort.asc;
            const auto col = g_stylesSort.col;
            std::ranges::sort(results, [&](const StyleItem* a, const StyleItem* b) {
                if (a->isRecent != b->isRecent) {
                    return a->isRecent;  // new-mod styles pin to the top
                }
                int cmp = 0;
                if (col == kColClass) {
                    cmp = static_cast<int>(a->armorType) - static_cast<int>(b->armorType);
                } else if (col == kColSource) {
                    cmp = a->source.compare(b->source);
                }
                if (cmp == 0) {
                    cmp = a->name.compare(b->name);  // Name is the tiebreak everywhere
                }
                return asc ? cmp < 0 : cmp > 0;
            });
        }

        if (g_selectionEmpty) {
            DrawNoSelectionHint();
        } else if (g_selectedHair) {
            DrawHairTable();
        } else if (g_selectedEyes) {
            DrawHeadPartTable(DimForKind(HeadPart::Kind::kEyes));
        } else if (g_selectedBrows) {
            DrawHeadPartTable(DimForKind(HeadPart::Kind::kBrows));
        } else if (g_selectedFacial) {
            DrawHeadPartTable(DimForKind(HeadPart::Kind::kFacialHair));
        } else if (g_selectedSlot) {
            DrawHeadPartTable(DimForSlot(*g_selectedSlot));
        } else if (g_selectedBody) {
            DrawBodyTable();
        } else if (Settings::GetSingleton().previewGrid) {
            drawStyleGrid(results);
        } else if (FUCK::BeginTable("styles_tbl", nCols, kTableFlags, ImVec2(0.0f, 0.0f))) {
            FUCK::TableSetupColumn("$MFR_Name"_T,
                                    FUCK::TableColumnFlags::kWidthStretch |
                                        FUCK::TableColumnFlags::kDefaultSort |
                                        FUCK::TableColumnFlags::kNoHide,
                                    0.56f, kColName);
            if (Settings::GetSingleton().browserShowClass) {
                FUCK::TableSetupColumn("$MFR_ColClass"_T, FUCK::TableColumnFlags::kWidthStretch, 0.16f,
                                        kColClass);
            }
            if (Settings::GetSingleton().browserShowPlugin) {
                FUCK::TableSetupColumn("$MFR_ColPlugin"_T, FUCK::TableColumnFlags::kWidthStretch, 0.28f,
                                        kColSource);
            }
            FUCK::TableNextRow(kHeaderRow);
            SortHeaderCell("$MFR_Name"_T, kColName, g_stylesSort);
            if (Settings::GetSingleton().browserShowClass) {
                SortHeaderCell("$MFR_ColClass"_T, kColClass, g_stylesSort);
            }
            if (Settings::GetSingleton().browserShowPlugin) {
                SortHeaderCell("$MFR_ColPlugin"_T, kColSource, g_stylesSort);
            }

            for (const auto* item : results) {
                const bool selected = isStagedPick(item);
                const bool unfit    = !item->fitsBody;
                FUCK::PushID(static_cast<int>(item->form->GetFormID()));
                FUCK::TableNextRow();
                FUCK::TableNextColumn();  // Name column (first)

                FUCK::PushItemFlag(FUCK::ItemFlags::kNoNav, true);
                bool clicked = FUCK::Selectable("##row", selected,
                                                ImGuiSelectableFlags_SpanAllColumns);
                FUCK::PopItemFlag();
                const bool   hovered = FUCK::IsItemHovered();
                // Controller: Y on the row under the cursor toggles its favourite
                if (hovered && OS::ControllerSupport::kEnabled &&
                    FUCK::IsKeyPressed(ImGuiKey_GamepadFaceUp, false)) {
                    Favorites::Toggle(item->key);
                    EditorStyle::PlayUISound("UIMenuFocus");
                }
                const ImVec2 rmin    = FUCK::GetItemRectMin();
                const ImVec2 rmax    = FUCK::GetItemRectMax();
                if (hovered && item->fitReason != FitReason::kCrashed) {
                    frameHoverKey = item->key;  // crashers are never hover-previewed
                    frameAnyHover = true;
                }

                // Favorite star: a hit-zone at the left of the Name cell. Gold
                // when starred, grey otherwise, brightening on hover.
                const float starW    = OS::ui::FontSize() + OS::ui::ItemSpacing().x;
                const bool  fav      = Favorites::IsFavorite(item->key);
                const ImVec2 mp       = FUCK::GetMousePos();
                const bool   overStar = hovered && mp.x >= rmin.x && mp.x < rmin.x + starW &&
                                        mp.y >= rmin.y && mp.y < rmax.y;
                if (clicked && overStar) {  // the click was on the star: toggle, don't apply
                    Favorites::Toggle(item->key);
                    clicked = false;
                }
                if (overStar) {
                    FUCK::SetTooltip(fav ? "$MFR_Unfavorite"_T : "$MFR_Favorite"_T);
                }
                {
                    const std::string star = ICON_FA_STAR;
                    const ImVec2      ssz  = FUCK::CalcTextSize(star.c_str());
                    const float       sx   = rmin.x + (starW - ssz.x) * 0.5f;
                    const float       sy   = rmin.y + (rmax.y - rmin.y - OS::ui::FontSize()) * 0.5f;
                    const ImU32       scol =
                        fav ? OS::ui::Col(kGold)  // gold/yellow when favorited
                            : OS::ui::Col(overStar ? ImGuiCol_Text : ImGuiCol_TextDisabled);
                    OS::ui::TextAt(ImVec2(sx, sy), scol, star.c_str(), star.c_str() + star.size(), false);
                }
                {
                    float       x  = rmin.x + starW;  // the name begins past the star
                    const float y  = rmin.y + (rmax.y - rmin.y - OS::ui::FontSize()) * 0.5f;
                    const auto  drawSeg = [&](std::string_view a_seg, ImU32 a_col) {
                        if (!a_seg.empty()) {
                            OS::ui::TextAt(ImVec2(x, y), a_col, a_seg.data(),
                                           a_seg.data() + a_seg.size(), false);
                            x += FUCK::CalcTextSize(a_seg.data(), a_seg.data() + a_seg.size()).x;
                        }
                    };
                    const auto colText = unfit ? OS::ui::Col(kUnfitText)
                                               : OS::ui::Col(ImGuiCol_Text);
                    x = TextWithSearchMatch(ImVec2(x, y), item->name,
                                            searching ? std::string_view{ g_search }
                                                      : std::string_view{},
                                            colText);
                    const bool rowIsNew =
                        Settings::GetSingleton().collectionOnly && LookIsNew(*item);
                    if (rowIsNew) {
                        drawSeg("$MFR_NewFound"_T, OS::ui::Col(kGold));
                    }
                    if (rowIsNew && hovered) {
                        frameMarkItem = item;
                        frameMarkKey  = item->key;
                    }
                }

                const ImVec4 dimCol = unfit ? kUnfitText
                                            : FUCK::GetStyleColorVec4(ImGuiCol_TextDisabled);
                if (Settings::GetSingleton().browserShowClass && FUCK::TableNextColumn()) {
                    FUCK::TextColored(dimCol, "%s", classLabel(item));
                }
                if (Settings::GetSingleton().browserShowPlugin && FUCK::TableNextColumn()) {
                    FUCK::TextColored(dimCol, "%s", item->source.c_str());
                }

                if (clicked) {  // star clicks were already suppressed above
                    commitStylePick(item);
                }
                if (hovered && !overStar) {  // the star shows its own tooltip
                    if (unfit) {
                        OS::ui::SetTooltipF("$MFR_MayNotFit"_T, PluginName(item->source).c_str(),
                                          StyleCatalog::FitReasonText(item->fitReason).c_str());
                    } else {
                        OS::ui::SetTooltipF("%s\n%s", item->name.c_str(), PluginName(item->source).c_str());
                    }
                }
                FUCK::PopID();
            }
            FUCK::EndTable();
        }
        FUCK::EndChild();  // styles_list - the only scroller in this pane

        const bool styleHoverOn = HoverPreviewOn();
        if (!styleHoverOn) {
            g_hoverPending = StyleRefKey{};
            if (!g_hoverKey.Empty()) {
                CrashGuard::ClearPreviewing();
                session.UpdateStaging(g_staged);
                g_hoverKey = StyleRefKey{};
            }
        } else if (!AnyHeadPartSelected()) {
            const double now = FUCK::GetTime();
            const auto&  cur = g_selectedWeapon ? g_staged.ResolvedWeaponEntryFor(
                                                      *g_selectedWeapon,
                                                      g_selectedWeaponHand)
                                                 : g_staged.EntryFor(g_selectedBit);
            const bool   alreadyChosen =
                cur.kind == SlotEntry::Kind::kStyle && cur.style == frameHoverKey;
            if (frameAnyHover && !alreadyChosen) {
                if (!(frameHoverKey == g_hoverKey)) {
                    if (!(frameHoverKey == g_hoverPending)) {
                        g_hoverPending      = frameHoverKey;
                        g_hoverPendingSince = now;
                    } else if (now - g_hoverPendingSince >= 0.18) {
                        Outfit tmp = g_staged;  // preview, buffer kept
                        if (g_selectedWeapon) {
                            tmp.SetWeaponStyleForSelection(
                                *g_selectedWeapon, frameHoverKey,
                                g_selectedWeaponHand);
                        } else {
                            const auto coverage =
                                StyleClaimCoverageOf(StyleRef::Resolve(frameHoverKey), g_selectedBit);
                            (void)AssignStyleWithCoverage(tmp, g_selectedBit, frameHoverKey,
                                                          coverage, g_stagedClaimCoverage);
                        }
                        CrashGuard::SetPreviewing(frameHoverKey);
                        session.UpdateStaging(tmp);
                        g_hoverKey = frameHoverKey;
                    }
                }
            } else {
                g_hoverPending = StyleRefKey{};
                if (!g_hoverKey.Empty()) {  // left the rows - restore the real edit buffer
                    CrashGuard::ClearPreviewing();
                    session.UpdateStaging(g_staged);
                    g_hoverKey = StyleRefKey{};
                }
            }
        }

        if (g_lookMarkDwell.Rested(frameMarkItem != nullptr, frameMarkKey,
                                   FUCK::GetTime()) &&
            frameMarkItem) {
            AcknowledgeLook(*frameMarkItem);
            spdlog::debug("StyleHover: '{}' acknowledged on hover ({}).",
                          frameMarkItem->name,
                          Settings::GetSingleton().previewGrid ? "cards" : "table");
            if (LookIsNew(*frameMarkItem)) {
                spdlog::warn("StyleHover: '{}' stayed new after its own dwell. Its "
                             "gold mark will not clear.",
                             frameMarkItem->name);
            }
        }
        }  // end g_fitReady gate: browser body only drawn once fit is current
        FUCK::EndChild();
        }  // end the dye-pane alternative to the style browser
        FUCK::EndDisabled();  // end the current target's read-only wrap

        UpdateWeaponBodyPreview();

        if (!readOnly) {
            switch (OS::ui::UndoRedo::Poll()) {
                case OS::ui::UndoRedo::Action::kNone:
                    break;
                case OS::ui::UndoRedo::Action::kUndo:
                    if (g_history.CanUndo()) {
                        ApplyHistory(session, g_history.Undo());
                    }
                    break;
                case OS::ui::UndoRedo::Action::kRedo:
                    if (g_history.CanRedo()) {
                        ApplyHistory(session, g_history.Redo());
                    }
                    break;
            }
        }

        {
            const int count = static_cast<int>(snap.Count());
            if (count > 0 && !away && !FUCK::IsAnyItemActive()) {
                const bool next = FUCK::IsKeyPressed(ImGuiKey_GamepadR1, false);
                const bool prev = FUCK::IsKeyPressed(ImGuiKey_GamepadL1, false);
                if (next || prev) {
                    const int newIdx =
                        OutfitTabs::Cycle(actualGear ? -1 : snap.ActiveIndex(), count, next);
                    if (newIdx < 0) {
                        SelectEquippedGear(session);
                        actualGear = true;
                        EditorStyle::PlayUISound("UIMenuFocus");
                        PinManualPick("");
                    } else {
                        WithCurrentLibrary(session, [&](OutfitLibrary& lib) {
                            lib.Activate(static_cast<std::size_t>(newIdx));
                        });
                        if (const auto* o = snap.At(static_cast<std::size_t>(newIdx))) {
                            g_staged = *o;
                        }
                        BeginStagingCurrent(session, g_staged);
                        actualGear    = false;
                        g_dirty       = false;
                        g_history.Reset(g_staged);
                        RefreshStagedClaims();
                        g_forceSelect = newIdx;  // the tab bar follows next frame
                        EditorStyle::PlayUISound("UIMenuFocus");
                        PinManualPick(g_staged.name);
                    }
                }
            }
        }

        // ---- footer ---------------------------------------------------------
        footer.Pin();
        FUCK::Separator();
        std::uint32_t changed     = 0;
        // What the slot term actually bills. Apart from `changed` because a
        // removal must stay a change without staying a charge.
        std::uint32_t billableSlots = 0;
        std::uint32_t dyeChannels = 0;
        std::uint32_t looks       = 0;
        bool          bodyEdited  = false;
        bool          appearanceEdited = false;  // hair mode, tint, style, eyes, brows
        bool          dyeEdited   = false;
        std::vector<DyeHistoryEntry> pickedColours;
        {
            static const Outfit kEmpty;
            const auto*         committed = snap.Active();
            const auto&         base      = committed ? *committed : kEmpty;
            changed                       = ChangedSlotCount(base, g_staged);
            billableSlots                 = BillableSlotCount(base, g_staged);
            dyeChannels                   = ChangedDyeChannelCount(base, g_staged);
            pickedColours = ChangedHandPickedColours(base, g_staged, g_paletteCache);
            bodyEdited                    = BodyDiffers(base, g_staged);
            appearanceEdited = HairDiffers(base, g_staged) ||
                               HairTintDiffers(base, g_staged) ||
                               HairStyleDiffers(base, g_staged) ||
                               HeadPartsDiffer(base, g_staged) ||
                               EyeTintDiffers(base, g_staged);
            dyeEdited = DyeDiffers(base, g_staged);
            looks = ChangedLookCount(base, g_staged);
        }
        g_dirty = EditorGate::StillDirty(g_dirty, changed, bodyEdited, appearanceEdited, dyeEdited);

        const auto&   cfg       = Settings::GetSingleton();
        const auto    mode      = cfg.costMode;
        std::uint32_t costPer     = 0;
        std::uint32_t costPerDye  = 0;
        std::uint32_t costPerLook = 0;
        switch (mode) {
            case OS::CostMode::kFree:
                costPer     = 0;
                costPerDye  = 0;
                costPerLook = 0;
                break;
            case OS::CostMode::kGold:
                costPer     = cfg.goldPerSlot;
                costPerDye  = cfg.goldPerDye;
                costPerLook = cfg.goldPerLook;
                break;
            case OS::CostMode::kCharge:
                costPer     = cfg.chargePerSlot;
                costPerDye  = cfg.chargePerDye;
                costPerLook = cfg.chargePerLook;
                break;
        }
        const bool charging = costPer > 0 || costPerDye > 0 || costPerLook > 0;
        const std::uint64_t cost =
            PendingCost(g_dirty, charging, billableSlots, costPer, dyeChannels,
                        costPerDye, looks, costPerLook);
        // u64 on both sides, so a bill too big for a purse is refused rather
        // than narrowed into one that fits.
        const std::uint64_t purse =
            mode == OS::CostMode::kCharge ? g_charge : g_gold;
        const bool          cantAfford = charging && cost > purse;

        g_closeWouldLose.store(g_dirty && charging, std::memory_order_relaxed);
        g_closeUnaffordable.store(cantAfford, std::memory_order_relaxed);
        PublishLooksMenuAffordability(false);

        const bool autoApplying = !charging;

        const auto commitStaged = [&] {
            if (TargetIsPlayer()) {
                EnsureActiveOutfit(session);
                session.CommitStaging();
                session.BeginStaging(g_staged);  // keep editing the same outfit
            } else {
                EnsureActiveOutfitNpc();
                const int idx = g_targetLibrary.ActiveIndex();
                if (idx >= 0) {
                    if (auto* o = g_targetLibrary.At(static_cast<std::size_t>(idx))) {
                        *o = g_staged;
                    }
                }
                if (g_target.npc) {
                    session.UpsertNpcLibrary(*g_target.npc, g_targetLibrary);
                }
                session.RequestRefreshActor(g_target.handle);
                BeginStagingCurrent(session, g_staged);  // keep editing
            }
            if (g_dirty && dyeChannels > 0) {
                if (auto* task = SKSE::GetTaskInterface()) {
                    const std::uint32_t painted = dyeChannels;
                    // Captured by value: pickedColours is this frame's
                    // vector and is gone by the time the task drains.
                    const auto picked = pickedColours;
                    task->AddTask([painted, picked] {
                        DyeUnlocks::With([painted](DyeUnlockSet& a_set) {
                            a_set.BumpDeed(kDeedChannelsDyed, painted);
                        });
                        DyeTick::Poke("the channels you just dyed");
                        if (!picked.empty()) {
                            DyeHistory::With([&picked](DyeHistoryList& a_list) {
                                for (const auto& e : picked) {
                                    a_list.Add(e.r, e.g, e.b);
                                }
                            });
                            g_historyDirty.store(true, std::memory_order_release);
                        }
                    });
                }
            }
            g_dirty   = false;
            g_savedAt = FUCK::GetTime();
        };

        if (EditorGate::ShouldAutoApply(g_dirty, charging, cost, readOnly,
                                        FUCK::IsAnyItemActive())) {
            commitStaged();
        }

        const bool undoDisabled = !g_history.CanUndo() || readOnly;
        DrawHideOutfitButtonImpl();
        FUCK::SameLine();
        FUCK::BeginDisabled(undoDisabled);
        const auto undoBtn =
            OS::ui::Button(ICON_FA_ARROW_ROTATE_LEFT, undoDisabled);
        FUCK::EndDisabled();
        if (undoBtn.clicked) {
            ApplyHistory(session, g_history.Undo());
        }
        if (undoBtn.hovered) {
            FUCK::SetTooltip("$MFR_UndoTip"_T);
        }
        FUCK::SameLine();
        const bool redoDisabled = !g_history.CanRedo() || readOnly;
        FUCK::BeginDisabled(redoDisabled);
        const auto redoBtn =
            OS::ui::Button(ICON_FA_ARROW_ROTATE_RIGHT, redoDisabled);
        FUCK::EndDisabled();
        if (redoBtn.clicked) {
            ApplyHistory(session, g_history.Redo());
        }
        if (redoBtn.hovered) {
            FUCK::SetTooltip("$MFR_RedoTip"_T);
        }
        FUCK::SameLine();

        if (away) {
            const auto removeAssignBtn = OS::ui::Button(
                "$MFR_RemoveAssignment"_T, false);
            if (removeAssignBtn.clicked) {
                if (g_target.npc) {
                    session.RemoveNpcAssignment(*g_target.npc);
                }
                SwitchTarget(session, 0);  // drop back to the player
            }
            if (removeAssignBtn.hovered) {
                FUCK::SetTooltip("$MFR_RemoveAssignmentTip"_T);
            }
        } else if (actualGear || autoApplying) {
            // Base gear can't be edited and auto-apply saves as it goes, so no Apply. The row keeps its height
            FUCK::Dummy(ImVec2(0.0f, FUCK::GetFrameHeight()));
        } else {
            const bool applyDisabled = !g_dirty || cantAfford;
            FUCK::BeginDisabled(applyDisabled);
            const auto applyBtn = OS::ui::Button("$MFR_Apply"_T, applyDisabled);
            const bool applyPressed = applyBtn.clicked;
            Tutorial::PublishAnchor(Tutorial::Anchor::kApply, applyBtn.min, applyBtn.max);
            if (applyPressed) {
                commitStaged();
                if (cost > 0) {
                    TakePayment(mode, cost,
                                SeamstoneCharge::CostFor({ costPer, costPerDye, costPerLook },
                                                         billableSlots, dyeChannels, looks));
                }
            }
            FUCK::EndDisabled();
        }

        if (g_dirty && cost > 0) {
            const bool payingCharge = mode == OS::CostMode::kCharge;
            FUCK::SameLine();
            FUCK::AlignTextToFramePadding();
            // Same slot, same shape, different currency: a bolt and violet for
            // the stone, coins and gold for gold.
            FUCK::TextColored(
                payingCharge ? kChargeCol : kGold, "%s %llu",
                (payingCharge ? ICON_FA_BOLT : ICON_FA_COINS),
                static_cast<unsigned long long>(cost));
            if (FUCK::IsItemHovered()) {
                std::string breakdown;
                const auto  addTerm = [&](std::uint32_t a_count, std::uint32_t a_rate,
                                          const char* a_one, const char* a_many) {
                    if (a_count == 0 || a_rate == 0) {
                        return;  // priced at nothing, so it is not on the bill
                    }
                    if (!breakdown.empty()) {
                        breakdown += ", ";
                    }
                    breakdown += OS::ui::FormatF(a_count == 1 ? a_one : a_many, a_count, a_rate);
                };
                // The BILLABLE count, or the itemisation stops adding up to the
                // total the moment a removal is in the edit.
                addTerm(billableSlots, costPer, "$MFR_CostTermSlot"_T, "$MFR_CostTermSlots"_T);
                addTerm(dyeChannels, costPerDye, "$MFR_CostTermDye"_T, "$MFR_CostTermDyes"_T);
                addTerm(looks, costPerLook, "$MFR_CostTermLook"_T, "$MFR_CostTermLooks"_T);
                const bool slotsOnly = (dyeChannels == 0 || costPerDye == 0) &&
                                       (looks == 0 || costPerLook == 0);
                if (payingCharge) {
                    OS::ui::SetTooltipF("$MFR_CostChargeTip"_T, static_cast<unsigned long long>(cost),
                                        breakdown.c_str());
                } else if (!slotsOnly) {
                    OS::ui::SetTooltipF("$MFR_CostGoldTip"_T, static_cast<unsigned long long>(cost),
                                        breakdown.c_str());
                } else {
                    OS::ui::SetTooltipF("$MFR_CostTip"_T,
                                        static_cast<unsigned long long>(cost),
                                        billableSlots, billableSlots == 1 ? "" : "s");
                }
            }
        }
        if (mode == OS::CostMode::kCharge) {
            const auto  capacity = cfg.seamstoneCapacity;
            const float h        = FUCK::GetFrameHeight();
            const float w        = h * 4.0f;
            FUCK::SameLine();
            FUCK::InvisibleButton("##seamstone_meter", ImVec2(w, h));
            const ImVec2 mn = FUCK::GetItemRectMin();
            const ImVec2 mx = FUCK::GetItemRectMax();
            const bool   barHovered = FUCK::IsItemHovered();
            const float  r          = OS::ui::FrameRounding();

            // Track first, then the fill over it, then the pending bite out of
            // the fill. Three rects, back to front.
            OS::ui::RectFilled(mn, mx, OS::ui::Col(ImGuiCol_FrameBg), r);

            const float held = SeamstoneCharge::Fraction(
                static_cast<std::uint32_t>(std::min<std::uint64_t>(g_charge, UINT32_MAX)),
                capacity);
            const float fillW = (mx.x - mn.x) * held;
            if (fillW > 0.0f) {
                OS::ui::RectFilled(mn, ImVec2(mn.x + fillW, mx.y),
                                   OS::ui::Col(cantAfford ? kUnfitText : kChargeCol), r);
            }
            if (cost > 0 && !cantAfford) {
                const float spend = SeamstoneCharge::Fraction(
                    static_cast<std::uint32_t>(std::min<std::uint64_t>(cost, UINT32_MAX)),
                    capacity);
                const float bite = std::min(fillW, (mx.x - mn.x) * spend);
                if (bite > 0.0f) {
                    OS::ui::RectFilled(ImVec2(mn.x + fillW - bite, mn.y),
                                       ImVec2(mn.x + fillW, mx.y),
                                       OS::ui::Col(ImVec4{ kChargeCol.x * 0.45f,
                                                           kChargeCol.y * 0.45f,
                                                           kChargeCol.z * 0.55f, 1.0f }),
                                       r);
                }
            }

            FUCK::SameLine();
            FUCK::AlignTextToFramePadding();
            FUCK::TextColored(cantAfford ? kUnfitText : kChargeCol, "%s %llu/%u",
                              ICON_FA_BOLT,
                              static_cast<unsigned long long>(g_charge), capacity);
            if (barHovered || FUCK::IsItemHovered()) {
                OS::ui::SetTooltipF("$MFR_SeamstoneTip"_T, static_cast<unsigned long long>(g_charge), capacity,
                                    cfg.chargePerSlot);
            }

            FUCK::SameLine();
            const bool canRefill = !g_soulGems.empty();
            FUCK::BeginDisabled(!canRefill);
            const auto refillBtn = OS::ui::Button("$MFR_Refill"_T, !canRefill);
            FUCK::EndDisabled();
            if (refillBtn.clicked) {
                FUCK::OpenPopup("##seamstone_refill");
            }
            if (!canRefill && refillBtn.hovered) {
                FUCK::SetTooltip("$MFR_RefillNoGemsTip"_T);
            }
            if (FUCK::BeginPopup("##seamstone_refill")) {
                FUCK::TextDisabled("%s", "$MFR_RefillNote"_T);
                // Copied, because a click mutates g_soulGems inside the loop
                // that is walking it.
                const auto gems = g_soulGems;
                for (const auto& gem : gems) {
                    const auto value = SeamstoneCharge::ValueOf(gem.size);
                    DyeUnlockSet probe;
                    probe.SetCharge(
                        static_cast<std::uint32_t>(std::min<std::uint64_t>(g_charge, UINT32_MAX)));
                    const auto gain  = probe.ChargeRoomFor(value, capacity);
                    const auto waste = value - gain;

                    char label[160]{};
                    std::snprintf(label, sizeof(label), "$MFR_RefillGem"_T,
                                  SoulGems::DisplayName(gem.size), gem.count, gain);
                    if (waste > 0) {
                        std::strncat(label, "   ", sizeof(label) - std::strlen(label) - 1);
                        std::strncat(label, "$MFR_RefillWastes"_T, sizeof(label) - std::strlen(label) - 1);
                    }
                    FUCK::BeginDisabled(gain == 0);
                    if (FUCK::Selectable(label)) {
                        const auto size = gem.size;
                        // Local state first, on this thread, exactly as the
                        // gold path does it.
                        g_charge += gain;
                        // The stone taking a soul in. The row is disabled at
                        // gain == 0, so reaching here means it genuinely gained.
                        if (!cfg.chargeFillSound.empty()) {
                            EditorStyle::PlayUISound(cfg.chargeFillSound.c_str());
                        }
                        for (auto it = g_soulGems.begin(); it != g_soulGems.end(); ++it) {
                            if (it->size == size) {
                                if (--it->count == 0) {
                                    g_soulGems.erase(it);
                                }
                                break;
                            }
                        }
                        if (auto* task = SKSE::GetTaskInterface()) {
                            const auto cap     = capacity;
                            const auto xpRate  = cfg.enchantingXpPerCharge;
                            task->AddTask([size, value, cap, xpRate] {
                                if (!SoulGems::ConsumeOne(size)) {
                                    spdlog::warn(
                                        "Seamstone: refill found no {} gem to "
                                        "consume, so no charge was added.",
                                        SoulGems::Name(size));
                                    return;
                                }
                                std::uint32_t applied = 0;
                                DyeUnlocks::With([&](DyeUnlockSet& a_set) {
                                    applied = a_set.AddCharge(value, cap);
                                });
                                if (xpRate > 0.0f && applied > 0) {
                                    if (auto* pc = RE::PlayerCharacter::GetSingleton()) {
                                        const float xp =
                                            static_cast<float>(applied) * xpRate;
                                        pc->AddSkillExperience(
                                            RE::ActorValue::kEnchanting, xp);
                                        spdlog::info(
                                            "Seamstone: {:.1f} Enchanting experience for "
                                            "{} charge landed.",
                                            xp, applied);
                                    }
                                }
                                spdlog::info(
                                    "Seamstone: a {} soul added {} charge, {} wasted.",
                                    SoulGems::Name(size), applied, value - applied);
                                // The tile on Menu Studio's strip is pushed, not
                                // polled, so it shows the old level until told.
                                OS::MenuStudioCompat::RefreshCharge();
                            });
                        }
                        FUCK::CloseCurrentPopup();
                    }
                    FUCK::EndDisabled();
                    if (waste > 0 && FUCK::IsItemHovered()) {
                        OS::ui::SetTooltipF("$MFR_RefillWasteTip"_T, SoulGems::DisplayName(gem.size), value, gain, waste);
                    }
                }
                FUCK::EndPopup();
            }
        }

        DrawFootNote();

        const char* const shortText =
            mode == OS::CostMode::kCharge ? "$MFR_NoCharge"_T : "$MFR_NoGold"_T;
        // Saved shows in green for a moment after a save and fades, an unsaved change or its cost until it's dealt with, and
        // nothing otherwise, left of Hide outfit
        constexpr double  kSavedShown = 2.5;
        const double      sinceSaved  = FUCK::GetTime() - g_savedAt;
        const char* const statusText = actualGear   ? "$MFR_StateEquipped"_T
                                       : g_dirty    ? (cantAfford ? shortText : "$MFR_Unsaved"_T)
                                       : sinceSaved < kSavedShown ? "$MFR_Saved"_T
                                                                  : "";
        const float  savedFade = static_cast<float>(std::clamp((kSavedShown - sinceSaved) / 0.6, 0.0, 1.0));
        const ImVec4 statusCol = actualGear ? FUCK::GetStyleColorVec4(ImGuiCol_TextDisabled)
                                 : g_dirty  ? kUnfitText
                                            : ImVec4(0.45f, 0.82f, 0.45f, savedFade);
        // The status right-aligned in a slot as wide as its longest text, so it holds still as the text changes
        const float spacing = FUCK::GetStyleVarVec(ImGuiStyleVar_ItemSpacing).x;
        float       slotW   = 0.0f;
        for (const char* text : { shortText, "$MFR_StateEquipped"_T, "$MFR_Unsaved"_T, "$MFR_Saved"_T }) {
            slotW = std::max(slotW, FUCK::CalcTextSize(text).x);
        }
        const float statusW = FUCK::CalcTextSize(statusText).x;
        const float slotX   = g_hideOutfitX - slotW - spacing * 2.0f;
        FUCK::SameLine();
        FUCK::SetCursorPosX(slotX + slotW - statusW);
        FUCK::AlignTextToFramePadding();
        FUCK::TextColored(statusCol, "%s", statusText);
        footer.Fit();
        FUCK::EndChild();  // editor_body
        FUCK::EndChild();  // editor_fixed_root
        DrawEditorFrame();
        if (editorFont) {
            FUCK::PopFont();
        }
    }
}  // namespace OS::EditorUI

namespace OS::PreviewCardUI {
    PreviewCardResult DrawPreviewCard(const PreviewCardDesc& a_desc) {
        return EditorUI::DrawPreviewCardImpl(a_desc);
    }
}  // namespace OS::PreviewCardUI

namespace OS::EditorNotice {
    void DrawCentred(const std::vector<std::string>& a_paragraphs) {
        EditorUI::DrawCentredNotice(a_paragraphs);
    }
}  // namespace OS::EditorNotice
