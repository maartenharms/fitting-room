#include "REAugments.h"

#include "BipedPost.h"
#include "BipedHooks.h"
#include "CrashGuard.h"
#include "HairColor.h"
#include "OutfitDye.h"
#include "OutfitSession.h"
#include "PresetPreviewPolicy.h"
#include "WeaponHooks.h"
#include "WeaponPreview.h"

namespace OS::REAug {
    bool ApplyArmorAddon(RE::TESObjectARMO* a_armor, RE::TESRace* a_race,
                         ActorWeightModel* a_model, bool a_isFemale) {
        using func_t = bool (*)(RE::TESObjectARMO*, RE::TESRace*, ActorWeightModel*, bool);
        static REL::Relocation<func_t> func{ REL::RelocationID(17392, 17792) };
        return func(a_armor, a_race, a_model, a_isFemale);
    }

    void SetEquipFlag(RE::AIProcess* a_process) {
        // Flag 1<<0 ("equipment changed") - matches SOS's Flag::kUnk01.
        using func_t = void (*)(RE::AIProcess*, std::uint8_t);
        static REL::Relocation<func_t> func{ REL::RelocationID(38867, 39907) };
        func(a_process, 1 << 0);
    }

    void UpdateEquipment(RE::AIProcess* a_process, RE::Actor* a_actor) {
        using func_t = void (*)(RE::AIProcess*, RE::Actor*);
        static REL::Relocation<func_t> func{ REL::RelocationID(38404, 39395) };
        func(a_process, a_actor);
    }

    void FlushPendingWeapons(RE::PlayerCharacter* a_player) {
        using func_t = void (*)(RE::PlayerCharacter*);
        static REL::Relocation<func_t> func{ REL::RelocationID(39367, 40439) };
        func(a_player);
    }

    namespace {
        void ClearBipedPart(RE::BipedAnim* a_biped, RE::BIPOBJECT* a_obj) {
            using func_t = void (*)(RE::BipedAnim*, RE::BIPOBJECT*, bool, std::int32_t);
            static REL::Relocation<func_t> func{ REL::RelocationID(15496, 15661) };
            func(a_biped, a_obj, true, 0);
        }

        void AttachWeapon(RE::Actor* a_actor, RE::TESForm* a_weapon, bool a_leftHand) {
            using func_t = void (*)(RE::Actor*, RE::TESForm*, bool);
            static REL::Relocation<func_t> func{ REL::RelocationID(19342, 19769) };
            func(a_actor, a_weapon, a_leftHand);
        }

        void AttachAmmoPart(RE::BipedAnim* a_biped, RE::TESForm* a_ammo) {
            using func_t = void (*)(RE::BipedAnim*, RE::TESForm*);
            static REL::Relocation<func_t> func{ REL::RelocationID(15511, 15688) };
            func(a_biped, a_ammo);
        }

        void UpdateWeaponNode(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon, bool a_draw,
                              bool a_leftHand) {
            using func_t         = void (*)(RE::Actor*, RE::TESObjectWEAP*, bool, bool);
            auto** const vtbl    = *reinterpret_cast<void***>(a_actor);
            const auto   reparent = reinterpret_cast<func_t>(vtbl[0xB4]);
            reparent(a_actor, a_weapon, a_draw, a_leftHand);
        }

        enum class WeaponPartSide {
            kMainHand,
            kOffHand,
            kAny,
        };

        [[nodiscard]] bool WeaponSlotMatchesSide(
            std::uint32_t a_slot, WeaponPartSide a_side) {
            return a_side == WeaponPartSide::kAny ||
                   (a_side == WeaponPartSide::kOffHand &&
                    IsOffHandWeaponBipedSlot(a_slot)) ||
                   (a_side == WeaponPartSide::kMainHand &&
                    IsMainHandWeaponBipedSlot(a_slot));
        }

