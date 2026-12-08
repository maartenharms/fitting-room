#include "WeaponPreview.h"

#include "PCH.h"

#include "CameraFrame.h"

#include "REAugments.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>

namespace OS::WeaponPreview {
    namespace {
        struct Held {
            RE::ActorHandle    actor;
            RE::TESForm*       weapon{ nullptr };
            std::uint32_t      slot{ 0 };
            bool               active{ false };
            RE::TESForm*       displaced{ nullptr };
            bool               displacedDrawn{ false };
            std::uint32_t      displacedSlot{ 0 };
            WeaponClass        cls{};
        };

        Held g_held;

        template <class Fn>
        void ForEachBiped(RE::Actor* a_actor, Fn&& a_fn) {
            if (!a_actor) {
                return;
            }
            if (auto* third = a_actor->GetBiped1(false).get()) {
                a_fn(third, false);
            }
            if (RE::PlayerCharacter::GetSingleton() == a_actor) {
                if (auto* first = a_actor->GetBiped1(true).get()) {
                    a_fn(first, true);
                }
            }
        }

        // objects[a_slot].item, or null if anything on the way is missing.
        RE::TESForm* SlotItem(RE::Actor* a_actor, std::uint32_t a_slot) {
            auto* biped = a_actor ? a_actor->GetBiped1(false).get() : nullptr;
            if (!biped || a_slot >= 42u) {
                return nullptr;
            }
            return biped->objects[a_slot].item;
        }

        constexpr std::uint32_t kNoSlot = 0xFFFFFFFFu;

        std::uint32_t StagedSlotOf(RE::Actor* a_actor, RE::TESForm* a_form) {
            auto* biped = a_actor ? a_actor->GetBiped1(false).get() : nullptr;
            if (!biped || !a_form) {
                return kNoSlot;
            }
            for (std::uint32_t b = 32; b <= 41u; ++b) {
                if (biped->objects[b].item == a_form) {
                    return b;
                }
            }
            return kNoSlot;
        }

        bool SlotHoldsOurs(RE::Actor* a_actor, std::uint32_t a_slot,
                           RE::TESForm* a_weapon) {
            auto* biped = a_actor ? a_actor->GetBiped1(false).get() : nullptr;
            if (!biped || a_slot >= 42u || !a_weapon) {
                return false;
            }
            const auto& obj = biped->objects[a_slot];
            return obj.item == a_weapon && obj.partClone != nullptr;
        }

        struct LastSaid {
            std::uint32_t slot{ 0 };
            Decline       why{ Decline::kNone };
            const void*   weapon{ nullptr };
            bool          valid{ false };
        };
        LastSaid g_said;

        bool WorthSaying(std::uint32_t a_slot, Decline a_why, const void* a_weapon) {
            if (g_said.valid && g_said.slot == a_slot && g_said.why == a_why &&
                g_said.weapon == a_weapon) {
                return false;
            }
            g_said = LastSaid{ a_slot, a_why, a_weapon, true };
            return true;
        }

        // The engine's draw (vf 0xB4, id 38000) only shows or hides a staff on its sheath node, as a drawn staff comes
        // through the magic hands
        void StaffToHand(RE::Actor* a_actor, std::uint32_t a_slot) {
            auto* const biped = a_actor->GetBiped1(false).get();
            auto* const root  = a_actor->Get3D(false);
            auto* const hand  = root ? root->GetObjectByName("WEAPON") : nullptr;
            auto* const node  = hand ? hand->AsNode() : nullptr;
            if (!biped || !node || a_slot >= 42u) {
                return;
            }
            RE::NiPointer<RE::NiAVObject> clone = biped->objects[a_slot].partClone;
            auto* const                   from  = clone ? clone->parent : nullptr;
            if (!clone || from == node) {
                return;
            }
            if (from) {
                RE::NiPointer<RE::NiAVObject> detached;
                from->DetachChild(clone.get(), detached);
            }
            node->AttachChild(clone.get(), true);
            clone->SetAppCulled(false);
        }
    }  // namespace

    bool Showing() { return g_held.active; }

    namespace {
        // Atomic because the two sides are different threads
        std::atomic<bool> g_shieldRowActive{ false };
    }

