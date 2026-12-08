#pragma once

#include "PCH.h"

#include "NpcAssignments.h"
#include "NpcResolve.h"
#include "Outfit.h"
#include "Persistence.h"
#include "RuleModel.h"

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace OS {
    // Lock-free render snapshot, the NPC read side of the biped and weapon hooks

    // One resolved style piece: the editor bit it occupies and its live ARMO
    struct ResolvedNpcStyle {
        std::uint32_t      bit{ 0 };
        RE::TESObjectARMO* armo{ nullptr };
    };

    struct ResolvedNpcWeapon {
        SlotEntry::Kind     kind{ SlotEntry::Kind::kPassthrough };
        RE::TESBoundObject* form{ nullptr };  // set iff kind == kStyle
    };

    // The complete resolved look for one base NPC.
    struct ResolvedNpcDisplay {
        // The outfit's full DisplaySet (blocklist already applied)
        DisplaySet                                       display;
        std::vector<ResolvedNpcStyle>                    styles;   // style bits only, bit order
        std::array<std::array<ResolvedNpcWeapon, kWeaponHandCount>,
                   kWeaponClassCount> weapons{};
    };

    // baseFormID -> resolved look. Immutable once published.
    using ActorRenderSnapshot = std::unordered_map<std::uint32_t, ResolvedNpcDisplay>;

    // The single source of truth for what the render override should display.
    // Thread-safe: hooks read it from the skinning pass.
    class OutfitSession {
    public:
        static OutfitSession& GetSingleton();

        // The outfit the override renders: the editor's staged outfit while the editor is open, else the library's
        // active outfit
        [[nodiscard]] bool       IsActive() const;
        [[nodiscard]] DisplaySet Display() const;

        // The body settings the current display implies (OBody)
        struct BodyDisplay {
            std::string preset;                            // empty == revert to baseline
            std::string customPresetId;                    // stable Body Studio reference
            ORefitMode  orefit{ ORefitMode::kDefault };
            PushUpMode  pushUp{ PushUpMode::kNone };
            std::uint32_t torsoStyleMask{ 0 };             // for transmog-aware Auto
            std::uint32_t torsoHideMask{ 0 };
            bool        drives{ false };                   // false == do not touch the body
            bool        restoreBaseline{ false };          // Equipped: undo a prior preview
        };
        [[nodiscard]] BodyDisplay DisplayBody() const;

        struct NpcBodyDisplay : BodyDisplay {
            NpcKey      key;
            std::string baseline;
            bool        baselineCaptured{ false };
        };

        // Actor-scoped body state for the NPC refresh task
        [[nodiscard]] NpcBodyDisplay DisplayBodyForNpc(RE::Actor* a_actor) const;
        void CaptureNpcBodyBaseline(const NpcKey& a_key, std::string a_preset);

        struct NpcHairState {
            bool                  manages{ false };
            NpcKey                key;
            std::optional<Outfit> outfit;
            // The follower's pre-Fitting-Room colour as persisted in their NPCO
            // record, to seed before the first apply of the session.
            std::string           baselineMod;
            std::uint32_t         baselineLocalID{ 0 };
            bool                  baselineCaptured{ false };
        };
        [[nodiscard]] NpcHairState HairStateForNpc(RE::Actor* a_actor) const;

        // The outfit a_actor is currently showing, or nullopt when Fitting Room shows them nothing
        [[nodiscard]] std::optional<Outfit> ActiveOutfitFor(RE::Actor* a_actor) const;

        // True while the PLAYER's effective outfit carries a hair colour, i.e. while Fitting Room owns what is painted
        // on their hair
        [[nodiscard]] bool DrivesPlayerHairTint() const;

        void ReassertPlayerHairColor(bool a_atLoadBoundary = false);

        void PushPlayerLookFor(const Outfit* a_outfit);

        // True while the PLAYER's effective outfit names an eye or brow type, i.e. while Fitting Room owns part of
        // their face
        [[nodiscard]] bool DrivesPlayerHeadParts() const;

        void StandDownPlayerHeadParts();

        void ReassertPlayerHeadParts();

        struct LookAuthorship {
            bool hair{ false };
            bool eyes{ false };
            bool brows{ false };
            bool facialHair{ false };
            bool hairColour{ false };
        };
        [[nodiscard]] LookAuthorship DefaultAuthorship() const;

        // Record a follower's pre-Fitting-Room hair colour so it survives the save
        void CaptureNpcHairBaseline(const NpcKey& a_key, std::string a_mod,
                                    std::uint32_t a_localFormID);

        void ForgetNpcHairBaseline(const NpcKey& a_key);

        // Calls a_fn(bit, ARMO*) for each styled slot, resolved to live forms.
        void VisitStyles(const std::function<void(std::uint32_t, RE::TESObjectARMO*)>& a_fn) const;

        // What the weapon override must do for one class
        struct WeaponDisplayEntry {
            SlotEntry::Kind     kind{ SlotEntry::Kind::kPassthrough };
            RE::TESBoundObject* style{ nullptr };  // set iff kind == kStyle
        };

        // The effective entry for a_class, resolved to a live WEAP/AMMO
        [[nodiscard]] WeaponDisplayEntry WeaponDisplayFor(
            WeaponClass a_class, WeaponHand a_hand = WeaponHand::Both) const;

        // Hook fast path: false means no weapon class is styled or hidden, so the caller can skip WeaponDisplayFor and
        // its lock
        [[nodiscard]] bool AnyWeaponStyling() const {
            return anyWeaponStyling_.load(std::memory_order_acquire);
        }

        // Locked access to the outfit library
        template <class Fn>
        void WithLibrary(Fn&& a_fn) {
            {
                std::scoped_lock l(lock_);
                std::forward<Fn>(a_fn)(library_);
                // The callback may have changed the active outfit's weapon
                // entries, or which outfit is active at all.
                RecomputeWeaponStylingLocked();
            }
            Persistence::QueueLibrarySave();
        }

        // A consistent copy for readers that need to hold library state across a
        // frame (e.g. the ImGui editor's draw loop) without holding the lock.
        [[nodiscard]] OutfitLibrary SnapshotLibrary() const {
            std::scoped_lock l(lock_);
            return library_;
        }

        void BeginStaging(const Outfit& a_from);                     // player (default target)
        // a_playerPreview is the follower's live worn gear, the base the transient player mannequin overlays onto
        void BeginStaging(RE::ActorHandle a_target, const Outfit& a_from,
                          const Outfit* a_playerPreview);
        void UpdateStaging(const Outfit& a_next);
        void CommitStaging();   // player: staged -> active outfit; NPC: upsert into the base's library
        void DiscardStaging();
        [[nodiscard]] bool IsStaging() const;

        // Who staging currently targets (nullopt when not staging)
        [[nodiscard]] std::optional<RE::ActorHandle> StagingTarget() const;

        // Preset browsing and follower mannequins transiently hide weapon, shield and quiver render objects that would
        // otherwise show unrelated real equipment through the preview
        void SetPresetPreviewSuppression(bool a_enabled);
        [[nodiscard]] std::uint64_t PreviewEquipmentSuppressionMask(
            RE::Actor* a_actor) const;

        // The body page's bare view: while on, the edit target renders with neither real gear nor this mod's styles, so
        // a body preset is judged on the body
        void SetBareBodyPreview(bool a_enabled, bool a_playerSubject);
        [[nodiscard]] std::optional<std::uint32_t> BareBodyHideMask(
            RE::Actor* a_actor, std::uint32_t a_wornCoverage) const;

        // Put RaceMenu's body overlays back on the player by running the Hide outfit toggle's two passes back to back
        // in one task, so no frame is presented between them
        static void ReconcilePlayerOverlays();

        // Actor dimension, NPC and follower assignments
        void UpsertNpcLibrary(const NpcKey& a_key, OutfitLibrary a_library);
        void RemoveNpcAssignment(const NpcKey& a_key);

        // A consistent copy for the editor's target picker / draw loop.
        [[nodiscard]] NpcAssignmentMap SnapshotNpcAssignments() const;

        void OnNpcLoad(NpcAssignmentMap a_map);
        void OnNpcRevert();

        // Per-actor suspension (race switch / beast form), keyed by BASE formID
        void SuspendActor(std::uint32_t a_baseFormID);
        void ResumeActor(std::uint32_t a_baseFormID);

        // The hook's lock-free NPC read side
        [[nodiscard]] std::shared_ptr<const ActorRenderSnapshot> RenderSnapshot() const {
            return renderSnapshot_.load(std::memory_order_acquire);
        }
        [[nodiscard]] std::size_t NpcRenderCount() const {
            return npcRenderCount_.load(std::memory_order_acquire);
        }

        // Beast form or race switch, global player path.
        void Suspend();
        void Resume();

        void OnLoad(OutfitLibrary a_lib);
        void OnRevert();

        // Activate the outfit with this name (per-save active selection);
        // empty or unknown name deactivates. Refreshes the player.
        void ActivateByName(std::string_view a_name);

        // Apply a rules-engine decision: base activation plus the overlay. a_outfitName empty with a_realGear false
        // means "leave the active outfit alone" (the kKeep base); a_realGear true deactivates
        bool ApplyRuleDecision(bool a_realGear, std::string_view a_outfitName,
                               Rules::Overlay a_overlay);

        // Drop the rule overlay without touching the active outfit selection
        void ClearRuleOverlay();

        // The undressing rule (UndressMask.h)
        void NotePlayerUnequip(std::uint32_t a_itemMask, bool a_itemMenuOpen);
        void ReconcileStripped(std::uint32_t a_realWorn);

        // Does not refresh; a caller changing this at runtime must call RequestRefresh() afterwards.
        void SetBlocklist(std::uint32_t a_mask);

        // Queue a player visual rebuild on the main thread.
        static void RequestRefresh();

        // Queue an actor visual rebuild on the main thread, the NPC counterpart to RequestRefresh and the trigger for
        // SuspendActor and ResumeActor's visual effect
        static void RequestRefreshActor(RE::ActorHandle a_actor);

        // Reapply loaded follower appearance/body state after an external API
        // readiness cycle (notably OBody going unready around saves).
        static void RequestRefreshLoadedNpcs();

        // Push-up, after the rebuild that clears it
        static void NoteBodyRebuilt();

        // Run the armed re-assert if it is due
        static void RunPushUpReassert();

    private:
        OutfitSession() = default;

        [[nodiscard]] const Outfit* EffectiveLocked() const;

        // Index of the outfit named a_name in library_, or -1 when a_name
        // is empty or matches nothing. Call under lock_.
        [[nodiscard]] int FindOutfitIndexLocked(std::string_view a_name) const;

        // Deactivate, then activate a_name if FindOutfitIndexLocked finds it
        void ActivateByNameLocked(std::string_view a_name);

        void RecomputeWeaponStylingLocked();

        // Rebuild the immutable render snapshot from the current assignments + staging target + suspension set,
        // resolving every form on the game thread, and publish it atomically
        void RebuildSnapshotLocked();

        // Resolve one outfit into a fully-resolved ResolvedNpcDisplay (forms + masks)
        [[nodiscard]] ResolvedNpcDisplay ResolveDisplayLocked(const Outfit& a_outfit) const;

        mutable std::mutex    lock_;
        OutfitLibrary         library_;
        std::optional<Outfit> staged_;
        std::uint32_t         blocklist_{ 0 };
        bool                  suspended_{ false };
        bool                  presetPreviewSuppression_{ false };
        bool                  bareBodyPreview_{ false };
        // Who the editor is on, read ONLY when nothing is staged
        bool                  bareBodySubjectIsPlayer_{ true };
        // True for exactly the first of ReconcilePlayerOverlays' two passes: BareBodyHideMask answers for the player as
        // if the bare view were on, with no staged session
        bool                  overlayReconcilePass_{ false };
        std::atomic<bool>     anyWeaponStyling_{ false };  // see AnyWeaponStyling()

        // The rule overlay currently in force on the PLAYER
        Rules::Overlay ruleOverlay_;
        // Scratch storage for the composed result
        mutable Outfit composed_;

        // Slots a mod stripped the real piece from (UndressMask.h)
        std::uint32_t strippedMask_{ 0 };
        mutable Outfit undressed_;

        bool                  stagedForPlayer_{ true };
        RE::ActorHandle       stagedTarget_;          // player handle for the player path
        std::optional<NpcKey> stagedNpcKey_;          // set iff staging an NPC (for CommitStaging upsert)
        std::uint32_t         stagedBaseFormID_{ 0 };  // resolved base formID of an NPC target (0 = player/none)
        std::optional<Outfit> playerMannequinBase_;    // captured follower gear under mutable edits
        std::optional<Outfit> playerMannequin_;       // render-only; never persisted

        // The follower half of ActiveOutfitFor
        [[nodiscard]] std::optional<Outfit> ActiveOutfitForNpc(RE::Actor* a_actor) const;

        NpcAssignmentMap                  npcAssignments_;
        std::unordered_set<std::uint32_t> suspendedActors_;

        std::atomic<std::shared_ptr<const ActorRenderSnapshot>> renderSnapshot_;
        std::atomic<std::size_t>                                npcRenderCount_{ 0 };
    };
}  // namespace OS
