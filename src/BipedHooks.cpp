#include "BipedHooks.h"

#include "ApparelPreviewSignal.h"  // stand the worn-mask shim down during a preview
#include "BipedPost.h"
#include "EditorWindow.h"   // the worn rule stands down for the actor the open editor stages
#include "WeaponPreview.h"  // a conjured shield lives only while its row is up
#include "NpcLookup.h"
#include "OutfitDye.h"
#include "OutfitSession.h"
#include "REAugments.h"
#include "MeasuredGhosts.h"
#include "RealWorn.h"
#include "Settings.h"
#include "SlotClaims.h"
#include "SlotMask.h"
#include "StyleCoverage.h"
#include "VersionCheck.h"

#include <array>
#include <atomic>
#include <functional>
#include <optional>

namespace OS {
    namespace {
        std::atomic<std::uint64_t> g_playerWornPass{ 0 };

        // ---- 24231+0x81: the call to 15856 (ExecuteVisitorOnWorn) ----
        using VisitWorn_t = void (*)(RE::InventoryChanges*, RE::InventoryChanges::IItemChangeVisitor&);
        VisitWorn_t g_origVisitWorn = nullptr;

        struct RenderedCoverage {
            std::atomic<std::uint32_t> actorID{ 0 };  // 0 = empty entry
            std::atomic<std::uint64_t> packed{ 0 };   // hidden << 32 | styled
        };
        static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
        constexpr std::size_t kAppliedSlots = 8;  // a crowded cell styles a handful of actors
        std::array<RenderedCoverage, kAppliedSlots> g_applied{};

        void PublishRenderedCoverage(RE::Actor* a_actor, std::uint32_t a_styled,
                                     std::uint32_t a_hidden) noexcept {
            if (!a_actor) {
                return;
            }
            const auto id   = a_actor->GetFormID();
            auto&      slot = g_applied[id % kAppliedSlots];
            slot.actorID.store(0, std::memory_order_relaxed);  // invalidate while writing
            slot.packed.store((static_cast<std::uint64_t>(a_hidden) << 32) | a_styled,
                              std::memory_order_relaxed);
            slot.actorID.store(id, std::memory_order_release);
        }

        struct CoveragePair {
            std::uint32_t styled{ 0 };
            std::uint32_t hidden{ 0 };
        };

        std::optional<CoveragePair> RenderedCoverageFor(RE::Actor* a_actor) noexcept {
            if (!a_actor) {
                return std::nullopt;
            }
            const auto  id   = a_actor->GetFormID();
            const auto& slot = g_applied[id % kAppliedSlots];
            if (slot.actorID.load(std::memory_order_acquire) != id) {
                return std::nullopt;
            }
            const auto packed = slot.packed.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (slot.actorID.load(std::memory_order_relaxed) != id) {
                return std::nullopt;
            }
            return CoveragePair{ static_cast<std::uint32_t>(packed),
                                 static_cast<std::uint32_t>(packed >> 32) };
        }

        std::uint32_t StagedCoverageFor(RE::BipedAnim*     a_biped,
                                        RE::TESObjectARMO* a_armo) noexcept {
            if (!a_biped || !a_armo) {
                return 0;
            }
            std::array<RE::TESObjectARMA*, Outfit::kBitCount> staged{};
            for (std::uint32_t b = 0; b < Outfit::kBitCount; ++b) {
                staged[b] = a_biped->objects[b].addon;
            }
            return StagedCoverageOf<RE::TESObjectARMA*>(
                staged.data(), Outfit::kBitCount, a_armo->armorAddons.data(),
                static_cast<std::uint32_t>(a_armo->armorAddons.size()));
        }

        constexpr auto          kHT2Plugin    = "Helmet Toggle 2.esp";
        constexpr RE::FormID    kHT2StateID   = 0x804;  // GLOB 'HT_HelmetState'
        constexpr std::uint32_t kHT2HeadSlots =
            (1u << 0) | (1u << 1) | (1u << 12) | (1u << 14);  // biped 30/31/42/44