        [[nodiscard]] bool WeaponPartWasDrawn(
            RE::BipedAnim* a_biped, RE::TESForm* a_weapon,
            WeaponPartSide a_side) {
            if (!a_biped || !a_weapon) {
                return false;
            }
            for (std::size_t s = 0;
                 s <= static_cast<std::size_t>(RE::BIPED_OBJECTS::kQuiver);
                 ++s) {
                if (!WeaponSlotMatchesSide(
                        static_cast<std::uint32_t>(s), a_side)) {
                    continue;
                }
                const auto& obj = a_biped->objects[s];
                if (obj.item != a_weapon || !obj.partClone ||
                    !obj.partClone->parent) {
                    continue;
                }
                const char* const parent =
                    obj.partClone->parent->name.c_str();
                const bool drawnNode = PreserveDrawnWeaponPlacement(
                    false, parent ? std::string_view{ parent }
                                  : std::string_view{});
                if (drawnNode) {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] DrawnWeaponHands CaptureDrawnWeaponHands(
            RE::Actor* a_actor) {
            constexpr std::uint8_t kRight = 1u << 0;
            constexpr std::uint8_t kLeft  = 1u << 1;
            const bool stateDrawn =
                a_actor->AsActorState()->IsWeaponDrawn();
            const bool isPlayer =
                RE::PlayerCharacter::GetSingleton() == a_actor;
            DrawnWeaponHands result;
            for (const bool leftHand : { false, true }) {
                auto* const weapon = a_actor->GetEquippedObject(leftHand);
                if (!weapon || !weapon->IsWeapon()) {
                    continue;
                }
                const auto side = leftHand ? WeaponPartSide::kOffHand
                                           : WeaponPartSide::kMainHand;
                const bool drawnThird =
                    WeaponPartWasDrawn(a_actor->GetBiped1(false).get(), weapon, side);
                const bool drawnFirst =
                    isPlayer &&
                    WeaponPartWasDrawn(a_actor->GetBiped1(true).get(), weapon, side);
                const std::uint8_t bit = leftHand ? kLeft : kRight;
                const bool preserveThird =
                    PreserveDrawnWeaponPlacement(stateDrawn, drawnThird ? "WEAPON" : "");
                const bool preserveFirst =
                    PreserveDrawnWeaponPlacement(stateDrawn, drawnFirst ? "WEAPON" : "");
                if (preserveThird) {
                    result.third |= bit;
                }
                if (preserveFirst) {
                    result.first |= bit;
                }
            }
            return result;
        }

        bool DetachWeaponFrom(RE::BipedAnim* a_biped, RE::TESForm* a_weapon,
                              WeaponPartSide a_side = WeaponPartSide::kAny) {
            if (!a_biped || !a_weapon) {
                return false;
            }
            bool any = false;
            for (std::size_t s = 0;
                 s <= static_cast<std::size_t>(RE::BIPED_OBJECTS::kQuiver); ++s) {
                if (!WeaponSlotMatchesSide(
                        static_cast<std::uint32_t>(s), a_side)) {
                    continue;
                }
                auto& obj = a_biped->objects[s];
                if (obj.item != a_weapon || !obj.partClone) {
                    continue;
                }
                ClearBipedPart(a_biped, &obj);
                any = true;
                const auto& buf = a_biped->bufferedObjects[s];
                spdlog::debug("restyle: slot {} cleared - part={} partClone={} "
                              "buf.part={} buf.partClone={} buf.itemMatch={}",
                              s, static_cast<const void*>(obj.part),
                              static_cast<const void*>(obj.partClone.get()),
                              static_cast<const void*>(buf.part),
                              static_cast<const void*>(buf.partClone.get()),
                              buf.item == obj.item);
            }
            return any;
        }

        bool RestoreOffHandWeaponPart(
            RE::BipedAnim* a_biped, RE::TESForm* a_weapon,
            const char* a_perspective) {
            if (!a_biped || !a_biped->root || !a_weapon) {
                return false;
            }

            static const RE::BSFixedString kLeftHandNode{ "SHIELD" };
            auto* const targetObject =
                a_biped->root->GetObjectByName(kLeftHandNode);
            auto* const target = targetObject ? targetObject->AsNode() : nullptr;
            if (!target) {
                spdlog::warn(
                    "restyle: cannot restore left-hand '{}' {} clone: "
                    "shield node is missing.",
                    a_weapon->GetName() ? a_weapon->GetName() : "?",
                    a_perspective);
                return false;
            }

            bool any = false;
            for (std::size_t s = 0;
                 s <= static_cast<std::size_t>(RE::BIPED_OBJECTS::kQuiver);
                 ++s) {
                if (!WeaponSlotMatchesSide(
                        static_cast<std::uint32_t>(s),
                        WeaponPartSide::kOffHand)) {
                    continue;
                }
                auto& obj = a_biped->objects[s];
                if (obj.item != a_weapon || !obj.partClone) {
                    continue;
                }

                RE::NiPointer<RE::NiAVObject> clone = obj.partClone;
                auto* const oldParent = clone->parent;
                const char* const oldParentName =
                    oldParent ? oldParent->name.c_str() : nullptr;
                const std::string_view oldName =
                    oldParentName ? std::string_view{ oldParentName }
                                  : std::string_view{};

                if (oldParent != target &&
                    OffHandCloneNeedsHandReparent(true, oldName)) {
                    if (oldParent) {
                        RE::NiPointer<RE::NiAVObject> detached;
                        oldParent->DetachChild(clone.get(), detached);
                        if (clone->parent == oldParent) {
                            spdlog::warn(
                                "restyle: could not detach left-hand '{}' {} "
                                "clone from '{}'.",
                                a_weapon->GetName()
                                    ? a_weapon->GetName()
                                    : "?",
                                a_perspective,
                                oldParentName && *oldParentName
                                    ? oldParentName
                                    : "<unnamed>");
                            continue;
                        }
                    }
                    target->AttachChild(clone.get(), true);
                }

                clone->SetAppCulled(false);
                const char* const newParentName =
                    clone->parent ? clone->parent->name.c_str() : nullptr;
                spdlog::debug(
                    "restyle: restored left-hand '{}' {} clone in slot {} "
                    "(parent '{}' -> '{}').",
                    a_weapon->GetName() ? a_weapon->GetName() : "?",
                    a_perspective, s,
                    oldParentName && *oldParentName ? oldParentName : "<none>",
                    newParentName && *newParentName
                        ? newParentName
                        : "<none>");
                any = true;
            }
            return any;
        }
    }  // namespace

    void AttachWeaponForPreview(RE::Actor* a_actor, RE::TESForm* a_weapon,
                                bool a_leftHand) {
        if (!a_actor || !a_weapon) {
            return;
        }
        AttachWeapon(a_actor, a_weapon, a_leftHand);
    }

    void DrawStagedWeapon(RE::Actor* a_actor, RE::TESForm* a_weapon,
                          WeaponClass a_class) {
        if (!a_actor || !a_weapon || a_weapon->IsAmmo()) {
            return;  // a quiver has no hip-to-hand move
        }
        auto* const weap = a_weapon->As<RE::TESObjectWEAP>();
        if (!weap) {
            return;
        }
        UpdateWeaponNode(a_actor, weap, true, false);
        const auto node =
            WeaponParentNodeName(a_actor, a_class, WeaponHand::Right);
        spdlog::debug("weapon preview: asked '{}' into the hand, it is on '{}'.",
                      weap->GetName() ? weap->GetName() : "?",
                      node.empty() ? "<none>" : node.c_str());
    }

    void ClearWeaponPart(RE::BipedAnim* a_biped, std::uint32_t a_slot) {
        if (!a_biped || a_slot >= 42u) {
            return;
        }
        auto& obj = a_biped->objects[a_slot];
        if (!obj.partClone) {
            // Nothing parented. ClearBipedPart would early-return anyway; say
            // so rather than let an empty log read as "the teardown ran".
            spdlog::debug("preview teardown: slot {} has no partClone.", a_slot);
            return;
        }
        ClearBipedPart(a_biped, &obj);
        obj.item = nullptr;
    }

    void AttachAmmoForPreview(RE::Actor* a_actor, RE::TESForm* a_ammo) {
        if (!a_actor || !a_ammo) {
            return;
        }
        const bool isPlayer = RE::PlayerCharacter::GetSingleton() == a_actor;
        if (auto* const b3 = a_actor->GetBiped1(false).get()) {
            AttachAmmoPart(b3, a_ammo);
        }
        if (isPlayer) {
            if (auto* const b1 = a_actor->GetBiped1(true).get()) {
                AttachAmmoPart(b1, a_ammo);
            }
        }
    }

    void RestoreDisplacedWeapon(RE::Actor* a_actor, RE::TESForm* a_weapon,
                                bool a_wasDrawn) {
        if (!a_actor || !a_weapon) {
            return;
        }
        if (a_weapon->IsAmmo()) {
            AttachAmmoForPreview(a_actor, a_weapon);
            return;  // a quiver has no hip-to-hand move to repair
        }
        AttachWeapon(a_actor, a_weapon, false);
        if (!a_wasDrawn) {
            return;  // it was on its sheath node and that is where it landed
        }
        if (auto* const weap = a_weapon->As<RE::TESObjectWEAP>()) {
            UpdateWeaponNode(a_actor, weap, true, false);
            spdlog::debug("preview restore: '{}' put back and re-drawn.",
                          weap->GetName() ? weap->GetName() : "?");
        }
    }

    void RestyleEquippedWeapons(
        RE::Actor* a_actor, DrawnWeaponHands a_preserveDrawnHands) {
        if (!a_actor) {
            return;
        }
        const bool isPlayer =
            RE::PlayerCharacter::GetSingleton() == a_actor;

        for (const bool leftHand : { false, true }) {
            auto* const weapon = a_actor->GetEquippedObject(leftHand);
            // Weapons only. Ammo attaches through its own call site, and a
            // torch/shield/spell in the off hand is not a styling surface.
            if (!weapon || !weapon->IsWeapon()) {
                continue;
            }
            const auto side = leftHand ? WeaponPartSide::kOffHand
                                       : WeaponPartSide::kMainHand;
            const bool d3 = DetachWeaponFrom(
                a_actor->GetBiped1(false).get(), weapon, side);
            const bool d1 =
                isPlayer && DetachWeaponFrom(
                                a_actor->GetBiped1(true).get(), weapon, side);
            if (!d3 && !d1) {
                continue;
            }
            AttachWeapon(a_actor, weapon, leftHand);

            const std::uint8_t bit = leftHand ? 1u << 1 : 1u << 0;
            const bool preserveThird = (a_preserveDrawnHands.third & bit) != 0;
            const bool preserveFirst = (a_preserveDrawnHands.first & bit) != 0;
            switch (DrawnWeaponRepairFor(preserveThird || preserveFirst, leftHand)) {
                case DrawnWeaponRepair::ReparentRight:
                    if (auto* const weap =
                            weapon->As<RE::TESObjectWEAP>()) {
                        UpdateWeaponNode(a_actor, weap, true, false);
                        spdlog::debug(
                            "restyle: re-parented '{}' to the right hand node "
                            "(weapon drawn).",
                            weap->GetName() ? weap->GetName() : "?");
                    }
                    break;
                case DrawnWeaponRepair::ReparentLeftClone:
                    if (preserveThird) {
                        RestoreOffHandWeaponPart(
                            a_actor->GetBiped1(false).get(), weapon,
                            "third-person");
                    }
                    if (isPlayer && preserveFirst) {
                        RestoreOffHandWeaponPart(
                            a_actor->GetBiped1(true).get(), weapon,
                            "first-person");
                    }
                    break;
                case DrawnWeaponRepair::None:
                    break;
            }
        }

        if (!isPlayer) {
            auto* const b3 = a_actor->GetBiped1(false).get();
            if (b3) {
                auto* const equippedRight = a_actor->GetEquippedObject(false);
                auto* const equippedLeft  = a_actor->GetEquippedObject(true);
                for (std::uint32_t slot = 32; slot <= 40; ++slot) {
                    if (!IsUnambiguousVisualWeaponSlot(slot)) {
                        continue;
                    }
                    auto* const visual = b3->objects[slot].item;
                    if (!visual) {
                        spdlog::debug("restyle: biped slot {} holds no item.", slot);
                        continue;
                    }
                    const char* const vname = visual->GetName() ? visual->GetName() : "?";
                    if (!visual->IsWeapon()) {
                        spdlog::debug("restyle: biped slot {} holds '{}', which is not a "
                                      "weapon (formType {}).",
                                      slot, vname,
                                      static_cast<int>(visual->GetFormType()));
                        continue;
                    }
                    if (visual == equippedRight || visual == equippedLeft) {
                        spdlog::debug("restyle: biped slot {} holds '{}', which IS the "
                                      "equipped {} weapon, so the loop above owns it.",
                                      slot, vname,
                                      visual == equippedRight ? "right" : "left");
                        continue;
                    }
                    if (!b3->objects[slot].partClone) {
                        spdlog::debug("restyle: biped slot {} holds '{}' with no partClone, "
                                      "so there is no attached node to rebuild.",
                                      slot, vname);
                        continue;
                    }
                    if (DetachWeaponFrom(
                            b3, visual, WeaponPartSide::kMainHand)) {
                        AttachWeapon(a_actor, visual, false);
                        spdlog::info(
                            "restyle: rebuilt visual-only follower weapon '{}' "
                            "from biped slot {} (inventory unchanged).",
                            visual->GetName() ? visual->GetName() : "?", slot);
                    }
                }
            }
        }

        if (auto* const ammo = a_actor->GetCurrentAmmo()) {
            auto* const b3 = a_actor->GetBiped1(false).get();
            auto* const b1 = isPlayer ? a_actor->GetBiped1(true).get() : nullptr;
            const bool  d3 = DetachWeaponFrom(b3, ammo);
            const bool  d1 = DetachWeaponFrom(b1, ammo);
            if (d3 || d1) {
                if (b3) {
                    AttachAmmoPart(b3, ammo);
                }
                if (b1) {
                    AttachAmmoPart(b1, ammo);
                }
                spdlog::debug(
                    "restyle: quiver re-attached '{}' (drawn={}).",
                    ammo->GetName() ? ammo->GetName() : "?",
                    (a_preserveDrawnHands.third | a_preserveDrawnHands.first) != 0);
            }
        }
    }

    namespace {
        const char* SafeName(RE::Actor* a_actor) {
            const char* n = a_actor->GetName();
            return n ? n : "?";
        }
    }  // namespace

    void RefreshActor(RE::Actor* a_actor, bool a_sceneKick) {
        if (!a_actor) {
            spdlog::warn("RefreshActor: null actor.");
            return;
        }
        auto*      player   = RE::PlayerCharacter::GetSingleton();
        const bool isPlayer = (player && a_actor == player);

        auto* proc = a_actor->GetActorRuntimeData().currentProcess;
        if (!proc || !proc->middleHigh || !a_actor->Get3D(false)) {
            if (isPlayer) {
                spdlog::warn("RefreshActor: player has no AIProcess / is not loaded - skipping.");
            } else {
                spdlog::debug("RefreshActor: '{}' not loaded (no AIProcess/biped) - skipping.",
                              SafeName(a_actor));
            }
            return;
        }

        OutfitDye::Restore(a_actor);

        const auto c0 = isPlayer ? BipedHooks::PlayerWornPassCount() : 0;
        const auto w0 = isPlayer ? WeaponHooks::PlayerWeaponPartCount()
                                 : WeaponHooks::NpcWeaponPartCount();
        // Capture each hand's visual truth before UpdateEquipment can replace
        // a hand-parented clone with a sheath-parented one during menu entry.
        const auto preserveDrawnHands =
            CaptureDrawnWeaponHands(a_actor);

        if (isPlayer) {
            CrashGuard::BeginKick();
        }
        SetEquipFlag(proc);
        UpdateEquipment(proc, a_actor);
        if (isPlayer) {
            FlushPendingWeapons(player);
        }
        RestyleEquippedWeapons(a_actor, preserveDrawnHands);
        if (isPlayer) {
            CrashGuard::EndKick();
        }

        auto& session = OutfitSession::GetSingleton();
        const auto previewMask = session.PreviewEquipmentSuppressionMask(a_actor);
        BipedPost::CullPreviewEquipment(a_actor, previewMask);
        if (previewMask) {
            BipedPost::QueuePreviewEquipmentCull(a_actor->GetHandle());
        }

        if (isPlayer) {
            const auto c1 = BipedHooks::PlayerWornPassCount();
            spdlog::debug("refresh: wornpass ran {}x", c1 - c0);
            if (c1 == c0) {
                spdlog::warn("refresh: skinning pass did not run - the override will not update visually.");
            }

            if (OutfitSession::GetSingleton().AnyWeaponStyling()) {
                const auto w1 = WeaponHooks::PlayerWeaponPartCount();
                spdlog::debug("refresh: weapon parts loaded {}x", w1 - w0);
                // Only with something in hand, as with nothing equipped there's no part to load and it isn't news
                const bool armed = a_actor->GetEquippedObject(false) || a_actor->GetEquippedObject(true);
                if (w1 == w0 && armed) {
                    spdlog::warn("refresh: a weapon is equipped and styling is on, but no weapon parts loaded, so the part-3D hooks "
                                 "aren't firing");
                }
            }
        } else {
            const auto w1 = WeaponHooks::NpcWeaponPartCount();
            spdlog::debug("refresh actor '{}': weapon parts loaded {}x", SafeName(a_actor),
                         w1 - w0);
        }

        HairColor::Repaint(a_actor);

        if (const auto dyed = OutfitSession::GetSingleton().ActiveOutfitFor(a_actor)) {
            OutfitDye::Repaint(a_actor, *dyed);
            OutfitDye::QueueRepaint(a_actor->GetHandle());
        }

        if (a_sceneKick) {
            // Container/Barter pause the game; kick the actor's scene graph so
            // the rebuilt biped renders immediately (0x2000 flag from IED).
            if (auto* root = a_actor->Get3D(false)) {
                RE::NiUpdateData ctx;
                ctx.time  = 0.0f;
                ctx.flags = static_cast<RE::NiUpdateData::Flag>(0x2000);
                root->UpdateWorldBound();
                root->Update(ctx);
            }
        }
        WeaponPreview::ReassertAfterRefresh(a_actor);
        spdlog::debug("RefreshActor '{}' done (kick={}).", SafeName(a_actor), a_sceneKick);
    }

    void RefreshPlayer(bool a_sceneKick) {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            spdlog::warn("RefreshPlayer: no player.");
            return;
        }
        RefreshActor(player, a_sceneKick);
    }

