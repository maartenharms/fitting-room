#pragma once

#include "OutfitSession.h"
#include "SceneGuard.h"

// A gated per-actor NPC lookup shared by the render hooks (BipedHooks' HandleWornPass + GetWornMaskThunk, and
// WeaponHooks' LoadPartThunk NPC arm)
namespace OS {
    // A gated per-actor NPC lookup for the render hooks
    struct NpcLookup {
        std::shared_ptr<const ActorRenderSnapshot> snapshot;
        const ResolvedNpcDisplay* entry{ nullptr };
        RE::Actor*    actor{ nullptr };
        std::uint32_t baseFormID{ 0 };
    };

    [[nodiscard]] inline NpcLookup LookupAssignedNpc(OutfitSession&      a_session,
                                                      RE::TESObjectREFR* a_owner) noexcept {
        NpcLookup lk;

        if (a_session.NpcRenderCount() == 0 || SceneGuard::Active()) {
            return lk;
        }

        lk.snapshot = a_session.RenderSnapshot();
        if (!lk.snapshot || lk.snapshot->empty()) {
            return lk;
        }

        lk.actor              = a_owner ? a_owner->As<RE::Actor>() : nullptr;
        RE::TESNPC* npcBase   = lk.actor ? lk.actor->GetActorBase() : nullptr;
        if (!npcBase) {
            return lk;
        }
        lk.baseFormID = npcBase->GetFormID();

        const auto it = lk.snapshot->find(lk.baseFormID);
        if (it == lk.snapshot->end()) {
            return lk;
        }
        lk.entry = &it->second;
        return lk;
    }
}  // namespace OS
