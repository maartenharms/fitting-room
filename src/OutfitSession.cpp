#include "OutfitSession.h"

#if defined(FR_BODY_STUDIO)
#include "BodyMeshPath.h"      // BuiltBodyMeshKey: which body is actually worn
#include "BodyMorphPlan.h"     // BuildPushUpMorphPlan, the per-family recipe
#include "BodyPresetStore.h"
#include "BodySlideCatalog.h"  // FamilyForMesh, the runtime half of the recipe
#include "RaceMenuMorphApi.h"  // ApplyPushUp, and its own morph key
#include "BodyStudioProof.h"
#include "DefaultBody.h"
#endif

#include "BipedPost.h"
#include "CbpcArmorClass.h"  // The shown chest class rides the worn form
#include "DefaultLook.h"
#include "HairColor.h"
#include "HairStyle.h"
#include "HeadPart.h"
#include "HeadPartLadder.h"  // the precedence, pure and pinned
#include "NpcHair.h"
#include "NpcHairPlan.h"
#include "NpcIdentity.h"
#include "ObodyApi.h"
#include "Overlay1P.h"         // PaintPlayerThirdPerson, the reconcile's own clone build
#include "OverlayReconcile.h"  // CountPlayerBodyClones
#include "PresetPreviewPolicy.h"
#include "ProfileApply.h"  // InFlight: the close-path re-assert stands down mid-apply
#include "REAugments.h"
#include "RefreshGate.h"
#include "SceneGuard.h"
#include "Settings.h"
#include "StyleRef.h"
#include "UndressMask.h"  // the stripped-slot mask EffectiveLocked applies last

#include <atomic>
#include <chrono>
#include <thread>

namespace OS {
    namespace {
        const Outfit kEmptyOutfit{};

        RE::TESBoundObject* ResolveWeaponStyleForm(WeaponClass a_class, const StyleRefKey& a_key) {
            const bool isAmmo = a_class == WeaponClass::Arrows || a_class == WeaponClass::Bolts;
            return isAmmo ? static_cast<RE::TESBoundObject*>(StyleRef::ResolveAmmo(a_key))
                          : static_cast<RE::TESBoundObject*>(StyleRef::ResolveWeapon(a_key));
        }

        std::uint32_t ResolveBaseFormID(const NpcKey& a_key) {
            if (a_key.modName.empty()) {
                return 0;
            }
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) {
                return 0;
            }
            auto* npc = dh->LookupForm<RE::TESNPC>(a_key.localFormID, a_key.modName);
            return npc ? npc->GetFormID() : 0;
        }

        struct TargetClass {
            bool                  isPlayer{ true };
            std::uint32_t         baseFormID{ 0 };
            std::optional<NpcKey> key;
        };

        TargetClass ClassifyTarget(RE::ActorHandle a_handle) {
            TargetClass tc;
            auto        ptr   = a_handle.get();
            RE::Actor*  actor = ptr.get();
            auto*       player = RE::PlayerCharacter::GetSingleton();
            if (!actor) {
                tc.isPlayer = false;  // unresolvable -> inert
                return tc;
            }
            if (player && actor == player) {
                return tc;  // isPlayer already true
            }
            tc.isPlayer = false;
            if (auto* base = actor->GetActorBase()) {
                tc.baseFormID = base->GetFormID();
                tc.key = NpcKeyFor(base);
            }
            return tc;
        }

        std::pair<bool, bool> ResolveRung(RE::Actor* a_actor, HeadPart::Kind a_kind,
                                          const StyleRefKey& a_key,
                                          RE::BGSHeadPart*& a_out, bool a_quiet) {
            a_out = nullptr;
            if (a_key.Empty()) {
                return { false, false };  // names nothing
            }
            auto* const dh = RE::TESDataHandler::GetSingleton();
            auto* const part =
                dh ? dh->LookupForm<RE::BGSHeadPart>(a_key.localFormID, a_key.modName)
                   : nullptr;
            if (!part) {
                if (!a_quiet) {
                    spdlog::warn("HeadPart: {} '{}'|{:06X} no longer resolves; leaving "
                                 "the current one alone.",
                                 HeadPart::KindName(a_kind), a_key.modName,
                                 a_key.localFormID);
                }
                return { false, false };
            }
            a_out = part;
            return { true, HeadPart::IsValidFor(a_actor, a_kind, part) };
        }

        void PushPlayerHairColor(const Outfit* a_outfit) {
            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }
            HairColor::Push(player, a_outfit);

            const auto hairDefault = DefaultLook::For(player, DefaultLook::Part::kHair);
            RE::BGSHeadPart* outfitHair  = nullptr;
            RE::BGSHeadPart* defaultHair = nullptr;
            const auto [oNames, oUsable] =
                ResolveRung(player, HeadPart::Kind::kHair,
                            a_outfit ? a_outfit->hairStyle : StyleRefKey{}, outfitHair,
                            false);
            const auto [dNames, dUsable] =
                ResolveRung(player, HeadPart::Kind::kHair, hairDefault, defaultHair, false);

            const auto verdict =
                HeadPartLadder::Choose({ oNames, oUsable, dNames, dUsable });

            if (verdict.defaultPassedOver) {
                const auto why =
                    HeadPart::WhyNotFor(player, HeadPart::Kind::kHair, defaultHair);
                spdlog::debug(
                    "HeadPart: the character's default hair isn't offered to them now ({}), so they wear their own. "
                    "It's kept for if they change back",
                    why ? HeadPartPlan::ReasonName(*why) : "unreadable character");
            }