    void SetShieldRowActive(bool a_active) {
        g_shieldRowActive.store(a_active, std::memory_order_relaxed);
    }

    bool ShieldRowActive() {
        return g_shieldRowActive.load(std::memory_order_relaxed);
    }

    namespace {
    void ClearPreview() {
        if (!g_held.active) {
            return;
        }
        auto* const actor = g_held.actor.get().get();
        if (!actor) {
            spdlog::debug("weapon preview: actor gone before teardown; "
                          "dropping the record for slot {}.", g_held.slot);
            g_held = Held{};
            return;
        }

        bool detached = false;
        bool stillOurs = false;
        ForEachBiped(actor, [&](RE::BipedAnim* a_biped, bool) {
            if (g_held.slot >= 42u) {
                return;
            }
            auto& obj = a_biped->objects[g_held.slot];
            if (obj.item != g_held.weapon) {
                return;
            }
            stillOurs = true;
            REAug::ClearWeaponPart(a_biped, g_held.slot);
            detached = true;
        });

        if (detached || !stillOurs) {
            if (WorthSaying(g_held.slot, Decline::kNone, g_held.weapon)) {
                spdlog::debug(
                    "weapon preview: released slot {} ('{}') - {}.", g_held.slot,
                    g_held.weapon && g_held.weapon->GetName() ? g_held.weapon->GetName()
                                                              : "?",
                    detached ? "took it down" : "a rebuild had already taken it");
            }
            if (g_held.displaced) {
                spdlog::debug("weapon preview: restoring the player's own '{}' to "
                              "slot {} (was {}).",
                              g_held.displaced->GetName() ? g_held.displaced->GetName()
                                                          : "?",
                              g_held.slot,
                              g_held.displacedDrawn ? "drawn" : "sheathed");
                REAug::RestoreDisplacedWeapon(actor, g_held.displaced,
                                              g_held.displacedDrawn);
            }
            g_held = Held{};
        } else {
            spdlog::warn("weapon preview: slot {} is still ours and the detach did "
                         "not run; keeping the record so the next pass retries.",
                         g_held.slot);
        }
    }
    }  // namespace

    void ReassertAfterRefresh(RE::Actor* a_actor) {
        if (!g_held.active || !a_actor || g_held.actor.get().get() != a_actor ||
            SlotHoldsOurs(a_actor, g_held.slot, g_held.weapon)) {
            return;
        }
        Show(a_actor, g_held.weapon, g_held.cls);
    }

    void Clear() { ClearPreview(); }