        RE::TESGlobal* HT2StateGlobal() noexcept {
            // Resolved once on first use; both thunks run on the game thread.
            static RE::TESGlobal* global = []() -> RE::TESGlobal* {
                auto* dh = RE::TESDataHandler::GetSingleton();
                auto* g  = dh ? dh->LookupForm<RE::TESGlobal>(kHT2StateID, kHT2Plugin)
                              : nullptr;
                if (g) {
                    spdlog::info("Helmet Toggle 2 detected: head-slot styles will follow "
                                 "its hide state (HT_HelmetState).");
                }
                return g;
            }();
            return global;
        }

        std::uint32_t PreviewSuppressedHeadgear() noexcept {
            return (ApparelPreviewKnownSlots() & kHeadgearSlotMask) ? kHeadgearSlotMask
                                                                    : 0u;
        }

        bool HT2HidesHeadgear() noexcept {
            auto* g = HT2StateGlobal();
            return g && g->value > 0.0f;
        }

        std::uintptr_t g_wornVisitorVtbl = 0;  // resolved at install

        RE::BipedAnim* EnginePassBiped(RE::InventoryChanges::IItemChangeVisitor& a_visitor) noexcept {
            const auto base = reinterpret_cast<std::uintptr_t>(&a_visitor);
            if (!g_wornVisitorVtbl || *reinterpret_cast<std::uintptr_t*>(base) != g_wornVisitorVtbl) {
                return nullptr;  // foreign/wrapped visitor - cannot identify the pass
            }
            return *reinterpret_cast<RE::BipedAnim**>(base + 0x18);
        }

        bool PreviewingActor(const OutfitSession& a_session, RE::ActorHandle a_handle) {
            if (!EditorWindow::IsOpen()) {
                return false;
            }
            // Not const: this CommonLib's native_handle() is a non-const member.
            auto target = a_session.StagingTarget();
            return target.has_value() &&
                   target->native_handle() == a_handle.native_handle();
        }

