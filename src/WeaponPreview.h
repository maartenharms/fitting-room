#pragma once

#include "WeaponSlots.h"

#include <cstdint>

namespace RE {
    class Actor;
    class TESForm;
}

// Show a weapon the character does not carry, sheathed on their body, for as long as the editor is looking at it
namespace OS::WeaponPreview {
    enum class Decline : std::uint8_t {
        kNone = 0,       // go ahead
        kNoActor,        // no actor, or no biped built yet
        kNoStyle,        // nothing picked to show
        kBadClass,       // the class has no attachable biped slot
        kIsAmmo,         // the quiver: a different engine entry point entirely
        kSlotOccupied,   // the actor really carries something there
        kAlreadyShowing  // this exact weapon is already up; nothing to do
    };

    [[nodiscard]] constexpr const char* Why(Decline a_d) {
        switch (a_d) {
            case Decline::kNone: return "ok";
            case Decline::kNoActor: return "no actor or no biped";
            case Decline::kNoStyle: return "nothing selected to preview";
            case Decline::kBadClass: return "class has no attachable slot";
            case Decline::kIsAmmo: return "ammo attaches through its own path";
            case Decline::kSlotOccupied: return "the actor really carries one";
            case Decline::kAlreadyShowing: return "already showing this one";
        }
        return "?";
    }

    [[nodiscard]] constexpr Decline ShouldShow(bool a_haveActor, bool a_haveStyle,
                                               std::uint32_t a_slot, bool a_slotItem,
                                               bool a_stillUp) {
        if (!a_haveActor) {
            return Decline::kNoActor;
        }
        if (!a_haveStyle) {
            return Decline::kNoStyle;
        }
        // The quiver is allowed, and it reaches a different engine function
        if (a_slot != 41u && !IsUnambiguousVisualWeaponSlot(a_slot)) {
            return Decline::kBadClass;
        }
        if (a_slotItem) {
            return Decline::kSlotOccupied;
        }
        if (a_stillUp) {
            return Decline::kAlreadyShowing;
        }
        return Decline::kNone;
    }

    // May the piece already in this slot be temporarily displaced so the browsed weapon can be shown in its place, and
    // put back afterwards?
    [[nodiscard]] constexpr bool MayDisplaceWorn(bool a_isActorsEquippedPiece,
                                                 bool          a_isWeaponOrAmmo,
                                                 std::uint32_t a_slot) {
        return a_isActorsEquippedPiece && a_isWeaponOrAmmo &&
               (a_slot == 41u || IsUnambiguousVisualWeaponSlot(a_slot));
    }

    // Put a_weapon (a TESObjectWEAP, as a TESForm*) on a_actor's sheath node, taking down whatever we had up before
    Decline Show(RE::Actor* a_actor, RE::TESForm* a_weapon, WeaponClass a_class);

    // Take down whatever is up, if anything
    void Clear();

    // UpdateEquipment in an actor refresh re-equips the real weapon, so the preview is hung again before a frame shows it
    void ReassertAfterRefresh(RE::Actor* a_actor);

    // Whether anything is up. For the caller's own logging and for the editor
    // to know it must not also draw the "[not equipped]" tag.
    [[nodiscard]] bool Showing();

    void SetShieldRowActive(bool a_active);
    [[nodiscard]] bool ShieldRowActive();
}  // namespace OS::WeaponPreview