    Decline Show(RE::Actor* a_actor, RE::TESForm* a_weapon,
                 WeaponClass a_class) {
        const auto slot = BipedSlotForClass(a_class);
        const bool haveActor =
            a_actor != nullptr && a_actor->GetBiped1(false).get() != nullptr;

        // Does the record claim this exact slot on this exact actor?
        const bool claimed = g_held.active && g_held.weapon == a_weapon &&
                             g_held.slot == slot &&
                             g_held.actor.get().get() == a_actor;

        const bool stillUp = claimed && SlotHoldsOurs(a_actor, slot, a_weapon);

        auto* const held = SlotItem(a_actor, slot);
        const bool  ours = g_held.active && g_held.slot == slot &&
                          g_held.actor.get().get() == a_actor &&
                          held != nullptr && held == g_held.weapon;

        const bool isAmmoDim = slot == 41u;
        auto* const realPiece =
            !haveActor ? nullptr
                       : (isAmmoDim
                              ? static_cast<RE::TESForm*>(a_actor->GetCurrentAmmo())
                              : a_actor->GetEquippedObject(false));
        // Between previews the real piece is down and in no slot, so the first preview's record of it carries over
        const bool carrying = !isAmmoDim && realPiece != nullptr && realPiece != a_weapon && g_held.active &&
                              g_held.displaced == realPiece && g_held.actor.get().get() == a_actor;
        const std::uint32_t realSlot = carrying ? g_held.displacedSlot : StagedSlotOf(a_actor, realPiece);
        const bool          mayDisplace =
            carrying || (realPiece != nullptr && realPiece != a_weapon && realSlot != kNoSlot &&
                         MayDisplaceWorn(true, realPiece->IsWeapon() || realPiece->IsAmmo(), realSlot));

        const bool slotTaken = haveActor && held != nullptr && !ours &&
                               !(mayDisplace && realSlot == slot);

        const auto verdict =
            ShouldShow(haveActor, a_weapon != nullptr, slot, slotTaken, stillUp);
        if (verdict != Decline::kNone) {
            if (WorthSaying(slot, verdict, a_weapon)) {
                spdlog::debug("weapon preview: declined for slot {} - {}.", slot,
                              Why(verdict));
            }
            if (verdict != Decline::kAlreadyShowing) {
                Clear();  // whatever was up is not what is wanted now
            }
            return verdict;
        }

        RE::TESForm*  displaced      = nullptr;
        bool          displacedDrawn = false;
        std::uint32_t displacedSlot  = 0;
        if (mayDisplace) {
            displaced     = realPiece;
            displacedSlot = realSlot;
            const bool renewing = g_held.active && g_held.displaced == displaced;
            if (renewing) {
                displacedDrawn = g_held.displacedDrawn;
                g_held.displaced = nullptr;
            } else if (displaced->IsAmmo()) {
                displacedDrawn = false;
                spdlog::debug("weapon preview: displacing the player's own ammo "
                              "'{}' from slot {} (a quiver has no drawn state).",
                              displaced->GetName() ? displaced->GetName() : "?",
                              displacedSlot);
            } else {
                auto* const weap = displaced->As<RE::TESObjectWEAP>();
                const auto  realClass =
                    weap ? ClassFromAnimType(static_cast<std::uint8_t>(
                               weap->weaponData.animationType.underlying()))
                         : std::nullopt;
                auto* const state = a_actor->AsActorState();
                const bool  drawn = state && state->IsWeaponDrawn();
                const auto  node =
                    realClass ? REAug::WeaponParentNodeName(a_actor, *realClass,
                                                            WeaponHand::Right)
                              : std::string{};
                displacedDrawn = PreserveDrawnWeaponPlacement(drawn, node);
                spdlog::debug("weapon preview: displacing the player's own '{}' "
                              "from slot {} (state {}, node '{}' -> restore {}).",
                              displaced->GetName() ? displaced->GetName() : "?",
                              displacedSlot, drawn ? "drawn" : "sheathed",
                              node.empty() ? "<none>" : node.c_str(),
                              displacedDrawn ? "drawn" : "sheathed");
            }
        }

        ClearPreview();  // one at a time - and this restores any earlier displacement

        if (displaced) {
            ForEachBiped(a_actor, [&](RE::BipedAnim* a_biped, bool) {
                if (a_biped->objects[displacedSlot].item == displaced) {
                    REAug::ClearWeaponPart(a_biped, displacedSlot);
                }
            });
        }

        if (isAmmoDim) {
            REAug::AttachAmmoForPreview(a_actor, a_weapon);
        } else {
            REAug::AttachWeaponForPreview(a_actor, a_weapon, /*leftHand*/ false);
            if (displacedDrawn) {
                REAug::DrawStagedWeapon(a_actor, a_weapon, a_class);
                if (auto* const weap = a_weapon->As<RE::TESObjectWEAP>(); weap && weap->IsStaff()) {
                    StaffToHand(a_actor, slot);
                }
            }
        }

        OS::CameraFrame::HoldForModelSwap();

        g_held.actor          = a_actor->GetHandle();
        g_held.weapon         = a_weapon;
        g_held.slot           = slot;
        g_held.active         = true;
        g_held.displaced      = displaced;
        g_held.displacedDrawn = displacedDrawn;
        g_held.displacedSlot  = displacedSlot;
        g_held.cls            = a_class;
        spdlog::debug("weapon preview: hung '{}' on slot {} ({}){}.",
                      a_weapon->GetName() ? a_weapon->GetName() : "?", slot,
                      displacedDrawn ? "drawn, into the hand" : "sheathed",
                      claimed ? " - RE-ATTACH, a rebuild had taken it" : "");
        g_said = LastSaid{};
        return Decline::kNone;
    }
}  // namespace OS::WeaponPreview