        template <class EmitStyles>
        void ApplyStyledPass(RE::Actor*                                a_actor,
                             const RE::BSTSmartPointer<RE::BipedAnim>& a_holder,
                             const DisplaySet&                         a_display,
                             const RealWorn&                           a_real,
                             EmitStyles&&                              a_emitStyles,
                             std::uint32_t                             a_suppressedSlots,
                             RE::ActorHandle                           a_handle) {
            RE::BipedAnim* biped = a_holder.get();

            auto* base = a_actor->GetActorBase();
            auto* race = a_actor->GetRace();
            if (!race) {
                // ApplyArmorAddon needs the race to pick armatures
                return;
            }
            if (Settings::GetSingleton().dumpBiped) {
                spdlog::info("masks: style {:08X} hide {:08X} skin {:08X} attach {:08X} worn {:08X}.",
                             a_display.styleMask, a_display.hideMask,
                             a_display.hiddenBodySkinMask,
                             a_display.hiddenAttachmentMask, a_real.coverage);
            }
            const bool  isFemale  = base && base->IsFemale();
            auto* const nakedSkin = REAug::GetActorSkin(a_actor);
            auto* const awm       = reinterpret_cast<REAug::ActorWeightModel*>(
                const_cast<RE::BSTSmartPointer<RE::BipedAnim>*>(&a_holder));

            if (a_display.hiddenBodySkinMask) {
                if (nakedSkin) {
                    static_cast<void>(REAug::ApplyArmorAddon(nakedSkin, race, awm, isFemale));

                    std::uint32_t skinCoverage = 0;
                    for (auto* arma : nakedSkin->armorAddons) {
                        if (arma) {
                            skinCoverage |= arma->GetSlotMask().underlying();
                        }
                    }
                    for (std::uint32_t bit = 0; bit < 32; ++bit) {
                        auto* armo = a_real.armo[bit];
                        if (!armo || armo == nakedSkin) {
                            continue;
                        }
                        bool seen = false;  // dedupe: one re-apply per ARMO
                        for (std::uint32_t j = 0; j < bit && !seen; ++j) {
                            seen = a_real.armo[j] == armo;
                        }
                        const auto mask = armo->GetSlotMask().underlying();
                        if (seen || (mask & a_display.hideMask) != 0 || (mask & skinCoverage) == 0) {
                            continue;
                        }
                        static_cast<void>(REAug::ApplyArmorAddon(armo, race, awm, isFemale));
                    }
                } else {
                    spdlog::warn("hide: no actor skin resolvable; body-class hide skipped.");
                }
            }

            std::uint32_t styledCoverage = 0;
            RE::TESObjectARMO* headStyleArmo = nullptr;
            // Hoisted out of the per-slot lambda: one settings read per biped
            // pass rather than one per biped object.
            const bool requireWorn = Settings::GetSingleton().requireWornForStyles;
            const bool previewing =
                requireWorn && PreviewingActor(OutfitSession::GetSingleton(), a_handle);
            auto          applyStyle = [&](std::uint32_t a_bit, RE::TESObjectARMO* a_armo) {
                if (((a_display.styleMask >> a_bit) & 1u) == 0) {
                    return;  // the DisplaySet says no; whoever emitted this is behind it
                }
                const bool shieldConjurable = ShieldStyleMayConjure(
                    biped && biped->objects[kBitShield].item == nullptr,
                    WeaponPreview::ShieldRowActive());
                if (!CanApplyStyleBit(a_bit, a_real.coverage, StyleCoverageOf(a_armo),
                                      requireWorn, shieldConjurable, previewing)) {
                    return;  // shield over an occupied object 9; any covered slot
                             // when bRequireWornForStyles is on and nobody is
                             // previewing this actor
                }
                if (a_suppressedSlots &&
                    (a_armo->GetSlotMask().underlying() & a_suppressedSlots)) {
                    return;
                }
                static_cast<void>(REAug::ApplyArmorAddon(a_armo, race, awm, isFemale));
                const auto staged = StagedCoverageFor(biped, a_armo);
                styledCoverage |= staged;
                if (staged & MaskForEditorSlot(30)) {
                    headStyleArmo = a_armo;
                }
            };
            a_emitStyles(applyStyle);

            std::uint32_t headDisplaced = 0;
            if (headStyleArmo) {
                if (auto* const wornHair = a_real.armo[kBitHair]) {
                    const auto wornStaged   = StagedCoverageFor(biped, wornHair);
                    const auto wornDeclared = StyleCoverageOf(wornHair);
                    const bool shared =
                        SharesAnyArmature<RE::TESObjectARMA*>(headStyleArmo, wornHair);
                    headDisplaced = HeadDisplacementCull(styledCoverage, wornStaged,
                                                         wornDeclared, shared);
                }
            }

            const bool genitalObject =
                biped && biped->objects[kBitGenitals].item != nullptr;
            const std::uint32_t genitalDisplaced = GenitalDisplacementCull(
                styledCoverage, a_real.armo[kBitBody] != nullptr, genitalObject);

            const auto    lostMask =
                a_display.hideMask | (styledCoverage & kHeadPartMask) | headDisplaced;
            std::uint32_t hiddenCoverage = 0;
            if (lostMask) {
                std::array<std::uint32_t, Outfit::kBitCount> wornCoverage{};
                for (std::uint32_t b = 0; b < Outfit::kBitCount; ++b) {
                    wornCoverage[b] = StyleCoverageOf(a_real.armo[b]);
                }
                hiddenCoverage = ExpandHideOverCoverage(lostMask, wornCoverage);
            }
            PublishRenderedCoverage(a_actor, styledCoverage, hiddenCoverage);

            // (6) Gameplay honesty. objects[] was written inline by 15500 on this very call stack, so restoring here
            // has a zero race window
            BipedPost::RestoreRealItems(
                biped, PostPassArmorRestoreMask(a_display.hideMask, styledCoverage),
                a_real.armo, nakedSkin);

            constexpr std::uint32_t kCullableAttachments =
                ~(kBodySkinMask | kNeverHideMask);
            const std::uint32_t cullMask =
                a_display.hiddenAttachmentMask | headDisplaced | genitalDisplaced;
            const std::uint32_t showMask = kCullableAttachments & ~cullMask;
            BipedPost::ShowObjectNodes(biped, showMask);
            BipedPost::QueueObjectNodeShow(a_handle, showMask);
            if (cullMask) {
                BipedPost::CullNodes(biped, cullMask);
                BipedPost::QueueNodeCull(a_handle, cullMask);
            }

            // The engine hides partitions for what's really worn, whether it draws or not. A real piece that isn't drawing, hidden or
            // stood in for by a style, gives back what it hid wherever no style covers it: a hidden helmet's ear tips (143), or a
            // styled shoe's own shin when the boots it stands in for claimed the calves too
            {
                std::array<std::uint32_t, Outfit::kBitCount> wornCoverage{};
                for (std::uint32_t b = 0; b < Outfit::kBitCount; ++b) {
                    wornCoverage[b] = StyleCoverageOf(a_real.armo[b]);
                }
                const auto offPieces =
                    ExpandHideOverCoverage(a_display.hideMask | styledCoverage, wornCoverage) & a_real.coverage;
                const auto restore = offPieces & ~styledCoverage;
                if (restore) {
                    BipedPost::RestoreDismemberPartitions(a_actor, restore);
                    BipedPost::QueueRestoreDismemberPartitions(a_handle, restore);
                }

                // Styled pieces drawn whole, whatever the real gear still worn claims
                BipedPost::ShowStyledPartitions(biped, styledCoverage);
                BipedPost::QueueShowStyledPartitions(a_handle, styledCoverage);

                // And a styled piece claiming the ears presses them in as a worn one would: the head's ear partition hidden, and
                // given back once neither a style nor a real piece that draws claims them
                constexpr std::uint32_t kEars = MaskForEditorSlot(43);
                const bool styledEars = (styledCoverage & kEars) != 0;
                const bool wornEars   = (a_real.coverage & kEars & ~offPieces) != 0;
                if (styledEars) {
                    BipedPost::HideHeadPartitions(a_actor, kEars);
                    BipedPost::QueueHideHeadPartitions(a_handle, kEars);
                } else if (!wornEars) {
                    BipedPost::RestoreDismemberPartitions(a_actor, kEars);
                    BipedPost::QueueRestoreDismemberPartitions(a_handle, kEars);
                }

                // And again as the styled pieces' 3D arrives, which the engine hides partitions on as it attaches
                BipedPost::ArmStyledPartitionSettle(a_handle, restore, styledCoverage,
                                                    styledEars ? 1 : (!wornEars ? -1 : 0));
            }
        }