            switch (verdict.wear) {
                case HeadPartLadder::Wear::kOutfit:
                    HairStyle::Apply(player, outfitHair);
                    break;
                case HeadPartLadder::Wear::kDefault:
                    HairStyle::Apply(player, defaultHair);
                    break;
                case HeadPartLadder::Wear::kOwn:
                    HairStyle::Restore(player);
                    break;
            }
        }

        void PushPlayerHeadParts(const Outfit* a_outfit) {
            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }
            const auto push = [&](HeadPart::Kind a_kind, const StyleRefKey& a_outfitKey) {
                const auto defaultKey =
                    DefaultLook::For(player, DefaultLook::PartFor(a_kind));
                RE::BGSHeadPart* outfitPart  = nullptr;
                RE::BGSHeadPart* defaultPart = nullptr;
                const auto [oNames, oUsable] =
                    ResolveRung(player, a_kind, a_outfitKey, outfitPart, false);
                const auto [dNames, dUsable] =
                    ResolveRung(player, a_kind, defaultKey, defaultPart, false);

                const auto verdict = HeadPartLadder::Choose(
                    { oNames, oUsable, dNames, dUsable });

                if (verdict.defaultPassedOver) {
                    const auto why = HeadPart::WhyNotFor(player, a_kind, defaultPart);
                    spdlog::debug(
                        "HeadPart: the character's default {} isn't offered to them now ({}), so they wear their own. "
                        "It's kept for if they change back",
                        HeadPart::KindName(a_kind),
                        why ? HeadPartPlan::ReasonName(*why) : "unreadable character");
                }

                switch (verdict.wear) {
                    case HeadPartLadder::Wear::kOutfit:
                        HeadPart::Apply(player, a_kind, outfitPart);
                        return;
                    case HeadPartLadder::Wear::kDefault:
                        HeadPart::Apply(player, a_kind, defaultPart);
                        return;
                    case HeadPartLadder::Wear::kOwn:
                        HeadPart::Restore(player, a_kind);
                        return;
                }
            };
            push(HeadPart::Kind::kEyes, a_outfit ? a_outfit->eyes : StyleRefKey{});
            push(HeadPart::Kind::kBrows, a_outfit ? a_outfit->brows : StyleRefKey{});
            push(HeadPart::Kind::kFacialHair,
                 a_outfit ? a_outfit->facialHair : StyleRefKey{});

            for (const auto& slot : HeadPart::DiscoveredSlots()) {
                auto* const dh = RE::TESDataHandler::GetSingleton();
                const auto  resolve = [&](const StyleRefKey& a_key) {
                    return !a_key.Empty() && dh
                               ? dh->LookupForm<RE::BGSHeadPart>(a_key.localFormID,
                                                                 a_key.modName)
                               : nullptr;
                };
                const auto key =
                    a_outfit ? a_outfit->CustomHeadPart(slot.type) : StyleRefKey{};
                if (!key.Empty()) {
                    auto* const part = resolve(key);
                    if (!part) {
                        spdlog::warn("HeadPart: {} '{}'|{:06X} no longer resolves; leaving "
                                     "the current one alone.",
                                     slot.label, key.modName, key.localFormID);
                        continue;
                    }
                    if (const auto why = HeadPart::WhyNotForSlot(player, slot.type, part);
                        !why || *why != HeadPartPlan::Reject::kNone) {
                        spdlog::debug(
                            "HeadPart: this outfit's {} isn't offered to this character ({}), so it's skipped and "
                            "kept",
                                     slot.label,
                                     why ? HeadPartPlan::ReasonName(*why)
                                         : "unreadable character");
                        continue;
                    }
                    HeadPart::ApplySlot(player, slot.type, part);
                    continue;
                }

                const auto pinned = DefaultLook::ForSlot(player, slot.type);
                auto* const pinnedPart = resolve(pinned);
                if (!pinnedPart) {
                    if (!pinned.Empty()) {
                        spdlog::warn("HeadPart: this character's pinned {} '{}'|{:06X} no "
                                     "longer resolves; they wear their own.",
                                     slot.label, pinned.modName, pinned.localFormID);
                    }
                    HeadPart::RestoreSlot(player, slot.type);
                    continue;
                }
                if (const auto why = HeadPart::WhyNotForSlot(player, slot.type, pinnedPart);
                    !why || *why != HeadPartPlan::Reject::kNone) {
                    spdlog::debug(
                        "HeadPart: this character's pinned {} isn't offered to them now ({}), so they wear their own. "
                        "It's kept for if they change back",
                                 slot.label,
                                 why ? HeadPartPlan::ReasonName(*why)
                                     : "unreadable character");
                    HeadPart::RestoreSlot(player, slot.type);
                    continue;
                }
                HeadPart::ApplySlot(player, slot.type, pinnedPart);
            }
        }

        void PushPlayerLook(const Outfit* a_outfit) {
            PushPlayerHairColor(a_outfit);
            PushPlayerHeadParts(a_outfit);
        }

        void PushNpcHairColor(RE::Actor* a_actor) {
            if (!a_actor) {
                return;
            }
            auto&      session = OutfitSession::GetSingleton();
            const auto st      = session.HairStateForNpc(a_actor);
            if (!st.manages) {
                return;  // not Fitting Room's actor, or the player: touch nothing
            }

            if (st.baselineCaptured) {
                HairColor::CapturedColor seed;
                seed.captured    = true;
                seed.modName     = st.baselineMod;
                seed.localFormID = st.baselineLocalID;
                HairColor::SeedCaptured(a_actor, seed);
            }

            HairColor::Push(a_actor, st.outfit ? &*st.outfit : nullptr);

            const auto captured = HairColor::CapturedFor(a_actor);
            if (captured.captured) {
                session.CaptureNpcHairBaseline(st.key, captured.modName,
                                               captured.localFormID);
            } else {
                session.ForgetNpcHairBaseline(st.key);
            }
        }

        void PushNpcHeadPart(RE::Actor* a_actor, HeadPart::Kind a_kind) {
            if (!a_actor || !NpcHair::Handles(a_kind)) {
                return;
            }
            const auto st = OutfitSession::GetSingleton().HairStateForNpc(a_actor);

            NpcHairPlan::Want want;
            RE::BGSHeadPart*  part = nullptr;
            StyleRefKey key;
            if (st.outfit) {
                key = a_kind == HeadPart::Kind::kFacialHair ? st.outfit->facialHair
                                                             : st.outfit->hairStyle;
            }
            if (key.Empty()) {
                key = DefaultLook::For(a_actor, DefaultLook::PartFor(a_kind));
            }
            if (!key.Empty()) {
                want.empty = false;
                if (auto* const dh = RE::TESDataHandler::GetSingleton()) {
                    part = dh->LookupForm<RE::BGSHeadPart>(key.localFormID, key.modName);
                }
                want.resolved = part != nullptr;
                if (part) {
                    want.formID      = part->GetFormID();
                    want.unsupported = NpcHair::IsUnsupported(part);
                } else {
                    spdlog::debug("NpcHair: {} '{}'|{:06X} no longer resolves; leaving hers "
                                  "alone.",
                                  HeadPart::KindName(a_kind), key.modName, key.localFormID);
                }
            }

            auto* const current = NpcHair::AppliedTo(a_actor, a_kind);
            switch (NpcHairPlan::Plan(st.manages, want,
                                      current ? current->GetFormID() : 0u)) {
                case NpcHairPlan::Action::kApply:
                    NpcHair::Apply(a_actor, part);
                    break;
                case NpcHairPlan::Action::kRestore:
                    NpcHair::Restore(a_actor, a_kind);
                    break;
                case NpcHairPlan::Action::kNone:
                    break;
            }
        }

        void PushNpcHairStyle(RE::Actor* a_actor) {
            PushNpcHeadPart(a_actor, HeadPart::Kind::kHair);
        }

        void PushNpcFacialHair(RE::Actor* a_actor) {
            PushNpcHeadPart(a_actor, HeadPart::Kind::kFacialHair);
        }

        std::atomic<bool>                 g_playerRefreshQueued{ false };
        std::atomic<bool>                 g_playerBodyApplyQueued{ false };
        RefreshGate::BlockingCooldown     g_blockingCooldown;

        void QueuePlayerPreviewEquipmentShow() {
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                BipedPost::QueueObjectNodeShow(
                    player->GetHandle(), PresetPreviewPolicy::kSuppressedBipedObjects);
            }
        }

        double SteadySeconds() {
            using Seconds = std::chrono::duration<double>;
            return Seconds(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        bool PlayerIsBlocking() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return false;
            }
            auto* state = player->AsActorState();
            return player->IsBlocking() || (state && state->actorState2.wantBlocking);
        }

        void SubstituteDefaultBody(OutfitSession::BodyDisplay& a_body, RE::Actor* a_actor) {
#if defined(FR_BODY_STUDIO)
            if (!a_actor || !a_body.preset.empty() || !a_body.customPresetId.empty()) {
                return;
            }
            if (!a_body.drives && !a_body.restoreBaseline) {
                return;  // a scene or a suspension: leave the body alone entirely
            }
            const auto def = OS::DefaultBody::For(a_actor);
            if (def.Empty()) {
                return;
            }
            a_body.preset         = def.installed;
            a_body.customPresetId = def.customId;
            a_body.drives         = true;
            a_body.restoreBaseline = false;
#else
            (void)a_body;
            (void)a_actor;
#endif
        }

        void ApplyPushUpFor(RE::Actor* a_actor, PushUpMode a_mode) {
            if (!a_actor || !RaceMenuMorphApi::Available()) {
                return;
            }
            std::vector<RaceMenuMorphApi::MorphValue> plan;
            auto                                     family = BodyFamily::kUnknown;
            if (a_mode != PushUpMode::kNone) {
                if (auto snap = BodySlideCatalog::GetSingleton().Snapshot()) {
                    family = snap->FamilyForMesh(BuiltBodyMeshKey(a_actor));
                }
                for (const auto& m : BuildPushUpMorphPlan(family, a_mode)) {
                    plan.push_back({ m.name, m.value });
                }
            }
            if (plan.empty() && !RaceMenuMorphApi::HasPushUp(a_actor)) {
                if (a_mode != PushUpMode::kNone) {
                    spdlog::warn("PushUp: mode {} was asked for on family {} and the "
                                 "recipe came back empty, so nothing is written.",
                                 static_cast<int>(a_mode), static_cast<int>(family));
                }
                return;
            }
            const auto result = RaceMenuMorphApi::ApplyPushUp(a_actor, plan);
            spdlog::debug("PushUp: {} morph(s) written for mode {} on family {} "
                          "(available={} loaded={} refreshed={}).",
                          plan.size(), static_cast<int>(a_mode),
                          static_cast<int>(family), result.available,
                          result.actorLoaded, result.refreshed);
            RaceMenuMorphApi::ArmPushUpProbe(a_actor, plan.size());
        }

        void ApplyPlayerBodyState() {
            try {
                auto body = OutfitSession::GetSingleton().DisplayBody();
                SubstituteDefaultBody(body, RE::PlayerCharacter::GetSingleton());
                if (body.drives) {
#if defined(FR_BODY_STUDIO)
                    BodyStudioProof::ORefitPolicy policy{
                        static_cast<int>(body.orefit), body.torsoStyleMask,
                        body.torsoHideMask
                    };
                    if (!body.customPresetId.empty()) {
                        if (auto preset = BodyPresetStore::GetSingleton().Find(
                                body.customPresetId)) {
                            BodyStudioProof::QueueCustomPreset(
                                RE::PlayerCharacter::GetSingleton(), std::move(*preset), policy);
                        } else {
                            spdlog::warn("Body Studio: outfit references missing custom preset '{}'.",
                                         body.customPresetId);
                            auto* player = RE::PlayerCharacter::GetSingleton();
                            if (BodyStudioProof::Snapshot(player).activeCustom) {
                                BodyStudioProof::QueueBaseline(player, {}, policy);
                            } else {
                                ObodyApi::ApplyOutfitBody(
                                    player, {}, static_cast<int>(body.orefit),
                                    body.torsoStyleMask, body.torsoHideMask);
                            }
                        }
                    } else if (!body.preset.empty()) {
                        BodyStudioProof::QueueInstalled(
                            RE::PlayerCharacter::GetSingleton(), body.preset, policy);
                    } else if (BodyStudioProof::Snapshot(
                                   RE::PlayerCharacter::GetSingleton()).activeCustom) {
                        BodyStudioProof::QueueBaseline(
                            RE::PlayerCharacter::GetSingleton(), {}, policy);
                    } else {
                        ObodyApi::ApplyOutfitBody(
                            RE::PlayerCharacter::GetSingleton(), {},
                            static_cast<int>(body.orefit), body.torsoStyleMask,
                            body.torsoHideMask);
                    }
#else
                    ObodyApi::ApplyOutfitBody(RE::PlayerCharacter::GetSingleton(), body.preset,
                                              static_cast<int>(body.orefit),
                                              body.torsoStyleMask, body.torsoHideMask);
#endif
                } else if (body.restoreBaseline) {
                    ObodyApi::ApplyOutfitBody(
                        RE::PlayerCharacter::GetSingleton(), {},
                        static_cast<int>(ORefitMode::kDefault), 0, 0);
                } else {
                    ObodyApi::ReleaseOutfitORefit(RE::PlayerCharacter::GetSingleton());
                }
                // Follows body.drives, so leaving an outfit takes the lift off
                // with the rest of the body it was part of.
                ApplyPushUpFor(RE::PlayerCharacter::GetSingleton(),
                               body.drives ? body.pushUp : PushUpMode::kNone);
            } catch (const std::exception& e) {
                spdlog::error("ApplyPlayerBodyState threw: {}", e.what());
            } catch (...) {
                spdlog::error("ApplyPlayerBodyState threw a non-standard exception.");
            }
        }

        void QueuePlayerBodyStateAfterRefresh() {
            if (g_playerBodyApplyQueued.exchange(true, std::memory_order_acq_rel)) {
                return;
            }
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] {
                    g_playerBodyApplyQueued.store(false, std::memory_order_release);
                    ApplyPlayerBodyState();
                });
            } else {
                g_playerBodyApplyQueued.store(false, std::memory_order_release);
                ApplyPlayerBodyState();
            }
        }

        void ApplyNpcBodyState(RE::ActorHandle a_actor) {
            try {
                auto       ptr   = a_actor.get();
                RE::Actor* actor = ptr.get();
                if (!actor) {
                    return;
                }
                auto& session = OutfitSession::GetSingleton();
                auto  body    = session.DisplayBodyForNpc(actor);
                SubstituteDefaultBody(body, actor);
                if (body.drives) {
                    if ((!body.preset.empty() || !body.customPresetId.empty()) &&
                        !body.baselineCaptured) {
                        ObodyApi::EnsureProcessed(actor);
                        body.baseline = ObodyApi::AssignedPreset(actor);
                        body.baselineCaptured = true;
                        session.CaptureNpcBodyBaseline(body.key, body.baseline);
                        spdlog::info(
                            "OBody: captured follower baseline '{}' for {}|{:06X}.",
                            body.baseline.empty() ? "(none)" : body.baseline,
                            body.key.modName, body.key.localFormID);
                    }
#if defined(FR_BODY_STUDIO)
                    BodyStudioProof::ORefitPolicy policy{
                        static_cast<int>(body.orefit), body.torsoStyleMask,
                        body.torsoHideMask
                    };
                    if (!body.customPresetId.empty()) {
                        if (auto preset = BodyPresetStore::GetSingleton().Find(
                                body.customPresetId)) {
                            BodyStudioProof::QueueCustomPreset(actor, std::move(*preset), policy);
                        } else {
                            spdlog::warn("Body Studio: follower outfit references missing custom preset '{}'.",
                                         body.customPresetId);
                            if (BodyStudioProof::Snapshot(actor).activeCustom) {
                                BodyStudioProof::QueueBaseline(
                                    actor, { body.baseline, body.baselineCaptured }, policy);
                            } else {
                                ObodyApi::ApplyNpcOutfitBody(
                                    actor, {}, static_cast<int>(body.orefit),
                                    body.torsoStyleMask, body.torsoHideMask,
                                    body.baseline, body.baselineCaptured);
                            }
                        }
                    } else if (!body.preset.empty()) {
                        BodyStudioProof::QueueInstalled(actor, body.preset, policy);
                    } else if (BodyStudioProof::Snapshot(actor).activeCustom) {
                        BodyStudioProof::QueueBaseline(
                            actor, { body.baseline, body.baselineCaptured }, policy);
                    } else {
                        ObodyApi::ApplyNpcOutfitBody(
                            actor, {}, static_cast<int>(body.orefit),
                            body.torsoStyleMask, body.torsoHideMask,
                            body.baseline, body.baselineCaptured);
                    }
#else
                    ObodyApi::ApplyNpcOutfitBody(
                        actor, body.preset, static_cast<int>(body.orefit),
                        body.torsoStyleMask, body.torsoHideMask,
                        body.baseline, body.baselineCaptured);
#endif
                } else {
                    ObodyApi::ReleaseOutfitORefit(actor);
                }
                ApplyPushUpFor(actor, body.drives ? body.pushUp : PushUpMode::kNone);
            } catch (const std::exception& e) {
                spdlog::error("ApplyNpcBodyState threw: {}", e.what());
            } catch (...) {
                spdlog::error("ApplyNpcBodyState threw a non-standard exception.");
            }
        }

        void QueueNpcBodyStateAfterRefresh(RE::ActorHandle a_actor) {
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([a_actor] { ApplyNpcBodyState(a_actor); });
            } else {
                ApplyNpcBodyState(a_actor);
            }
        }

        void ApplyPlayerRefresh() {
            try {
                REAug::RefreshPlayer(Settings::GetSingleton().sceneKick);
                QueuePlayerBodyStateAfterRefresh();
                CbpcArmorClass::AssertPlayer();
            } catch (const std::exception& e) {
                spdlog::error("RefreshPlayer threw: {}", e.what());
            } catch (...) {
                spdlog::error("RefreshPlayer threw a non-standard exception.");
            }
        }

        std::atomic<int>    g_blockWaitChecks{ 0 };
        std::atomic<double> g_blockWaitBegan{ 0.0 };

        void RunPlayerRefreshWhenSafe() {
            if (!g_blockingCooldown.Ready(PlayerIsBlocking(), SteadySeconds())) {
                auto* const task = SKSE::GetTaskInterface();
                if (!task) {
                    g_playerRefreshQueued.store(false, std::memory_order_release);
                    return;
                }
                if (g_blockWaitChecks.fetch_add(1, std::memory_order_acq_rel) == 0) {
                    g_blockWaitBegan.store(SteadySeconds(), std::memory_order_release);
                    spdlog::info("RefreshPlayer: held while the player blocks; looking "
                                 "again every 100 ms and the game keeps running.");
                }
                std::thread([task] {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    task->AddTask(RunPlayerRefreshWhenSafe);
                }).detach();
                return;
            }

            g_playerRefreshQueued.store(false, std::memory_order_release);
            if (const int checks = g_blockWaitChecks.exchange(0, std::memory_order_acq_rel)) {
                spdlog::info("RefreshPlayer: released after the block, {} look(s) over {:.1f} s.",
                             checks,
                             SteadySeconds() - g_blockWaitBegan.load(std::memory_order_acquire));
            }
            ApplyPlayerRefresh();
        }
    }  // namespace

    OutfitSession& OutfitSession::GetSingleton() {
        static OutfitSession instance;
        return instance;
    }

    const Outfit* OutfitSession::EffectiveLocked() const {
        if (SceneGuard::Active()) {
            return nullptr;
        }
        if (suspended_) {
            return nullptr;
        }
        if (playerMannequin_) {
            return &*playerMannequin_;
        }

        const Outfit* base =
            (staged_ && stagedForPlayer_) ? &*staged_ : library_.Active();

        if (!ruleOverlay_.empty()) {
            composed_ = Rules::Compose(base ? *base : kEmptyOutfit, ruleOverlay_);
            base      = &composed_;
        }

        const bool editingPlayer = staged_ && stagedForPlayer_;
        if (base && !editingPlayer && Undress::Touches(*base, strippedMask_)) {
            undressed_ = Undress::Apply(*base, strippedMask_);
            return &undressed_;
        }
        return base;
    }

    OutfitSession::BodyDisplay OutfitSession::DisplayBody() const {
        std::scoped_lock l(lock_);
        BodyDisplay      d;
        if (const auto* o = EffectiveLocked()) {
            d.preset = o->obodyPreset;
            d.customPresetId = o->customBodyPresetId;
            d.orefit = o->orefit;
            d.pushUp = o->pushUp;
            const auto display = ComputeDisplaySet(*o, blocklist_);
            d.torsoStyleMask   = display.styleMask & kORefitTorsoMask;
            d.torsoHideMask    = display.hideMask & kORefitTorsoMask;
            d.drives = true;
        } else if (!SceneGuard::Active() && !suspended_) {
            d.restoreBaseline = true;
        }
        return d;
    }

    OutfitSession::NpcBodyDisplay OutfitSession::DisplayBodyForNpc(
        RE::Actor* a_actor) const {
        NpcBodyDisplay d;
        const auto     tc = ClassifyTarget(a_actor ? a_actor->GetHandle()
                                                   : RE::ActorHandle{});
        if (tc.isPlayer || !tc.key || tc.baseFormID == 0) {
            return d;
        }
        d.key = *tc.key;
        std::scoped_lock l(lock_);
        if (SceneGuard::Active() || suspendedActors_.contains(tc.baseFormID)) {
            return d;
        }
        const auto it = npcAssignments_.find(*tc.key);
        if (it != npcAssignments_.end()) {
            d.baseline         = it->second.obodyBaseline;
            d.baselineCaptured = it->second.obodyBaselineCaptured;
        }
        const Outfit* outfit = nullptr;
        if (NpcResolve::StagedTargetMatches(staged_.has_value(), stagedForPlayer_,
                                            stagedBaseFormID_, tc.baseFormID)) {
            outfit = &*staged_;
        } else if (it != npcAssignments_.end()) {
            outfit = it->second.library.Active();
        }
        if (outfit) {
            d.preset = outfit->obodyPreset;
            d.customPresetId = outfit->customBodyPresetId;
            d.orefit = outfit->orefit;
            d.pushUp = outfit->pushUp;
            const auto display = ComputeDisplaySet(*outfit, blocklist_);
            d.torsoStyleMask   = display.styleMask & kORefitTorsoMask;
            d.torsoHideMask    = display.hideMask & kORefitTorsoMask;
            d.drives           = true;
        } else if (d.baselineCaptured) {
            // Base gear after a body-setting outfit must restore the
            // follower's captured OBody assignment exactly once per refresh.
            d.drives = true;
        }
        return d;
    }

    void OutfitSession::CaptureNpcBodyBaseline(
        const NpcKey& a_key, std::string a_preset) {
        std::scoped_lock l(lock_);
        auto&            rec = npcAssignments_[a_key];
        if (!rec.obodyBaselineCaptured) {
            rec.obodyBaseline         = std::move(a_preset);
            rec.obodyBaselineCaptured = true;
        }
    }

    OutfitSession::NpcHairState OutfitSession::HairStateForNpc(RE::Actor* a_actor) const {
        NpcHairState s;
        const auto   tc = ClassifyTarget(a_actor ? a_actor->GetHandle()
                                                 : RE::ActorHandle{});
        if (tc.isPlayer || !tc.key || tc.baseFormID == 0) {
            return s;
        }
        s.key = *tc.key;
        std::scoped_lock l(lock_);
        const auto       it = npcAssignments_.find(*tc.key);
        if (it != npcAssignments_.end()) {
            s.baselineMod      = it->second.hairBaselineMod;
            s.baselineLocalID  = it->second.hairBaselineLocalID;
            s.baselineCaptured = it->second.hairBaselineCaptured;
        }

        const bool stagedHere = NpcResolve::StagedTargetMatches(
            staged_.has_value(), stagedForPlayer_, stagedBaseFormID_, tc.baseFormID);
        const bool assigned   = it != npcAssignments_.end();

        s.manages = assigned || stagedHere;
        if (stagedHere) {
            s.outfit = *staged_;
        } else if (assigned) {
            if (const auto* o = it->second.library.Active()) {
                s.outfit = *o;
            }
        }
        return s;
    }

    void OutfitSession::CaptureNpcHairBaseline(
        const NpcKey& a_key, std::string a_mod, std::uint32_t a_localFormID) {
        std::scoped_lock l(lock_);
        auto&            rec = npcAssignments_[a_key];
        if (!rec.hairBaselineCaptured) {
            rec.hairBaselineMod      = std::move(a_mod);
            rec.hairBaselineLocalID  = a_localFormID;
            rec.hairBaselineCaptured = true;
        }
    }

    void OutfitSession::ForgetNpcHairBaseline(const NpcKey& a_key) {
        std::scoped_lock l(lock_);
        const auto it = npcAssignments_.find(a_key);
        if (it == npcAssignments_.end()) {
            return;
        }
        it->second.hairBaselineMod.clear();
        it->second.hairBaselineLocalID  = 0;
        it->second.hairBaselineCaptured = false;
    }

    void OutfitSession::RecomputeWeaponStylingLocked() {
        const Outfit* o = suspended_ ? nullptr
                                     : playerMannequin_ ? &*playerMannequin_
                                     : (staged_ && stagedForPlayer_) ? &*staged_
                                                                     : library_.Active();
        anyWeaponStyling_.store(o && AnyWeaponEntry(*o), std::memory_order_release);
    }

    OutfitSession::WeaponDisplayEntry OutfitSession::WeaponDisplayFor(
        WeaponClass a_class, WeaponHand a_hand) const {
        SlotEntry entry;
        {
            std::scoped_lock l(lock_);
            const auto*      o = EffectiveLocked();
            if (!o) {
                return {};  // suspended, mid-scene, or no outfit at all
            }
            entry = o->ResolvedWeaponEntryFor(a_class, a_hand);
        }
        // Resolved outside the lock, as VisitStyles does: StyleRef goes through the data handler
        if (entry.kind != SlotEntry::Kind::kStyle) {
            return { entry.kind, nullptr };  // kPassthrough / kHide need no form
        }
        RE::TESBoundObject* form = ResolveWeaponStyleForm(a_class, entry.style);
        if (!form) {
            spdlog::debug("weapon class {}: '{}'|{:06X} unresolved (plugin missing?)",
                          ClassJsonName(a_class), entry.style.modName, entry.style.localFormID);
            return {};  // inert style -> passthrough: show the real weapon
        }
        return { SlotEntry::Kind::kStyle, form };
    }

    bool OutfitSession::IsActive() const {
        std::scoped_lock l(lock_);
        return EffectiveLocked() != nullptr;
    }

    std::optional<Outfit> OutfitSession::ActiveOutfitFor(RE::Actor* a_actor) const {
        auto* const player = RE::PlayerCharacter::GetSingleton();
        if (!a_actor || !player) {
            return std::nullopt;
        }
        if (a_actor != player) {
            return ActiveOutfitForNpc(a_actor);
        }
        std::scoped_lock l(lock_);
        const auto* o = EffectiveLocked();
        return o ? std::optional<Outfit>{ *o } : std::nullopt;
    }

    std::optional<Outfit> OutfitSession::ActiveOutfitForNpc(RE::Actor* a_actor) const {
        // Engine reads before the lock, matching DisplayBodyForNpc
        const auto tc = ClassifyTarget(a_actor->GetHandle());
        if (tc.isPlayer || !tc.key || tc.baseFormID == 0) {
            return std::nullopt;
        }
        std::scoped_lock l(lock_);
        if (SceneGuard::Active()) {
            return std::nullopt;
        }
        const auto          it = npcAssignments_.find(*tc.key);
        const Outfit* const active =
            it != npcAssignments_.end() ? it->second.library.Active() : nullptr;
        const bool suspended = suspendedActors_.contains(tc.baseFormID);
        const bool stagedHere = NpcResolve::StagedTargetMatches(
            staged_.has_value(), stagedForPlayer_, stagedBaseFormID_, tc.baseFormID);
        switch (NpcResolve::SelectNpcSource(suspended, stagedHere, active != nullptr)) {
            case NpcResolve::NpcSource::kStagedOverride:
                return std::optional<Outfit>{ *staged_ };
            case NpcResolve::NpcSource::kAssignedActive:
                return std::optional<Outfit>{ *active };
            case NpcResolve::NpcSource::kNone:
                break;
        }
        return std::nullopt;
    }

    bool OutfitSession::DrivesPlayerHairTint() const {
        std::scoped_lock l(lock_);
        auto* const      player = RE::PlayerCharacter::GetSingleton();
        if (player && DefaultLook::HasHairColour(player)) {
            return true;
        }
        const auto* o = EffectiveLocked();
        return o && o->hairTint.set;
    }

    void OutfitSession::PushPlayerLookFor(const Outfit* a_outfit) {
        PushPlayerLook(a_outfit);
    }

    void OutfitSession::ReassertPlayerHairColor(bool a_atLoadBoundary) {
        if (!Settings::GetSingleton().keepColoursAfterRebuild) {
            static std::atomic<bool> said{ false };
            if (!said.exchange(true)) {
                spdlog::debug("HairColor reassert: off for this session, as [Compat] bKeepColoursAfterRebuild is off");
            }
            return;
        }
        std::optional<Outfit> effective;
        bool        haveOutfit = false;
        std::string outfitName;
        {
            std::scoped_lock l(lock_);
            const auto*      o = EffectiveLocked();
            if (o) {
                haveOutfit = true;
                outfitName = o->name;
            }
            if (o) {
                effective = *o;
            }
        }
        auto* const player       = RE::PlayerCharacter::GetSingleton();
        const bool  outfitTints  = effective && effective->hairTint.set;
        const HairTint defaulted = player ? DefaultLook::HairColour(player) : HairTint{};
        if (!outfitTints && !defaulted.set) {
            if (a_atLoadBoundary && player &&
                HairColor::RestoreIfStillOurs(player)) {
                RequestRefresh();  // repaint the restored colour onto the hair
                return;
            }
            if (haveOutfit) {
                spdlog::debug(
                    "HairColor reassert: outfit '{}' and this character's default name no hair colour, so nothing to "
                    "put back",
                             outfitName);
            } else {
                spdlog::debug("HairColor reassert: no outfit and no default hair colour, so nothing to put back");
            }
            return;
        }
        if (outfitTints) {
            spdlog::debug("HairColor reassert: outfit '{}' carries ({},{},{}); pushing it.",
                         outfitName, effective->hairTint.r, effective->hairTint.g,
                         effective->hairTint.b);
        } else {
            spdlog::debug("HairColor reassert: outfit '{}' names no hair colour, so this "
                         "character's default ({},{},{}) is what gets pushed.",
                         haveOutfit ? outfitName : "(none)", defaulted.r, defaulted.g,
                         defaulted.b);
        }
        PushPlayerHairColor(effective ? &*effective : nullptr);
        RequestRefresh();
    }

    bool OutfitSession::DrivesPlayerHeadParts() const {
        std::scoped_lock l(lock_);
        auto* const      player = RE::PlayerCharacter::GetSingleton();
        if (player) {
            for (const auto part : { DefaultLook::Part::kEyes, DefaultLook::Part::kBrows,
                                     DefaultLook::Part::kFacialHair }) {
                if (DefaultLook::Has(player, part)) {
                    return true;
                }
            }
        }
        const auto* o = EffectiveLocked();
        return o && (!o->eyes.Empty() || !o->brows.Empty() || !o->facialHair.Empty());
    }

    void OutfitSession::StandDownPlayerHeadParts() {
        auto* const player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }
        HeadPart::Restore(player, HeadPart::Kind::kEyes);
        HeadPart::Restore(player, HeadPart::Kind::kBrows);
        HeadPart::Restore(player, HeadPart::Kind::kFacialHair);
        spdlog::debug("HeadPart: stood down for the character editor; the player's own "
                     "eyes and brows are back and the capture is dropped.");
    }

    void OutfitSession::ReassertPlayerHeadParts() {
        if (!Settings::GetSingleton().reassertAppearance) {
            static std::atomic<bool> said{ false };
            if (!said.exchange(true)) {
                spdlog::info("HeadParts reassert: off for this session, as [Compat] bReassertAppearance is off");
            }
            return;
        }
        auto* const player = RE::PlayerCharacter::GetSingleton();
        const bool hasDefault =
            player && (!DefaultLook::For(player, DefaultLook::Part::kEyes).Empty() ||
                       !DefaultLook::For(player, DefaultLook::Part::kBrows).Empty() ||
                       !DefaultLook::For(player, DefaultLook::Part::kFacialHair).Empty());

        std::optional<Outfit> effective;
        {
            std::scoped_lock l(lock_);
            const auto*      o = EffectiveLocked();
            if (o && (!o->eyes.Empty() || !o->brows.Empty() ||
                      !o->facialHair.Empty() || hasDefault)) {
                effective = *o;
            }
        }
        if (!effective && !hasDefault) {
            return;
        }
        PushPlayerHeadParts(effective ? &*effective : nullptr);
    }

    OutfitSession::LookAuthorship OutfitSession::DefaultAuthorship() const {
        LookAuthorship out;
        auto* const   player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return out;  // every bit false, which is "no default is authoring"
        }
        std::optional<Outfit> effective;
        {
            std::scoped_lock l(lock_);
            if (const auto* o = EffectiveLocked()) {
                effective = *o;
            }
        }
        const auto authored = [&](HeadPart::Kind a_kind, const StyleRefKey& a_outfitKey) {
            RE::BGSHeadPart* outfitPart  = nullptr;
            RE::BGSHeadPart* defaultPart = nullptr;
            const auto [oNames, oUsable] =
                ResolveRung(player, a_kind, a_outfitKey, outfitPart, true);
            const auto [dNames, dUsable] =
                ResolveRung(player, a_kind,
                            DefaultLook::For(player, DefaultLook::PartFor(a_kind)),
                            defaultPart, true);
            return HeadPartLadder::Choose({ oNames, oUsable, dNames, dUsable }).wear ==
                   HeadPartLadder::Wear::kDefault;
        };
        out.hair = authored(HeadPart::Kind::kHair,
                            effective ? effective->hairStyle : StyleRefKey{});
        out.eyes = authored(HeadPart::Kind::kEyes,
                            effective ? effective->eyes : StyleRefKey{});
        out.brows = authored(HeadPart::Kind::kBrows,
                             effective ? effective->brows : StyleRefKey{});
        out.facialHair = authored(HeadPart::Kind::kFacialHair,
                                  effective ? effective->facialHair : StyleRefKey{});
        out.hairColour = !(effective && effective->hairTint.set) &&
                         DefaultLook::HairColour(player).set;
        return out;
    }

    DisplaySet OutfitSession::Display() const {
        std::scoped_lock l(lock_);
        const auto* o = EffectiveLocked();
        return o ? ComputeDisplaySet(*o, blocklist_) : DisplaySet{};
    }

    void OutfitSession::VisitStyles(
        const std::function<void(std::uint32_t, RE::TESObjectARMO*)>& a_fn) const {
        std::vector<std::pair<std::uint32_t, StyleRefKey>> snapshot;
        {
            std::scoped_lock l(lock_);
            const auto* o = EffectiveLocked();
            if (!o) {
                return;
            }
            const auto allowed = ComputeDisplaySet(*o, blocklist_).styleMask;
            o->ForEachStyle([&](std::uint32_t bit, const StyleRefKey& key) {
                if ((allowed >> bit) & 1u) {
                    snapshot.emplace_back(bit, key);
                }
            });
        }
        for (const auto& [bit, key] : snapshot) {
            if (auto* armo = StyleRef::Resolve(key)) {
                a_fn(bit, armo);
            } else {
                spdlog::debug("style bit {}: '{}'|{:06X} unresolved (plugin missing?)",
                              bit, key.modName, key.localFormID);
            }
        }
    }

    void OutfitSession::BeginStaging(const Outfit& a_from) {
        RE::ActorHandle playerHandle;
        if (auto* p = RE::PlayerCharacter::GetSingleton()) {
            playerHandle = p->GetHandle();
        }
        bool hadMannequin = false;
        {
            std::scoped_lock l(lock_);
            const bool wasNpcStaging = staged_.has_value() && !stagedForPlayer_;
            hadMannequin             = playerMannequin_.has_value();

            stagedTarget_     = playerHandle;
            stagedForPlayer_  = true;
            stagedBaseFormID_ = 0;
            stagedNpcKey_.reset();
            staged_           = a_from;
            playerMannequinBase_.reset();
            playerMannequin_.reset();

            RecomputeWeaponStylingLocked();
            if (wasNpcStaging) {
                RebuildSnapshotLocked();  // drop a prior NPC override
            }
        }
        if (hadMannequin) {
            QueuePlayerPreviewEquipmentShow();
        }
        PushPlayerLook(&a_from);
        RequestRefresh();
    }

    void OutfitSession::BeginStaging(RE::ActorHandle a_target, const Outfit& a_from,
                                     const Outfit* a_playerPreview) {
        // Classify the target with engine reads before taking the lock.
        auto       tc = ClassifyTarget(a_target);
        bool       forPlayer;
        {
            std::scoped_lock l(lock_);
            const bool wasNpcStaging = staged_.has_value() && !stagedForPlayer_;

            stagedTarget_     = a_target;
            stagedForPlayer_  = tc.isPlayer;
            stagedBaseFormID_ = tc.isPlayer ? 0u : tc.baseFormID;
            stagedNpcKey_     = tc.isPlayer ? std::nullopt : std::move(tc.key);
            staged_           = a_from;
            forPlayer         = stagedForPlayer_;
            const bool wantMannequin = !forPlayer && a_playerPreview != nullptr;
            playerMannequinBase_ = wantMannequin
                                       ? std::optional<Outfit>{ *a_playerPreview }
                                       : std::nullopt;
            playerMannequin_ = wantMannequin
                                   ? std::optional<Outfit>{ MakeMannequinPreview(
                                         ComposeMannequinSource(
                                             false, *playerMannequinBase_, a_from),
                                         blocklist_) }
                                   : std::nullopt;

            RecomputeWeaponStylingLocked();
            if (!forPlayer || wasNpcStaging) {
                RebuildSnapshotLocked();
            }
        }
        if (forPlayer) {
            PushPlayerLook(&a_from);
        }
        if (forPlayer) {
            RequestRefresh();
        } else {
            RequestRefreshActor(a_target);
            RequestRefresh();
        }
    }

    void OutfitSession::UpdateStaging(const Outfit& a_next) {
        bool            forPlayer = true;
        RE::ActorHandle target;  // captured under the lock for the NPC refresh below
        RefreshGate::StagedUpdate refresh = RefreshGate::StagedUpdate::kNone;
        int  diffSlots = 0;
        bool diffBody = false, diffHair = false, diffHairTint = false;
        bool diffHairStyle = false, diffDye = false, diffHeadParts = false;
        bool diffEyeTint = false;
        {
            std::scoped_lock l(lock_);
            if (!staged_) {
                return;
            }
            diffBody      = BodyDiffers(*staged_, a_next);
            diffSlots     = ChangedSlotCount(*staged_, a_next);
            diffHair      = HairDiffers(*staged_, a_next);
            diffHairTint  = HairTintDiffers(*staged_, a_next);
            diffHairStyle = HairStyleDiffers(*staged_, a_next);
            diffDye       = DyeDiffers(*staged_, a_next);
            diffHeadParts = HeadPartsDiffer(*staged_, a_next);
            diffEyeTint   = EyeTintDiffers(*staged_, a_next);
            refresh = RefreshGate::ClassifyStagedUpdate(
                diffBody, diffSlots, diffHair, diffHairTint, diffHairStyle,
                diffDye, diffHeadParts, diffEyeTint);
            staged_   = a_next;
            forPlayer = stagedForPlayer_;
            target    = stagedTarget_;
            if (!forPlayer && playerMannequinBase_) {
                playerMannequin_ = MakeMannequinPreview(
                    ComposeMannequinSource(false, *playerMannequinBase_, a_next),
                    blocklist_);
            }
            RecomputeWeaponStylingLocked();
            if (!forPlayer) {
                RebuildSnapshotLocked();  // refresh the NPC override with the new outfit
            }
        }
        if (refresh == RefreshGate::StagedUpdate::kNone) {
            return;
        }
        if (forPlayer) {
            PushPlayerLook(&a_next);
        }
        if (refresh == RefreshGate::StagedUpdate::kBodyOnly) {
            if (!forPlayer) {
                QueueNpcBodyStateAfterRefresh(target);
            }
            QueuePlayerBodyStateAfterRefresh();
            return;
        }
        if (forPlayer) {
            RequestRefresh();
        } else {
            RequestRefreshActor(target);
            RequestRefresh();
        }
    }

    void OutfitSession::CommitStaging() {
        bool            forPlayer = true;
        bool            restorePreviewEquipment = false;
        bool            hadMannequin = false;
        RE::ActorHandle oldTarget;
        {
            std::scoped_lock l(lock_);
            if (!staged_) {
                return;
            }
            forPlayer               = stagedForPlayer_;
            restorePreviewEquipment = presetPreviewSuppression_;
            hadMannequin             = playerMannequin_.has_value();
            oldTarget               = stagedTarget_;
            if (forPlayer) {
                const int idx = library_.ActiveIndex();
                if (idx >= 0) {
                    if (auto* o = library_.At(static_cast<std::size_t>(idx))) {
                        *o = *staged_;
                    }
                }
            } else if (stagedNpcKey_) {
                auto& rec = npcAssignments_[*stagedNpcKey_];
                int   idx = rec.library.ActiveIndex();
                if (idx < 0) {
                    idx = rec.library.Create("Outfit 1");
                    if (idx >= 0) {
                        rec.library.Activate(static_cast<std::size_t>(idx));
                    }
                }
                if (idx >= 0) {
                    if (auto* o = rec.library.At(static_cast<std::size_t>(idx))) {
                        *o = *staged_;
                    }
                }
            }
            staged_.reset();
            presetPreviewSuppression_ = false;
            bareBodyPreview_          = false;
            stagedNpcKey_.reset();
            stagedBaseFormID_ = 0;
            stagedForPlayer_  = true;
            stagedTarget_     = {};  // reset the staging fields as a unit
            playerMannequinBase_.reset();
            playerMannequin_.reset();
            RecomputeWeaponStylingLocked();
            if (!forPlayer) {
                RebuildSnapshotLocked();  // reflect the committed NPC outfit, drop the override
            }
        }
        if (restorePreviewEquipment) {
            BipedPost::QueueObjectNodeShow(
                oldTarget, PresetPreviewPolicy::kSuppressedBipedObjects);
        }
        if (hadMannequin) {
            QueuePlayerPreviewEquipmentShow();
        }
        if (forPlayer) {
            Persistence::QueueLibrarySave();  // mutates the global library
            RequestRefresh();
        } else {
            RequestRefresh();  // restore the player's saved outfit
        }
    }

    void OutfitSession::DiscardStaging() {
        bool            forPlayer = true;
        bool            hadNpcStage;
        bool            hadMannequin;
        bool            restorePreviewEquipment = false;
        RE::ActorHandle oldTarget;  // kept for the NPC revert
        // What the subject's hair goes back to once the preview is dropped.
        // Empty == Base gear, i.e. restore the character's own colour.
        std::optional<Outfit> reverted;
        {
            std::scoped_lock l(lock_);
            forPlayer   = stagedForPlayer_;
            hadNpcStage = staged_.has_value() && !stagedForPlayer_;
            hadMannequin = playerMannequin_.has_value();
            restorePreviewEquipment = presetPreviewSuppression_;
            oldTarget   = stagedTarget_;
            if (forPlayer) {
                if (const auto* o = library_.Active()) {
                    reverted = *o;
                }
            }
            staged_.reset();
            presetPreviewSuppression_ = false;
            bareBodyPreview_          = false;
            stagedNpcKey_.reset();
            stagedBaseFormID_ = 0;
            stagedForPlayer_  = true;
            stagedTarget_     = {};  // reset the staging fields as a unit
            playerMannequinBase_.reset();
            playerMannequin_.reset();
            RecomputeWeaponStylingLocked();
            if (hadNpcStage) {
                RebuildSnapshotLocked();  // drop the NPC preview override
            }
        }
        if (restorePreviewEquipment) {
            BipedPost::QueueObjectNodeShow(
                oldTarget, PresetPreviewPolicy::kSuppressedBipedObjects);
        }
        if (hadMannequin) {
            QueuePlayerPreviewEquipmentShow();
        }
        const bool applyInFlight = ProfileApply::InFlight();
        if (forPlayer) {
            if (applyInFlight) {
                spdlog::debug(
                    "OutfitSession: staging discarded mid-apply, so the close-path reassert is skipped");
            } else {
                PushPlayerLook(reverted ? &*reverted : nullptr);
            }
        }
        if ((forPlayer && !applyInFlight) || hadMannequin) {
            RequestRefresh();
        }
        if (hadNpcStage) {
            RequestRefreshActor(oldTarget);
        }
    }

    bool OutfitSession::IsStaging() const {
        std::scoped_lock l(lock_);
        return staged_.has_value();
    }

    std::optional<RE::ActorHandle> OutfitSession::StagingTarget() const {
        std::scoped_lock l(lock_);
        if (!staged_) {
            return std::nullopt;
        }
        return stagedTarget_;
    }

    void OutfitSession::SetPresetPreviewSuppression(bool a_enabled) {
        bool            forPlayer = true;
        bool            restorePreviewEquipment = false;
        RE::ActorHandle target;
        {
            std::scoped_lock l(lock_);
            const bool next = a_enabled && staged_.has_value();
            if (presetPreviewSuppression_ == next) {
                return;
            }
            restorePreviewEquipment     = presetPreviewSuppression_ && !next;
            presetPreviewSuppression_ = next;
            forPlayer                 = stagedForPlayer_;
            target                    = stagedTarget_;
        }
        if (restorePreviewEquipment) {
            BipedPost::QueueObjectNodeShow(
                target, PresetPreviewPolicy::kSuppressedBipedObjects);
        }
        if (forPlayer) {
            RequestRefresh();
        } else {
            RequestRefreshActor(target);
            RequestRefresh();
        }
    }

    void OutfitSession::SetBareBodyPreview(bool a_enabled, bool a_playerSubject) {
        bool            forPlayer = true;
        bool            staged    = false;
        bool            now       = false;
        RE::ActorHandle target;
        {
            std::scoped_lock l(lock_);
            staged = staged_.has_value();
            const bool next = a_enabled;
            if (bareBodyPreview_ == next && bareBodySubjectIsPlayer_ == a_playerSubject) {
                return;  // the editor re-asserts this every frame; most are this one
            }
            bareBodyPreview_         = next;
            bareBodySubjectIsPlayer_ = a_playerSubject;
            now                      = next;
            forPlayer                = staged ? stagedForPlayer_ : true;
            target                   = stagedTarget_;
        }
        spdlog::info("bare view: {} (asked {}, staged {}, player {})",
                     now ? "ON" : "OFF", a_enabled, staged, forPlayer);
        if (forPlayer) {
            RequestRefresh();
        } else {
            RequestRefreshActor(target);
            RequestRefresh();
        }
    }

    std::optional<std::uint32_t> OutfitSession::BareBodyHideMask(
        RE::Actor* a_actor, std::uint32_t a_wornCoverage) const {
        if (!a_actor) {
            return std::nullopt;
        }
        auto* const   player      = RE::PlayerCharacter::GetSingleton();
        const bool    actorPlayer = player && a_actor == player;
        std::uint32_t actorBase   = 0;
        if (!actorPlayer) {
            if (auto* base = a_actor->GetActorBase()) {
                actorBase = base->GetFormID();
            }
        }
        std::scoped_lock l(lock_);
        if (overlayReconcilePass_ && actorPlayer) {
            const std::uint32_t out = a_wornCoverage & ~(blocklist_ | kNeverHideMask);
            spdlog::debug("overlay reconcile: bare pass, hide 0x{:08X} of worn 0x{:08X} on the "
                          "player (styles off).",
                          out, a_wornCoverage);
            return out;
        }
        if (!bareBodyPreview_) {
            return std::nullopt;
        }
        if (!staged_) {
            if (!bareBodySubjectIsPlayer_ || !actorPlayer) {
                return std::nullopt;
            }
            const std::uint32_t out = a_wornCoverage & ~(blocklist_ | kNeverHideMask);
            spdlog::debug("bare: hide 0x{:08X} of worn 0x{:08X} on the player with nothing "
                          "staged (styles off).",
                          out, a_wornCoverage);
            return out;
        }
        const bool target =
            stagedForPlayer_ ? actorPlayer
                             : (!actorPlayer && actorBase != 0 &&
                                actorBase == stagedBaseFormID_);
        if (!target && !(actorPlayer && playerMannequin_)) {
            spdlog::debug("bare: armed but {:08X} is not the subject.",
                          a_actor->GetFormID());
            return std::nullopt;
        }
        const std::uint32_t out = a_wornCoverage & ~(blocklist_ | kNeverHideMask);
        spdlog::debug("bare: hide 0x{:08X} of worn 0x{:08X} on {:08X} (styles off).",
                      out, a_wornCoverage, a_actor->GetFormID());
        return out;
    }

    std::uint64_t OutfitSession::PreviewEquipmentSuppressionMask(
        RE::Actor* a_actor) const {
        if (!a_actor) {
            return 0;
        }
        auto* const player      = RE::PlayerCharacter::GetSingleton();
        const bool  actorPlayer = player && a_actor == player;
        std::uint32_t actorBase = 0;
        if (!actorPlayer) {
            if (auto* base = a_actor->GetActorBase()) {
                actorBase = base->GetFormID();
            }
        }
        const auto* state = a_actor->AsActorState();
        const bool  drawn = state && state->IsWeaponDrawn();
        std::scoped_lock l(lock_);
        if (presetPreviewSuppression_ && staged_) {
            const bool target =
                stagedForPlayer_ ? actorPlayer
                                 : (!actorPlayer && actorBase != 0 &&
                                    actorBase == stagedBaseFormID_);
            // Preset browsing keeps its established clean silhouette on both
            // the edited follower and the player mannequin.
            if (target || (actorPlayer && playerMannequin_)) {
                return PresetPreviewPolicy::PresetBrowsingSuppressedBipedObjects(drawn);
            }
        }
        if (actorPlayer && playerMannequin_) {
            // Ordinary follower editing previews the follower's styled weapon
            // classes on the player while hiding unrelated player equipment.
            return PresetPreviewPolicy::MannequinSuppressedBipedObjects(
                *playerMannequin_);
        }
        return 0;
    }

    void OutfitSession::Suspend() {
        {
            std::scoped_lock l(lock_);
            if (suspended_) {
                return;
            }
            suspended_ = true;
            RecomputeWeaponStylingLocked();
        }
        spdlog::info("override suspended (beast form / race switch).");
        RequestRefresh();
    }

    void OutfitSession::Resume() {
        {
            std::scoped_lock l(lock_);
            if (!suspended_) {
                return;
            }
            suspended_ = false;
            RecomputeWeaponStylingLocked();
        }
        spdlog::info("override resumed.");
        RequestRefresh();
    }

    void OutfitSession::OnLoad(OutfitLibrary a_lib) {
        bool hadMannequin = false;
        {
            std::scoped_lock l(lock_);
            hadMannequin     = playerMannequin_.has_value();
            library_          = std::move(a_lib);
            staged_.reset();
            presetPreviewSuppression_ = false;
            bareBodyPreview_          = false;
            stagedNpcKey_.reset();
            stagedBaseFormID_ = 0;
            stagedForPlayer_  = true;
            stagedTarget_     = {};  // reset the staging fields as a unit
            playerMannequin_.reset();
            suspended_        = false;
            RecomputeWeaponStylingLocked();
            RebuildSnapshotLocked();  // drop any stale staged NPC override
        }
        BipedPost::ResetPreviewScabbards();
        if (hadMannequin) {
            QueuePlayerPreviewEquipmentShow();
        }
        RequestRefresh();
    }

    void OutfitSession::OnRevert() {
        bool hadMannequin = false;
        {
            std::scoped_lock l(lock_);
            hadMannequin = playerMannequin_.has_value();
            library_.Deactivate();
            staged_.reset();
            presetPreviewSuppression_ = false;
            bareBodyPreview_          = false;
            stagedNpcKey_.reset();
            stagedBaseFormID_ = 0;
            stagedForPlayer_  = true;
            stagedTarget_     = {};  // reset the staging fields as a unit
            playerMannequin_.reset();
            suspended_        = false;
            ruleOverlay_.clear();
            strippedMask_ = 0;
        }
        BipedPost::ResetPreviewScabbards();
        // Outside the lock: it touches the scene graph and nothing of ours.
        try {
            Overlay1P::DropOurs();
        } catch (...) {
            spdlog::error("OnRevert: dropping our overlay clones threw.");
        }
        {
            std::scoped_lock l(lock_);
            RecomputeWeaponStylingLocked();
            RebuildSnapshotLocked();
        }
        if (hadMannequin) {
            QueuePlayerPreviewEquipmentShow();
        }
    }

    // ---- Actor dimension (NPC/follower assignments) ------------------------

    void OutfitSession::UpsertNpcLibrary(const NpcKey& a_key, OutfitLibrary a_library) {
        std::scoped_lock l(lock_);
        // Preserve the actor's captured OBody baseline across every structural
        // library edit (rename/add/delete/Apply).
        npcAssignments_[a_key].library = std::move(a_library);
        RebuildSnapshotLocked();
        // No QueueLibrarySave / no outfits.json write: assignments are per-save
        // co-save state, persisted from SnapshotNpcAssignments in SaveCallback.
    }

    void OutfitSession::RemoveNpcAssignment(const NpcKey& a_key) {
        std::scoped_lock l(lock_);
        npcAssignments_.erase(a_key);
        RebuildSnapshotLocked();
    }

    NpcAssignmentMap OutfitSession::SnapshotNpcAssignments() const {
        std::scoped_lock l(lock_);
        return npcAssignments_;
    }

    void OutfitSession::OnNpcLoad(NpcAssignmentMap a_map) {
        std::scoped_lock l(lock_);
        npcAssignments_ = std::move(a_map);
        suspendedActors_.clear();  // per-save runtime suspension starts clean
        RebuildSnapshotLocked();
    }

    void OutfitSession::OnNpcRevert() {
        // Assignments are per-save (unlike the global player library): a revert
        // clears them entirely; the next co-save load reinstalls.
        std::scoped_lock l(lock_);
        npcAssignments_.clear();
        suspendedActors_.clear();
        RebuildSnapshotLocked();
    }

    // Suspend/ResumeActor each trigger a full snapshot rebuild - intended for rare per-actor events (race switch, beast
    // form)
    void OutfitSession::SuspendActor(std::uint32_t a_baseFormID) {
        if (a_baseFormID == 0) {
            return;
        }
        std::scoped_lock l(lock_);
        if (!suspendedActors_.insert(a_baseFormID).second) {
            return;  // already suspended: no snapshot churn
        }
        RebuildSnapshotLocked();
    }

    void OutfitSession::ResumeActor(std::uint32_t a_baseFormID) {
        std::scoped_lock l(lock_);
        if (suspendedActors_.erase(a_baseFormID) == 0) {
            return;  // was not suspended
        }
        RebuildSnapshotLocked();
    }

    ResolvedNpcDisplay OutfitSession::ResolveDisplayLocked(const Outfit& a_outfit) const {
        ResolvedNpcDisplay rd;
        rd.display = ComputeDisplaySet(a_outfit, blocklist_);

        a_outfit.ForEachStyle([&](std::uint32_t a_bit, const StyleRefKey& a_key) {
            if (!((rd.display.styleMask >> a_bit) & 1u)) {
                return;
            }
            if (auto* armo = StyleRef::Resolve(a_key)) {
                rd.styles.push_back(ResolvedNpcStyle{ a_bit, armo });
            }
        });

        for (std::size_t c = 0; c < kWeaponClassCount; ++c) {
            const auto wc = static_cast<WeaponClass>(c);
            for (std::size_t h = 0; h < kWeaponHandCount; ++h) {
                const auto hand = static_cast<WeaponHand>(h);
                const auto& e   = a_outfit.ResolvedWeaponEntryFor(wc, hand);
                if (e.kind == SlotEntry::Kind::kHide) {
                    rd.weapons[c][h] =
                        ResolvedNpcWeapon{ SlotEntry::Kind::kHide, nullptr };
                } else if (e.kind == SlotEntry::Kind::kStyle) {
                    if (auto* form = ResolveWeaponStyleForm(wc, e.style)) {
                        rd.weapons[c][h] =
                            ResolvedNpcWeapon{ SlotEntry::Kind::kStyle, form };
                    }
                }
            }
        }
        return rd;
    }

    void OutfitSession::RebuildSnapshotLocked() {
        auto snap = std::make_shared<ActorRenderSnapshot>();

        const bool npcStaging =
            staged_.has_value() && !stagedForPlayer_ && stagedBaseFormID_ != 0;

        for (const auto& [key, rec] : npcAssignments_) {
            const std::uint32_t base = ResolveBaseFormID(key);
            if (base == 0) {
                continue;  // plugin absent: kept in the map (re-saved), not rendered
            }
            const bool    suspended  = suspendedActors_.contains(base);
            const bool    stagedHere  = NpcResolve::StagedTargetMatches(
                staged_.has_value(), stagedForPlayer_, stagedBaseFormID_, base);
            const Outfit* active      = rec.library.Active();
            const auto    src =
                NpcResolve::SelectNpcSource(suspended, stagedHere, active != nullptr);

            const Outfit* outfit = nullptr;
            switch (src) {
                case NpcResolve::NpcSource::kStagedOverride:
                    outfit = &*staged_;
                    break;
                case NpcResolve::NpcSource::kAssignedActive:
                    outfit = active;
                    break;
                case NpcResolve::NpcSource::kNone:
                    outfit = nullptr;
                    break;
            }
            if (outfit) {
                (*snap)[base] = ResolveDisplayLocked(*outfit);
            }
        }

        // A staged NPC target with no assignment yet (new-NPC live preview):
        // add it so the preview renders, unless the base is suspended.
        if (npcStaging && !snap->contains(stagedBaseFormID_) &&
            !suspendedActors_.contains(stagedBaseFormID_)) {
            (*snap)[stagedBaseFormID_] = ResolveDisplayLocked(*staged_);
        }

        const std::size_t n = snap->size();
        renderSnapshot_.store(std::move(snap), std::memory_order_release);
        npcRenderCount_.store(n, std::memory_order_release);
    }

    int OutfitSession::FindOutfitIndexLocked(std::string_view a_name) const {
        if (a_name.empty()) {
            return -1;
        }
        for (std::size_t i = 0; i < library_.Count(); ++i) {
            if (const auto* o = library_.At(i); o && o->name == a_name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void OutfitSession::ActivateByNameLocked(std::string_view a_name) {
        library_.Deactivate();
        if (const int idx = FindOutfitIndexLocked(a_name); idx >= 0) {
            library_.Activate(static_cast<std::size_t>(idx));
        }
        RecomputeWeaponStylingLocked();
    }

    void OutfitSession::ActivateByName(std::string_view a_name) {
        bool found = false;
        {
            std::scoped_lock l(lock_);
            ActivateByNameLocked(a_name);
            found = library_.ActiveIndex() >= 0;
        }
        if (!a_name.empty() && !found) {
            spdlog::warn("Active outfit '{}' not found in the global library (renamed or "
                         "deleted from another save?) - deactivated.",
                         a_name);
        }
        RequestRefresh();
    }

    bool OutfitSession::ApplyRuleDecision(bool a_realGear, std::string_view a_outfitName,
                                          Rules::Overlay a_overlay) {
        std::optional<Outfit> nowActive;
        const bool            baseChanged = a_realGear || !a_outfitName.empty();
        {
            std::scoped_lock l(lock_);
            if (!a_realGear && !a_outfitName.empty() &&
                FindOutfitIndexLocked(a_outfitName) < 0) {
                return false;
            }
            ruleOverlay_ = std::move(a_overlay);
            if (a_realGear) {
                ActivateByNameLocked("");  // deactivate: the explicit real-gear base
            } else if (!a_outfitName.empty()) {
                ActivateByNameLocked(a_outfitName);
            }
            if (baseChanged) {
                if (const auto* active = library_.Active()) {
                    nowActive = *active;
                }
            }
        }
        if (baseChanged) {
            spdlog::info("rules: look pushed for '{}' (hair colour {}).",
                         nowActive ? nowActive->name : std::string("Base gear"),
                         nowActive && nowActive->hairTint.set ? "named by the outfit"
                                                              : "left to the default");
            PushPlayerLook(nowActive ? &*nowActive : nullptr);
        }
        RequestRefresh();
        return true;
    }

    void OutfitSession::ClearRuleOverlay() {
        std::scoped_lock l(lock_);
        ruleOverlay_.clear();
    }

    void OutfitSession::NotePlayerUnequip(std::uint32_t a_itemMask, bool a_itemMenuOpen) {
        const bool    enabled = Settings::GetSingleton().followUndress;
        std::uint32_t before  = 0;
        std::uint32_t after   = 0;
        {
            std::scoped_lock l(lock_);
            before        = strippedMask_;
            strippedMask_ = Undress::OnUnequip(before, a_itemMask, a_itemMenuOpen, enabled);
            after         = strippedMask_;
        }
        if (after == before) {
            spdlog::debug("Undress: unequip of {:08X} not recorded (enabled={}, itemMenuOpen={}, "
                          "stripped={:08X})",
                          a_itemMask, enabled, a_itemMenuOpen, before);
            return;
        }
        spdlog::info("Undress: real piece {:08X} stripped with no item menu open, stripped slots "
                     "{:08X} -> {:08X}",
                     a_itemMask, before, after);
        RequestRefresh();
    }

    void OutfitSession::ReconcileStripped(std::uint32_t a_realWorn) {
        std::uint32_t before = 0;
        std::uint32_t after  = 0;
        {
            std::scoped_lock l(lock_);
            before        = strippedMask_;
            strippedMask_ = Undress::Reconcile(before, a_realWorn);
            after         = strippedMask_;
        }
        if (after == before) {
            return;  // the heartbeat lands here every two seconds; stay quiet
        }
        spdlog::info("Undress: real gear is back on {:08X}, stripped slots {:08X} -> {:08X}",
                     before & ~after, before, after);
        RequestRefresh();
    }

    void OutfitSession::SetBlocklist(std::uint32_t a_mask) {
        std::scoped_lock l(lock_);
        blocklist_ = a_mask;
    }

    namespace {
        constexpr auto kPushUpReassertDelay = std::chrono::milliseconds(750);

        std::chrono::steady_clock::time_point g_pushUpReassertDueAt{};
        bool                                  g_pushUpReassertArmed{ false };
    }

    void OutfitSession::NoteBodyRebuilt() {
        g_pushUpReassertDueAt = std::chrono::steady_clock::now() + kPushUpReassertDelay;
        g_pushUpReassertArmed = true;
    }

    void OutfitSession::RunPushUpReassert() {
        if (!g_pushUpReassertArmed ||
            std::chrono::steady_clock::now() < g_pushUpReassertDueAt) {
            return;
        }
        g_pushUpReassertArmed = false;
        auto* const player    = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }
        const auto body = OutfitSession::GetSingleton().DisplayBody();
        const auto mode = body.drives ? body.pushUp : PushUpMode::kNone;
        if (mode == PushUpMode::kNone) {
            return;  // nothing to put back, and a clear is what the rebuild did anyway
        }
        if (RaceMenuMorphApi::HasPushUp(player)) {
            return;
        }
        spdlog::debug("PushUp: the rebuild cleared our morph key, so mode {} is "
                     "written again after it.",
                     static_cast<int>(mode));
        ApplyPushUpFor(player, mode);
    }

    void OutfitSession::RequestRefresh() {
        if (g_playerRefreshQueued.exchange(true, std::memory_order_acq_rel)) {
            return;  // latest staged state will be read by the queued refresh
        }
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask(RunPlayerRefreshWhenSafe);
        } else {
            g_playerRefreshQueued.store(false, std::memory_order_release);
        }
    }

    void OutfitSession::ReconcilePlayerOverlays() {
        auto* task = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        task->AddTask([] {
            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Get3D(false)) {
                return;
            }
            auto& self = GetSingleton();
            {
                std::scoped_lock l(self.lock_);
                self.overlayReconcilePass_ = true;
            }
            try {
                REAug::RefreshPlayer(Settings::GetSingleton().sceneKick);
            } catch (...) {
                spdlog::error("OverlayReconcile: the bare pass threw.");
            }
            spdlog::debug(
                "OverlayReconcile: after the bare pass the player has {} body overlay clone(s) on the 3p root, {} on "
                "the 1p root",
                         OverlayReconcile::CountPlayerBodyClones(),
                         OverlayReconcile::CountPlayerFirstPersonClones());
            OverlayReconcile::LogOverlayCensus(player);
            try {
                Overlay1P::PaintPlayerThirdPerson(player);
            } catch (...) {
                spdlog::error("OverlayReconcile: the third person clone build threw.");
            }
            {
                std::scoped_lock l(self.lock_);
                self.overlayReconcilePass_ = false;
            }
            try {
                REAug::RefreshPlayer(Settings::GetSingleton().sceneKick);
                QueuePlayerBodyStateAfterRefresh();
            } catch (...) {
                spdlog::error("OverlayReconcile: the styled pass threw.");
            }
            spdlog::debug(
                "OverlayReconcile: two-pass rebuild ran; the player has {} body overlay clone(s), {} on the 1p root",
                         OverlayReconcile::CountPlayerBodyClones(),
                         OverlayReconcile::CountPlayerFirstPersonClones());
        });
    }

    void OutfitSession::RequestRefreshActor(RE::ActorHandle a_actor) {
        auto* task = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        task->AddTask([a_actor] {
            try {
                auto       ptr   = a_actor.get();
                RE::Actor* actor = ptr.get();
                if (!actor) {
                    return;  // unloaded since the request - its next natural rebuild catches up
                }
                PushNpcHairColor(actor);
                REAug::RefreshActor(actor, Settings::GetSingleton().sceneKick);
                PushNpcHairStyle(actor);
                PushNpcFacialHair(actor);  // same ordering argument
                NpcHair::Reassert(actor);
                QueueNpcBodyStateAfterRefresh(a_actor);
            } catch (const std::exception& e) {
                spdlog::error("RefreshActor threw: {}", e.what());
            } catch (...) {
                spdlog::error("RefreshActor threw a non-standard exception.");
            }
        });
    }

    void OutfitSession::RequestRefreshLoadedNpcs() {
        const auto assignments = GetSingleton().SnapshotNpcAssignments();
        if (assignments.empty()) {
            return;
        }
        auto* task = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        task->AddTask([assignments] {
            auto* processLists = RE::ProcessLists::GetSingleton();
            if (!processLists) {
                return;
            }
            processLists->ForEachHighActor(
                [&](RE::Actor* a_actorPtr) -> RE::BSContainer::ForEachResult {
                    if (!a_actorPtr) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    auto& a_actor = *a_actorPtr;
                    auto* base = a_actor.GetActorBase();
                    if (!base || base->IsDynamicForm()) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    const auto key = NpcKeyFor(base);
                    if (key && assignments.contains(*key)) {
                        RequestRefreshActor(a_actor.GetHandle());
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
        });
    }
}  // namespace OS
