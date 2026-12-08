#pragma once
#include "PCH.h"

#include "WeaponSlots.h"

#include <string>

namespace OS::REAug {
    // Opaque engine type: the biped-model holder ApplyArmorAddon populates
    // (SKSE lineage calls it ActorWeightModel). We only pass pointers through.
    struct ActorWeightModel;

    // TESObjectARMO::ApplyArmorAddon - attaches the armor's ArmorAddon 3D for
    // race/sex/weight into the given weight model. SE 17392, AE 17792.
    bool ApplyArmorAddon(RE::TESObjectARMO* a_armor, RE::TESRace* a_race,
                         ActorWeightModel* a_model, bool a_isFemale);

    // AIProcess "equipment changed" flag + rebuild. SE 38867/38404, AE 39907/39395.
    // Together they re-run the (hooked) skinning pass without any equip.
    void SetEquipFlag(RE::AIProcess* a_process);
    void UpdateEquipment(RE::AIProcess* a_process, RE::Actor* a_actor);

    void RefreshActor(RE::Actor* a_actor, bool a_sceneKick);

    // Full player visual refresh
    void RefreshPlayer(bool a_sceneKick);

    struct DrawnWeaponHands {
        std::uint8_t third{};  // bit 0 = right, bit 1 = left
        std::uint8_t first{};
    };

    void RestyleEquippedWeapons(
        RE::Actor* a_actor, DrawnWeaponHands a_preserveDrawnHands);

    // Actor::AttachWeapon on a form the actor does not have equipped, to show it sheathed
    void AttachWeaponForPreview(RE::Actor* a_actor, RE::TESForm* a_weapon,
                                bool a_leftHand);

    // Move a weapon this actor is already staged with from its sheath node into the hand, the way the engine's own draw
    // does
    void DrawStagedWeapon(RE::Actor* a_actor, RE::TESForm* a_weapon,
                          WeaponClass a_class);

    // BipedAnim::ClearBipedPart for one weapon slot, scabbard included
    void ClearWeaponPart(RE::BipedAnim* a_biped, std::uint32_t a_slot);

    // Put the actor's real main-hand weapon back after a preview displaced it
    void RestoreDisplacedWeapon(RE::Actor* a_actor, RE::TESForm* a_weapon,
                                bool a_wasDrawn);

    // The AMMO mirror of AttachWeaponForPreview: put a quiver or bolt case on the actor's back
    void AttachAmmoForPreview(RE::Actor* a_actor, RE::TESForm* a_ammo);

    // The name of the node the actor's weapon of this class and hand is actually hanging on, or an empty string when
    // nothing of it is attached
    [[nodiscard]] std::string WeaponParentNodeName(RE::Actor* a_actor,
                                                   WeaponClass a_class,
                                                   WeaponHand a_hand);

    // The actor's skin ARMO, mirroring RE::Actor::GetSkin() (Actor.h:530): an actor-specific override (TESNPC::skin) if
    // present, else race->skin
    RE::TESObjectARMO* GetActorSkin(RE::Actor* a_actor);
}  // namespace OS::REAug