        void StyleFirstPersonPass(RE::BipedAnim* a_passBiped, RE::Actor* a_player,
                                  const RealWorn& a_real) {
            const auto&    holder1p = a_player->GetBiped1(true);
            RE::BipedAnim* biped1p  = holder1p.get();
            if (!biped1p || a_passBiped != biped1p) {
                return;
            }

            auto*       base      = a_player->GetActorBase();
            auto*       race      = a_player->GetRace();
            const bool  isFemale  = base && base->IsFemale();
            auto* const nakedSkin = REAug::GetActorSkin(a_player);
            auto* const awm       = reinterpret_cast<REAug::ActorWeightModel*>(
                const_cast<RE::BSTSmartPointer<RE::BipedAnim>*>(&holder1p));

            std::uint32_t suppressedSlots = 0;
            if (HT2HidesHeadgear()) {
                for (auto* wornArmo : a_real.armo) {
                    if (wornArmo) {
                        suppressedSlots |=
                            wornArmo->GetSlotMask().underlying() &
                            kHT2HeadSlots;
                    }
                }
            }
            suppressedSlots |= PreviewSuppressedHeadgear();

            auto&      session1p = OutfitSession::GetSingleton();
            const auto display   = BareBodyDisplay(
                session1p.Display(),
                session1p.BareBodyHideMask(a_player, a_real.coverage));
            const auto hiddenBodySkin =
                FirstPersonBodySkinHideMask(display.hiddenBodySkinMask);
            if (hiddenBodySkin) {
                if (nakedSkin) {
                    static_cast<void>(REAug::ApplyArmorAddon(nakedSkin, race, awm, isFemale));

                    std::uint32_t skinCoverage = 0;
                    for (auto* arma : nakedSkin->armorAddons) {
                        if (arma) {
                            skinCoverage |= arma->GetSlotMask().underlying();
                        }
                    }
                    for (std::uint32_t bit = 0; bit < 32; ++bit) {
                        auto* armo = a_real.armo[bit];
                        if (!armo || armo == nakedSkin) {
                            continue;
                        }
                        bool seen = false;
                        for (std::uint32_t j = 0; j < bit && !seen; ++j) {
                            seen = a_real.armo[j] == armo;
                        }
                        const auto mask =
                            armo->GetSlotMask().underlying();
                        if (seen || (mask & display.hideMask) != 0 ||
                            (mask & skinCoverage) == 0 ||
                            (mask & kFirstPersonArmorMask) == 0) {
                            continue;
                        }
                        static_cast<void>(REAug::ApplyArmorAddon(armo, race, awm, isFemale));
                    }
                } else {
                    spdlog::warn(
                        "1p hide: no player skin resolvable; body/hand hide skipped.");
                }
            }

            std::uint32_t styled = 0;
            const bool    requireWorn1P = Settings::GetSingleton().requireWornForStyles;
            // The 1P arms get the 3P body's answer to the preview question too,
            // or the sleeves of a previewed robe would vanish in first person.
            const bool previewing1P =
                requireWorn1P && PreviewingActor(session1p, a_player->GetHandle());
            OutfitSession::GetSingleton().VisitStyles(
                [&](std::uint32_t a_bit, RE::TESObjectARMO* a_armo) {
                    if (((display.styleMask >> a_bit) & 1u) == 0) {
                        return;
                    }
                    const auto coverage = StyleCoverageOf(a_armo);
                    const bool shieldConjurable1P = ShieldStyleMayConjure(
                        biped1p && biped1p->objects[kBitShield].item == nullptr,
                        WeaponPreview::ShieldRowActive());
                    if (!CanApplyStyleBit(a_bit, a_real.coverage, coverage,
                                          requireWorn1P, shieldConjurable1P, previewing1P)) {
                        return;  // shield over an occupied object 9; any covered
                                 // slot when bRequireWornForStyles is on and
                                 // nobody is previewing the player
                    }
                    if ((coverage & kFirstPersonArmorMask) == 0) {
                        return;  // nothing the 1P model renders
                    }
                    if (suppressedSlots && (coverage & suppressedSlots)) {
                        return;
                    }
                    static_cast<void>(REAug::ApplyArmorAddon(a_armo, race, awm, isFemale));
                    const auto staged = StagedCoverageFor(biped1p, a_armo);
                    styled |= staged;
                });

            const auto touched =
                FirstPersonArmorRestoreMask(display.hideMask, styled);
            if (touched) {
                BipedPost::RestoreRealItems(
                    biped1p, touched, a_real.armo, nakedSkin);
            }
        }