    RE::TESObjectARMO* GetActorSkin(RE::Actor* a_actor) {
        if (!a_actor) {
            return nullptr;
        }
        if (auto* base = a_actor->GetActorBase(); base && base->skin) {
            return base->skin;
        }
        auto* race = a_actor->GetRace();
        return race ? race->skin : nullptr;
    }

    std::string WeaponParentNodeName(RE::Actor* a_actor, WeaponClass a_class,
                                     WeaponHand a_hand) {
        if (!a_actor) {
            return {};
        }
        auto* biped = a_actor->GetBiped1(false).get();
        if (!biped) {
            return {};
        }
        const auto kQuiver = static_cast<std::size_t>(RE::BIPED_OBJECTS::kQuiver);

        const auto nodeAt = [&](std::size_t a_slot) -> std::string {
            if (a_slot > kQuiver) {
                return {};
            }
            const auto& obj = biped->objects[a_slot];
            if (!obj.item || !(obj.item->IsWeapon() || obj.item->IsAmmo())) {
                return {};
            }
            if (!obj.partClone || !obj.partClone->parent) {
                return {};
            }
            const char* const parent = obj.partClone->parent->name.c_str();
            return (parent && *parent) ? std::string{ parent } : std::string{};
        };

        const auto search = WeaponNodeSearchFor(a_hand);
        if (search.tryClassSlot) {
            if (auto node = nodeAt(BipedSlotForClass(a_class)); !node.empty()) {
                return node;
            }
        }
        if (search.tryOffHand) {
            for (std::size_t s = 0; s < 32; ++s) {
                if (auto node = nodeAt(s); !node.empty()) {
                    return node;
                }
            }
        }
        return {};
    }
}  // namespace OS::REAug