        void HandleWornPass(RE::InventoryChanges* a_changes,
                            RE::InventoryChanges::IItemChangeVisitor& a_visitor) noexcept {
            auto&      session   = OutfitSession::GetSingleton();
            auto*      player    = RE::PlayerCharacter::GetSingleton();
            auto*      owner     = a_changes ? a_changes->owner : nullptr;
            const bool forPlayer = player && owner == player;

            if (forPlayer) {
                g_playerWornPass.fetch_add(1, std::memory_order_relaxed);
            }

            bool passRan = false;
            try {
                if (forPlayer) {
                    if (!session.IsActive()) {
                        g_origVisitWorn(a_changes, a_visitor);  // vanilla, untouched
                        return;
                    }

                    const auto real = SnapshotRealWorn(a_changes);
                    const auto display = BareBodyDisplay(
                        session.Display(),
                        session.BareBodyHideMask(player, real.coverage));

                    g_origVisitWorn(a_changes, a_visitor);
                    passRan = true;  // from here a throw cannot leave the actor naked

                    const auto&    holder = player->GetBiped1(false);
                    RE::BipedAnim* biped  = holder.get();
                    if (!biped) {
                        return;
                    }

                    if (auto* passBiped = EnginePassBiped(a_visitor); passBiped && passBiped != biped) {
                        StyleFirstPersonPass(passBiped, player, real);
                        return;
                    }

                    std::uint32_t suppressedSlots = 0;
                    if (HT2HidesHeadgear()) {
                        for (auto* wornArmo : real.armo) {
                            if (wornArmo) {
                                suppressedSlots |=
                                    wornArmo->GetSlotMask().underlying() &
                                    kHT2HeadSlots;
                            }
                        }
                    }
                    suppressedSlots |= PreviewSuppressedHeadgear();

                    ApplyStyledPass(
                        player, holder, display, real,
                        [&](const std::function<void(std::uint32_t, RE::TESObjectARMO*)>& a_apply) {
                            session.VisitStyles(a_apply);
                        },
                        suppressedSlots, player->GetHandle());

                    OutfitDye::QueueRepaint(player->GetHandle());
                    return;
                }

                auto lk = LookupAssignedNpc(session, owner);
                if (!lk.entry) {
                    g_origVisitWorn(a_changes, a_visitor);  // gated / unassigned / not an actor
                    return;
                }
                const ResolvedNpcDisplay& entry = *lk.entry;

                // Real worn coverage for the §3 worn-required rule (one walk,
                // shared with the player path).
                const auto real = SnapshotRealWorn(a_changes);

                // (1) Worn pass - engine visitor, same chain contract as the
                //     player. From here a throw degrades to what the pass built.
                g_origVisitWorn(a_changes, a_visitor);
                passRan = true;

                // (2) NPC biped holder, virtual GetBiped1(false) (absorbs the AE
                //     +8 layout shift; never hardcode +0x260 - spec §preconditions).
                const auto&    holder = lk.actor->GetBiped1(false);
                RE::BipedAnim* biped  = holder.get();
                if (!biped) {
                    return;
                }

                if (auto* passBiped = EnginePassBiped(a_visitor); passBiped && passBiped != biped) {
                    return;
                }

                const DisplaySet display = BareBodyDisplay(
                    NpcResolve::WornRequiredDisplay(entry.display, real.coverage),
                    session.BareBodyHideMask(lk.actor, real.coverage));

                ApplyStyledPass(
                    lk.actor, holder, display, real,
                    [&](const auto& a_apply) {
                        for (const auto& styled : entry.styles) {
                            if (styled.armo && ((display.styleMask >> styled.bit) & 1u)) {
                                a_apply(styled.bit, styled.armo);
                            }
                        }
                    },
                    /*suppressedSlots*/ 0u, lk.actor->GetHandle());

                OutfitDye::QueueRepaint(lk.actor->GetHandle());
            } catch (...) {
                if (!passRan) {
                    try {
                        g_origVisitWorn(a_changes, a_visitor);
                    } catch (...) {
                    }
                }
                try {
                    spdlog::error("HandleWornPass threw; degraded to vanilla for this pass.");
                } catch (...) {
                }
            }
        }

        using GetWornMask_t = std::uint32_t (*)(RE::InventoryChanges*);
        GetWornMask_t g_origGetWornMask = nullptr;

        std::uint32_t GhostHeadPartMask(RE::Actor* a_actor) noexcept {
            auto* const biped = a_actor ? a_actor->GetBiped1(false).get() : nullptr;
            if (!biped) {
                return 0;
            }
            std::uint32_t ghost = 0;
            for (const auto bit : { kBitHead, kBitHair }) {
                const auto& obj = biped->objects[bit];
                if (obj.item && !obj.addon && !obj.part) {
                    ghost |= 1u << bit;
                }
            }
            if (std::uint32_t measured = 0;
                MeasuredGhosts::Read(a_actor ? a_actor->GetFormID() : 0u, measured)) {
                ghost |= measured & kHeadPartMask;
            }
            return ghost;
        }

        std::uint32_t ShimmedWornMask(std::uint32_t a_real, const DisplaySet& a_display,
                                      RE::Actor* a_actor) {
            auto mask = a_real;
            if (const auto cov = RenderedCoverageFor(a_actor)) {
                mask = RenderedWornMask(a_real, cov->hidden, cov->styled);
            }
            const auto ghost = GhostHeadPartMask(a_actor);
            mask = DropGhostHeadPartBits(mask, ghost);
            return ApplyHairMode(mask, a_display.hair);
        }

        std::uint32_t GetWornMaskThunk(RE::InventoryChanges* a_changes) noexcept {
            const auto real = g_origGetWornMask(a_changes);
            try {
                auto& session = OutfitSession::GetSingleton();
                auto* player  = RE::PlayerCharacter::GetSingleton();
                auto* owner   = a_changes ? a_changes->owner : nullptr;
                if (!owner) {
                    return real;
                }

                if (player && owner == player) {
                    if (ApparelPreviewActive()) {
                        const auto cov = RenderedCoverageFor(player);
                        return ApplyHairMode(
                            PreviewStandDownMask(real, cov ? cov->hidden : 0u),
                            session.Display().hair);
                    }
                    if (!session.IsActive()) {
                        return real;
                    }
                    return ShimmedWornMask(real, session.Display(), player);
                }

                const auto lk = LookupAssignedNpc(session, owner);
                if (!lk.entry) {
                    return real;
                }
                const DisplaySet d = NpcResolve::WornRequiredDisplay(lk.entry->display, real);
                return ShimmedWornMask(real, d, lk.actor);
            } catch (...) {
                return real;
            }
        }
    }

    void BipedHooks::InstallInjection() {
        const auto callOffset = VersionCheck::WornPassCallOffset();
        if (callOffset == 0) {
            spdlog::error("BipedHooks: no worn-pass call site on this runtime, so the injection isn't installed");
            return;
        }
        const REL::Relocation<std::uintptr_t> site{ REL::RelocationID(24231, 24725), callOffset };
        if (*reinterpret_cast<std::uint8_t*>(site.address()) != 0xE8) {
            spdlog::error("BipedHooks: expected E8 at the worn-pass call site (+0x{:X}), found {:02X}; injection not installed.",
                          callOffset, *reinterpret_cast<std::uint8_t*>(site.address()));
            return;
        }

        // The engine worn-pass visitor's vtable, for the pass gate
        g_wornVisitorVtbl = REL::RelocationID(241890, 195851).address();

        g_origVisitWorn = reinterpret_cast<VisitWorn_t>(
            SKSE::GetTrampoline().write_call<5>(site.address(), HandleWornPass));
        injectionOk_ = true;
        spdlog::info("BipedHooks: injection hook installed at SE 24231+0x81 / AE 24725+0x1EF (register-free thunk).");
    }

    void BipedHooks::InstallWornMaskShim() {
        const auto callOffset = VersionCheck::WornMaskCallOffset();
        if (callOffset == 0) {
            spdlog::error("BipedHooks: no worn-mask call site on this runtime; mask shim not "
                          "installed.");
            return;
        }
        const REL::Relocation<std::uintptr_t> site{ REL::RelocationID(24220, 24724), callOffset };
        if (*reinterpret_cast<std::uint8_t*>(site.address()) != 0xE8) {
            spdlog::error("BipedHooks: expected E8 at the worn-mask call site (+0x{:X}), found {:02X}; mask shim not installed.",
                          callOffset, *reinterpret_cast<std::uint8_t*>(site.address()));
            return;
        }
        g_origGetWornMask = reinterpret_cast<GetWornMask_t>(
            SKSE::GetTrampoline().write_call<5>(site.address(), GetWornMaskThunk));
        maskShimOk_ = true;
        spdlog::info("BipedHooks: worn-mask shim installed at the 24220/24724 call site.");
    }

    void BipedHooks::Install() {
        InstallInjection();
        InstallWornMaskShim();
    }

    bool BipedHooks::AllInstalled() { return injectionOk_ && maskShimOk_; }

    std::uint32_t BipedHooks::StyledCoverage(RE::Actor* a_actor) noexcept {
        const auto cov = RenderedCoverageFor(a_actor);
        return cov ? cov->styled : 0u;
    }

    std::uint64_t BipedHooks::PlayerWornPassCount() {
        return g_playerWornPass.load(std::memory_order_relaxed);
    }
}  // namespace OS
