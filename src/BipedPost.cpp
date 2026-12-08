#include "BipedPost.h"
#include "BipedHooks.h"  // StyledCoverage: a styled piece's claim on the ears, which the head sweep leaves hidden

#include "MeasuredGhosts.h"
#include "OutfitSession.h"
#include "REAugments.h"
#include "Settings.h"
#include "SlotMask.h"
#include "VersionCheck.h"  // IdOk - membership, not "REL gave me an address"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

namespace OS::BipedPost {
    namespace {
        RE::BipedAnim* CurrentPlayerBiped() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return nullptr;
            }
            return player->GetCurrentBiped().get();
        }
    }

    void RestoreRealItems(RE::BipedAnim* a_biped, std::uint32_t a_touchedMask,
                          RE::TESObjectARMO* const* a_realWorn, RE::TESObjectARMO* a_nakedSkin) {
        if (!a_touchedMask) {
            return;
        }
        if (!a_biped) {
            spdlog::debug("restore: no biped this pass.");
            return;
        }
        for (std::uint32_t bit = 0; bit < 32; ++bit) {
            if (!((a_touchedMask >> bit) & 1u)) {
                continue;
            }
            auto&       obj = a_biped->objects[bit];
            // Nothing staged at all: leave the empty slot alone (attachment
            // slots with no worn item and no injection).
            if (!obj.item && !obj.part) {
                continue;
            }
            auto* const want = a_realWorn[bit] ? a_realWorn[bit] : a_nakedSkin;
            if (obj.item == want || !want) {
                continue;
            }
            spdlog::debug("restore: slot {} item {:08X} -> {} {:08X}", bit,
                          obj.item ? obj.item->GetFormID() : 0,
                          a_realWorn[bit] ? "real" : "skin", want->GetFormID());
            obj.item = want;  // .part / .partClone keep showing the outfit
        }
        if (Settings::GetSingleton().dumpBiped) {
            DumpBipedObjects("after-restore", a_biped);
        }
    }

    namespace {
        struct HiddenScabbard {
            std::uint32_t                actor;
            std::uint32_t                slot;
            RE::NiPointer<RE::NiAVObject> node;
        };

        std::mutex g_scabbardLock;
        std::vector<HiddenScabbard> g_hiddenScabbards;

        RE::NiAVObject* FindSiblingScabbard(RE::NiAVObject* a_clone) {
            auto* const parent = a_clone ? a_clone->parent : nullptr;
            if (!parent) {
                return nullptr;
            }
            RE::NiAVObject* match = nullptr;
            for (const auto& child : parent->GetChildren()) {
                auto* const node = child.get();
                if (node && node != a_clone && node->name == "Scb") {
                    if (match) {
                        return nullptr;  // Can't tell which sheath belongs to this weapon.
                    }
                    match = node;
                }
            }
            return match;
        }

        void RestoreScabbards(RE::ActorHandle a_actor, std::uint64_t a_mask) {
            const auto actor = a_actor.native_handle();
            std::scoped_lock lock(g_scabbardLock);
            std::erase_if(g_hiddenScabbards, [&](const HiddenScabbard& a_entry) {
                if (a_entry.actor != actor ||
                    (!(a_mask & (1ull << a_entry.slot)) && a_entry.node->parent)) {
                    return false;
                }
                a_entry.node->GetFlags().reset(RE::NiAVObject::Flag::kHidden);
                return true;
            });
        }
    }

    void ResetPreviewScabbards() {
        std::scoped_lock lock(g_scabbardLock);
        for (const auto& entry : g_hiddenScabbards) {
            entry.node->GetFlags().reset(RE::NiAVObject::Flag::kHidden);
        }
        g_hiddenScabbards.clear();
    }

    void CullPreviewEquipment(RE::Actor* a_actor, std::uint64_t a_mask) {
        auto handle = a_actor->GetHandle();
        RestoreScabbards(handle, ~a_mask);
        const auto actor = handle.native_handle();
        auto* const biped = a_actor->GetCurrentBiped().get();
        if (!biped || !a_mask) {
            return;
        }

        CullObjectNodes(biped, a_mask);
        std::scoped_lock lock(g_scabbardLock);
        constexpr auto count = static_cast<std::uint32_t>(RE::BIPED_OBJECTS::kTotal);
        for (std::uint32_t slot = 0; slot < count; ++slot) {
            const auto& object = biped->objects[slot];
            if (!(a_mask & (1ull << slot)) || !object.item || !object.item->IsWeapon()) {
                continue;
            }
            auto* const scabbard = FindSiblingScabbard(object.partClone.get());
            if (!scabbard || scabbard->GetFlags().any(RE::NiAVObject::Flag::kHidden)) {
                continue;
            }
            // A shared attachment parent doesn't identify the sheath's weapon.
            bool sharedParent = false;
            for (std::uint32_t other = 0; other < count; ++other) {
                const auto& candidate = biped->objects[other];
                if (other != slot && candidate.item && candidate.item->IsWeapon() &&
                    candidate.partClone && candidate.partClone->parent == scabbard->parent) {
                    sharedParent = true;
                    break;
                }
            }
            if (sharedParent) {
                continue;
            }
            g_hiddenScabbards.push_back({ actor, slot, RE::NiPointer<RE::NiAVObject>(scabbard) });
            scabbard->GetFlags().set(RE::NiAVObject::Flag::kHidden);
        }
    }

    void QueuePreviewEquipmentCull(RE::ActorHandle a_actor) {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([a_actor] {
                if (const auto actor = a_actor.get()) {
                    const auto mask = OutfitSession::GetSingleton().PreviewEquipmentSuppressionMask(actor.get());
                    CullPreviewEquipment(actor.get(), mask);
                }
            });
        }
    }

    void CullObjectNodes(RE::BipedAnim* a_biped, std::uint64_t a_objectMask) {
        if (!a_biped || !a_objectMask) {
            return;
        }
        constexpr auto count = static_cast<std::uint32_t>(RE::BIPED_OBJECTS::kTotal);
        for (std::uint32_t slot = 0; slot < count; ++slot) {
            if (!((a_objectMask >> slot) & 1ull)) {
                continue;
            }
            auto* const node = a_biped->objects[slot].partClone.get();
            if (!node) {
                if (Settings::GetSingleton().dumpBiped) {
                    spdlog::debug("hide: biped object {} asked to cull, nothing staged there.",
                                 slot);
                }
                continue;
            }
            if (!node->GetFlags().any(RE::NiAVObject::Flag::kHidden)) {
                node->GetFlags().set(RE::NiAVObject::Flag::kHidden);
                spdlog::debug("hide: culled node for biped object {}.", slot);
            } else if (Settings::GetSingleton().dumpBiped) {
                spdlog::debug("hide: biped object {} was already hidden.", slot);
            }
        }
    }

    void QueueObjectNodeCull(RE::ActorHandle a_actor, std::uint64_t a_objectMask) {
        auto* task = SKSE::GetTaskInterface();
        if (!task || !a_objectMask) {
            return;
        }
        const auto mask   = a_objectMask;
        const auto handle = a_actor;
        task->AddTask([handle, mask] {
            auto       ptr   = handle.get();
            RE::Actor* actor = ptr.get();
            if (!actor) {
                return;
            }
            CullObjectNodes(actor->GetCurrentBiped().get(), mask);
        });
    }

    void ShowObjectNodes(RE::BipedAnim* a_biped, std::uint64_t a_objectMask) {
        if (!a_biped || !a_objectMask) {
            return;
        }
        constexpr auto count = static_cast<std::uint32_t>(RE::BIPED_OBJECTS::kTotal);
        for (std::uint32_t slot = 0; slot < count; ++slot) {
            if (!((a_objectMask >> slot) & 1ull)) {
                continue;
            }
            if (auto* const node = a_biped->objects[slot].partClone.get();
                node && node->GetFlags().any(RE::NiAVObject::Flag::kHidden)) {
                node->GetFlags().reset(RE::NiAVObject::Flag::kHidden);
                spdlog::debug("hide: restored node for biped object {}.", slot);
            }
        }
    }

    void QueueObjectNodeShow(RE::ActorHandle a_actor, std::uint64_t a_objectMask) {
        auto* task = SKSE::GetTaskInterface();
        if (!task || !a_objectMask) {
            return;
        }
        const auto mask   = a_objectMask;
        const auto handle = a_actor;
        task->AddTask([handle, mask] {
            auto       ptr   = handle.get();
            RE::Actor* actor = ptr.get();
            const auto stillHidden = actor ?
                OutfitSession::GetSingleton().PreviewEquipmentSuppressionMask(actor) : 0;
            const auto showMask = mask & ~stillHidden;
            RestoreScabbards(handle, showMask);
            if (actor) {
                ShowObjectNodes(actor->GetCurrentBiped().get(), showMask);
            }
        });
    }

    void CullNodes(RE::BipedAnim* a_biped, std::uint32_t a_hiddenAttachmentMask) {
        CullObjectNodes(a_biped, a_hiddenAttachmentMask);
    }

    void QueueNodeCull(RE::ActorHandle a_actor, std::uint32_t a_hiddenAttachmentMask) {
        QueueObjectNodeCull(a_actor, a_hiddenAttachmentMask);
    }

    void RestoreDismemberPartitions(RE::Actor* a_actor, std::uint32_t a_slots) {
        if (!a_actor || a_slots == 0) {
            return;
        }
        static const bool s_idOk = [] {
            constexpr REL::RelocationID kUpdate{ 15576, 15753 };
            if (OS::VersionCheck::IdOk(kUpdate)) {
                return true;
            }
            spdlog::error(
                "dismember: UpdateDismemberPartion id {} is missing from this Address Library, so a hidden helmet "
                "still hides the ears",
                          kUpdate.id());
            return false;
        }();
        if (!s_idOk) {
            return;
        }

        auto* const root = a_actor->Get3D(false);
        if (!root) {
            return;
        }
        RE::BSVisit::TraverseScenegraphGeometries(
            root, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                auto* const skin = a_geom->GetGeometryRuntimeData().skinInstance.get();
                auto* const dis  = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin);
                if (!dis) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto& rd = dis->GetRuntimeData();
                if (!rd.partitions || rd.numPartitions <= 0) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                for (std::int32_t i = 0; i < rd.numPartitions; ++i) {
                    const auto slot = rd.partitions[i].slot;
                    // A body's partitions are numbered by biped slot (30 to 61), a head's a hundred on (130 head, 131 hair, 141 long
                    // hair, 142 circlet, 143 ears), which a hidden helmet's hide lives in, ear tips included
                    std::uint32_t bit = 0;
                    if (slot >= 30u && slot <= 61u) {
                        bit = static_cast<std::uint32_t>(slot - 30u);
                    } else if (slot >= 130u && slot <= 143u) {
                        bit = static_cast<std::uint32_t>(slot - 130u);
                    } else {
                        continue;  // section caps and the like: not our space
                    }
                    if (((a_slots >> bit) & 1u) == 0) {
                        continue;
                    }
                    if (rd.partitions[i].visible) {
                        continue;  // already on; nothing to put back
                    }
                    dis->UpdateDismemberPartion(slot, true);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
    }

    namespace {
        // One settle ladder an actor, by form ID, holding the newest pass's masks. A pass on an actor whose ladder is live begins it
        // again rather than starting another thread
        struct StyledSettle {
            std::atomic<std::uint32_t> actor{ 0 };
            std::atomic<std::uint64_t> masks{ 0 };  // restore << 32 | styled
            std::atomic<int>           ears{ 0 };
            std::atomic<std::uint32_t> generation{ 0 };
            std::atomic<bool>          live{ false };
        };
        constexpr std::size_t                     kSettleSlots = 8;
        std::array<StyledSettle, kSettleSlots>    g_styledSettles{};

        void ApplyStyledFixes(RE::Actor* a_actor, std::uint32_t a_restore, std::uint32_t a_styled, int a_ears) {
            RestoreDismemberPartitions(a_actor, a_restore);
            ShowStyledPartitions(a_actor->GetBiped1(false).get(), a_styled);
            if (a_ears > 0) {
                HideHeadPartitions(a_actor, MaskForEditorSlot(43));
            } else if (a_ears < 0) {
                RestoreDismemberPartitions(a_actor, MaskForEditorSlot(43));
            }
        }
    }  // namespace

    void ArmStyledPartitionSettle(RE::ActorHandle a_actor, std::uint32_t a_restore, std::uint32_t a_styled, int a_ears) {
        const auto ptr   = a_actor.get();
        auto*      actor = ptr.get();
        if (!actor || (a_restore == 0 && a_styled == 0 && a_ears == 0)) {
            return;
        }
        const auto id   = actor->GetFormID();
        auto&      slot = g_styledSettles[id % kSettleSlots];
        slot.actor.store(id, std::memory_order_relaxed);
        slot.masks.store((static_cast<std::uint64_t>(a_restore) << 32) | a_styled, std::memory_order_relaxed);
        slot.ears.store(a_ears, std::memory_order_relaxed);
        slot.generation.fetch_add(1, std::memory_order_release);
        if (slot.live.exchange(true, std::memory_order_acq_rel)) {
            return;  // the live ladder starts over with these
        }
        std::thread([&slot, a_actor] {
            static constexpr std::chrono::milliseconds kRungs[] = {
                std::chrono::milliseconds(150), std::chrono::milliseconds(400), std::chrono::milliseconds(1000),
                std::chrono::milliseconds(2500), std::chrono::milliseconds(5000),
            };
            std::uint32_t seen    = slot.generation.load(std::memory_order_acquire);
            auto          elapsed = std::chrono::milliseconds(0);
            for (std::size_t rung = 0; rung < std::size(kRungs);) {
                std::this_thread::sleep_for(kRungs[rung] - elapsed);
                elapsed = kRungs[rung];
                if (const auto now = slot.generation.load(std::memory_order_acquire); now != seen) {
                    seen    = now;  // a newer pass: from the bottom again
                    rung    = 0;
                    elapsed = std::chrono::milliseconds(0);
                    continue;
                }
                const auto masks = slot.masks.load(std::memory_order_relaxed);
                const auto ears  = slot.ears.load(std::memory_order_relaxed);
                if (auto* const task = SKSE::GetTaskInterface()) {
                    task->AddTask([a_actor, masks, ears] {
                        auto ptr = a_actor.get();
                        if (RE::Actor* actor = ptr.get()) {
                            ApplyStyledFixes(actor, static_cast<std::uint32_t>(masks >> 32), static_cast<std::uint32_t>(masks), ears);
                        }
                    });
                }
                ++rung;
            }
            slot.live.store(false, std::memory_order_release);
        }).detach();
    }

    void ShowStyledPartitions(RE::BipedAnim* a_biped, std::uint32_t a_styled) {
        if (!a_biped || a_styled == 0) {
            return;
        }
        constexpr REL::RelocationID kUpdate{ 15576, 15753 };
        if (!OS::VersionCheck::IdOk(kUpdate)) {
            return;
        }
        // Each styled piece once, with the slots it holds, as a piece over several slots sits in each of their objects
        std::vector<std::pair<RE::NiAVObject*, std::uint32_t>> pieces;
        for (std::uint32_t bit = 0; bit < 32; ++bit) {
            if (((a_styled >> bit) & 1u) == 0) {
                continue;
            }
            auto* const node = a_biped->objects[bit].partClone.get();
            if (!node) {
                continue;
            }
            const auto it = std::ranges::find(pieces, node, &std::pair<RE::NiAVObject*, std::uint32_t>::first);
            if (it != pieces.end()) {
                it->second |= 1u << bit;
            } else {
                pieces.emplace_back(node, 1u << bit);
            }
        }
        for (const auto& [node, own] : pieces) {
            RE::BSVisit::TraverseScenegraphGeometries(
                node, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    auto* const dis = netimmerse_cast<RE::BSDismemberSkinInstance*>(
                        a_geom->GetGeometryRuntimeData().skinInstance.get());
                    if (!dis) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto& rd = dis->GetRuntimeData();
                    if (!rd.partitions || rd.numPartitions <= 0) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    for (std::int32_t i = 0; i < rd.numPartitions; ++i) {
                        const auto slot = rd.partitions[i].slot;
                        if (rd.partitions[i].visible) {
                            continue;
                        }
                        // A partition on no body slot at all (0, as the Amulet of Mist Form's second part is authored) is part of the piece
                        // whatever is worn, but comes up hidden on a styled one, which then draws half of it
                        if (slot < 30u || (slot > 61u && (slot < 130u || slot > 143u))) {
                            dis->UpdateDismemberPartion(slot, true);
                            continue;
                        }
                        if (slot > 61u) {
                            continue;
                        }
                        const auto bit = 1u << (slot - 30u);
                        if ((a_styled & bit) != 0 && (own & bit) == 0) {
                            continue;  // another styled piece claims it, and covers it
                        }
                        dis->UpdateDismemberPartion(slot, true);
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
        }
        // The other pieces, the body above all: a body partition the gear under the style hid, that nothing drawn now covers. Worn
        // Dragonbone Boots carry calves (38) as well as feet, so the body's calves stay hidden under styled footwraps that cover only the
        // feet, leaving a gap at the shins. What covers a slot: a styled piece by the partitions its mesh carries (its biped entry may
        // still name the worn item), any other drawn piece by its addon's slots too, and never a piece by its own partitions
        {
            struct Drawn {
                RE::NiAVObject* node;
                std::uint32_t   covers;
            };
            std::vector<Drawn> drawn;
            for (std::uint32_t bit = 0; bit < 32; ++bit) {
                const auto& obj  = a_biped->objects[bit];
                auto* const node = obj.partClone.get();
                if (!node || node->GetAppCulled()) {
                    continue;
                }
                auto it = std::ranges::find(drawn, node, &Drawn::node);
                if (it == drawn.end()) {
                    drawn.push_back({ node, 0u });
                    it = std::prev(drawn.end());
                } else {
                    continue;
                }
                const bool styledPiece =
                    std::ranges::find(pieces, node, &std::pair<RE::NiAVObject*, std::uint32_t>::first) != pieces.end();
                if (!styledPiece && obj.addon) {
                    it->covers |= obj.addon->GetSlotMask().underlying();
                }
                RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (a_geom->GetAppCulled()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const dis = netimmerse_cast<RE::BSDismemberSkinInstance*>(a_geom->GetGeometryRuntimeData().skinInstance.get());
                    if (!dis) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto& rd = dis->GetRuntimeData();
                    for (std::int32_t i = 0; rd.partitions && i < rd.numPartitions; ++i) {
                        const auto slot = rd.partitions[i].slot;
                        if (slot >= 30u && slot <= 61u && rd.partitions[i].visible) {
                            it->covers |= 1u << (slot - 30u);
                        }
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            for (const auto& self : drawn) {
                if (std::ranges::find(pieces, self.node, &std::pair<RE::NiAVObject*, std::uint32_t>::first) != pieces.end()) {
                    continue;
                }
                std::uint32_t others = 0;
                for (const auto& d : drawn) {
                    if (d.node != self.node) {
                        others |= d.covers;
                    }
                }
                RE::BSVisit::TraverseScenegraphGeometries(self.node, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    auto* const dis = netimmerse_cast<RE::BSDismemberSkinInstance*>(a_geom->GetGeometryRuntimeData().skinInstance.get());
                    if (!dis) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto& rd = dis->GetRuntimeData();
                    for (std::int32_t i = 0; rd.partitions && i < rd.numPartitions; ++i) {
                        const auto slot = rd.partitions[i].slot;
                        if (slot < 30u || slot > 61u || rd.partitions[i].visible) {
                            continue;
                        }
                        const auto bit = 1u << (slot - 30u);
                        // Only a slot the style took over: one the styled set claims, or a worn item's extra slot it no longer draws
                        if ((others & bit) != 0) {
                            continue;
                        }
                        dis->UpdateDismemberPartion(slot, true);
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
        }

    }

    void QueueShowStyledPartitions(RE::ActorHandle a_actor, std::uint32_t a_styled) {
        auto* task = SKSE::GetTaskInterface();
        if (!task || !a_styled) {
            return;
        }
        task->AddTask([a_actor, a_styled] {
            auto ptr = a_actor.get();
            if (RE::Actor* actor = ptr.get()) {
                ShowStyledPartitions(actor->GetBiped1(false).get(), a_styled);
            }
        });
    }

    void HideHeadPartitions(RE::Actor* a_actor, std::uint32_t a_slots) {
        if (!a_actor || a_slots == 0) {
            return;
        }
        constexpr REL::RelocationID kUpdate{ 15576, 15753 };
        if (!OS::VersionCheck::IdOk(kUpdate)) {
            return;
        }
        auto* const face = a_actor->GetFaceNodeSkinned();
        if (!face) {
            return;
        }
        RE::BSVisit::TraverseScenegraphGeometries(
            face, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                auto* const dis = netimmerse_cast<RE::BSDismemberSkinInstance*>(
                    a_geom->GetGeometryRuntimeData().skinInstance.get());
                if (!dis) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto& rd = dis->GetRuntimeData();
                if (!rd.partitions || rd.numPartitions <= 0) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                for (std::int32_t i = 0; i < rd.numPartitions; ++i) {
                    const auto slot = rd.partitions[i].slot;
                    if (slot < 130u || slot > 143u || !rd.partitions[i].visible) {
                        continue;
                    }
                    const auto bit = 1u << (slot - 130u);
                    if ((a_slots & bit) != 0) {
                        dis->UpdateDismemberPartion(slot, false);
                    }
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
    }

    void QueueHideHeadPartitions(RE::ActorHandle a_actor, std::uint32_t a_slots) {
        auto* task = SKSE::GetTaskInterface();
        if (!task || !a_slots) {
            return;
        }
        task->AddTask([a_actor, a_slots] {
            auto ptr = a_actor.get();
            if (RE::Actor* actor = ptr.get()) {
                HideHeadPartitions(actor, a_slots);
            }
        });
    }

    void QueueRestoreDismemberPartitions(RE::ActorHandle a_actor, std::uint32_t a_slots) {
        auto* task = SKSE::GetTaskInterface();
        if (!task || !a_slots) {
            return;
        }
        const auto slots  = a_slots;
        const auto handle = a_actor;
        task->AddTask([handle, slots] {
            auto       ptr   = handle.get();
            RE::Actor* actor = ptr.get();
            if (actor) {
                RestoreDismemberPartitions(actor, slots);
            }
        });
    }

    std::uint32_t RestoreHeadPartPartitions(RE::Actor* a_actor, const char* a_note) {
        if (!a_actor) {
            spdlog::debug("dismember: [{}] head sweep: no actor.", a_note);
            return 0;
        }
        static const bool s_idOk = [] {
            constexpr REL::RelocationID kUpdate{ 15576, 15753 };
            if (OS::VersionCheck::IdOk(kUpdate)) {
                return true;
            }
            spdlog::error("dismember: UpdateDismemberPartion id {} absent; the head "
                          "family stays as the engine left it.",
                          kUpdate.id());
            return false;
        }();
        if (!s_idOk) {
            return 0;
        }
        auto* const root = a_actor->Get3D(false);
        if (!root) {
            spdlog::debug("dismember: [{}] head sweep: actor {:08X} has NO 3D.",
                         a_note, a_actor->GetFormID());
            return 0;
        }
        std::uint32_t wornMask  = 0;
        std::uint32_t drawnMask = 0;
        std::uint32_t occupants[MeasuredGhosts::kTrackedBits]{};
        auto* const   biped = a_actor->GetBiped1(false).get();
        std::uint32_t entryDraws = 0;
        if (biped) {
            std::string held;
            for (const std::uint32_t bit : { 0u, 1u, 11u, 12u, 13u }) {
                const auto& obj = biped->objects[bit];
                if (!obj.item && !obj.partClone) {
                    continue;
                }
                auto* const node = obj.partClone.get();
                if (obj.addon && node && !node->GetAppCulled()) {
                    entryDraws |= 1u << bit;
                }
                held += fmt::format("{}{}={:08X} addon={} part={} clone={}{}", held.empty() ? "" : " | ",
                                    bit + 30, obj.item ? obj.item->GetFormID() : 0u,
                                    obj.addon ? "set" : "null", obj.part ? "set" : "null",
                                    node ? "set" : "null",
                                    node ? (node->GetAppCulled() ? " CULLED" : " drawn") : "");
            }
            spdlog::debug("dismember: [{}] third-person biped {}: {}.", a_note,
                         static_cast<const void*>(biped), held.empty() ? "no head-family entry" : held);
        }
        // A drawing piece on slot 30 covers the whole head, so the hair hide on
        // 31 belongs to it even when 31's own entry stages nothing.
        const std::uint32_t vouched = VouchedHeadCoverage(entryDraws);
        if (vouched != entryDraws) {
            spdlog::debug(
                "dismember: [{}] entry 30 draws, so it covers the hair hide on 31: entryDraws 0x{:X} -> 0x{:X}",
                         a_note, entryDraws, vouched);
        }
        for (std::uint32_t bit = 0; bit <= 13; ++bit) {
            const auto  slotMask = 1u << bit;
            auto* const armo     = a_actor->GetWornArmor(
                static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(slotMask));
            if (!armo) {
                continue;
            }
            wornMask |= slotMask;
            if (bit < MeasuredGhosts::kTrackedBits) {
                occupants[bit] = armo->GetFormID();
            }
            RE::NiAVObject* clone = biped ? biped->objects[bit].partClone.get()
                                          : nullptr;
            if (clone && !clone->GetAppCulled()) {
                drawnMask |= slotMask;
            } else if ((vouched & slotMask) != 0) {
                drawnMask |= slotMask;
                spdlog::debug(
                    "dismember: [{}] slot {} worn by {:08X} '{}' stages nothing but slot 30 draws over it, so the "
                    "hide stands",
                             a_note, bit + 30, armo->GetFormID(), armo->GetName());
            } else {
                spdlog::debug("dismember: [{}] slot {} worn by {:08X} '{}' but {} - a "
                             "ghost occupant does not own a hide.",
                             a_note, bit + 30, armo->GetFormID(), armo->GetName(),
                             clone ? "its clone is culled" : "it stages NO geometry");
            }
        }
        // A styled piece claiming the ears owns their hide as a worn one would, so the sweep leaves the ear tips pressed in under it
        drawnMask |= OS::BipedHooks::StyledCoverage(a_actor) & MaskForEditorSlot(43);
        static_assert(MeasuredGhosts::kEngineHideMask == kHeadPartMask,
                      "MeasuredGhosts::kEngineHideMask must be SlotMask.h's "
                      "kHeadPartMask; the shim drops exactly what 24220 reads.");
        auto* const race   = a_actor->GetRace();
        const auto  raceID = race ? race->GetFormID() : 0u;
        MeasuredGhosts::Publish(
            a_actor->GetFormID(), raceID, drawnMask, occupants,
            std::chrono::duration<double>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count());
        std::uint32_t touched   = 0;
        std::uint32_t geoms     = 0;
        std::uint32_t skins     = 0;
        std::uint32_t headParts = 0;
        std::uint32_t offBefore = 0;
        RE::BSVisit::TraverseScenegraphGeometries(
            root, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                ++geoms;
                auto* const skin = a_geom->GetGeometryRuntimeData().skinInstance.get();
                auto* const dis  = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin);
                if (!dis) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto& rd = dis->GetRuntimeData();
                if (!rd.partitions || rd.numPartitions <= 0) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                ++skins;
                for (std::int32_t i = 0; i < rd.numPartitions; ++i) {
                    const auto slot = rd.partitions[i].slot;
                    if (slot < 130u || slot > 143u) {
                        continue;  // the body-slot restorer's space, or caps
                    }
                    ++headParts;
                    if (rd.partitions[i].visible) {
                        continue;
                    }
                    ++offBefore;
                    const auto bipedBit = 1u << (slot - 130u);
                    if ((drawnMask & bipedBit) != 0) {
                        continue;  // a worn piece that draws owns this hide
                    }
                    dis->UpdateDismemberPartion(slot, true);
                    touched |= bipedBit;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        spdlog::debug(
            "dismember: [{}] head sweep: actor {:08X} race {:08X}, {} geom(s), {} dismember skin(s), {} head "
            "partition(s), {} off, worn 0x{:X} drawn 0x{:X}, re-enabled 0x{:X}",
                     a_note, a_actor->GetFormID(), raceID, geoms, skins, headParts,
                     offBefore, wornMask, drawnMask, touched);
        return touched;
    }

    void QueueRestoreHeadPartPartitions(RE::ActorHandle a_actor, const char* a_note) {
        auto* task = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        const auto handle = a_actor;
        task->AddTask([handle, a_note] {
            auto       ptr   = handle.get();
            RE::Actor* actor = ptr.get();
            if (actor) {
                RestoreHeadPartPartitions(actor, a_note);
            }
        });
    }

    namespace {
        std::atomic<int> g_headSettleThreads{ 0 };
    }  // namespace

    bool HeadSettleActive() {
        return g_headSettleThreads.load(std::memory_order_acquire) > 0;
    }

    void ArmHeadPartitionSettle(RE::ActorHandle a_actor) {
        // A watcher thread posting single tasks, the ArmBaseWatch posture
        if (g_headSettleThreads.fetch_add(1, std::memory_order_acq_rel) >= 3) {
            g_headSettleThreads.fetch_sub(1, std::memory_order_acq_rel);
            spdlog::debug("dismember: head settle ladder not armed, three already live.");
            return;
        }
        std::thread([a_actor] {
            struct Rung {
                std::chrono::milliseconds at;
                const char*               note;
            };
            static constexpr Rung kRungs[] = {
                { std::chrono::milliseconds(1000), "ladder+1s" },
                { std::chrono::milliseconds(2500), "ladder+2.5s" },
                { std::chrono::milliseconds(5000), "ladder+5s" },
                { std::chrono::milliseconds(8000), "ladder+8s" },
                { std::chrono::milliseconds(12000), "ladder+12s" },
                { std::chrono::milliseconds(20000), "ladder+20s" },
                { std::chrono::milliseconds(30000), "ladder+30s" },
            };
            auto elapsed = std::chrono::milliseconds(0);
            for (const auto& rung : kRungs) {
                std::this_thread::sleep_for(rung.at - elapsed);
                elapsed = rung.at;
                if (auto* const task = SKSE::GetTaskInterface()) {
                    const auto  handle = a_actor;
                    const char* note   = rung.note;
                    task->AddTask([handle, note] {
                        auto       ptr   = handle.get();
                        RE::Actor* actor = ptr.get();
                        if (actor) {
                            RestoreHeadPartPartitions(actor, note);
                        } else {
                            spdlog::debug("dismember: [{}] head sweep: actor gone.", note);
                        }
                    });
                }
            }
            g_headSettleThreads.fetch_sub(1, std::memory_order_acq_rel);
        }).detach();
    }

    void DumpBipedObjects(const char* a_when, RE::BipedAnim* a_biped) {
        auto* const current = CurrentPlayerBiped();
        auto* const player  = RE::PlayerCharacter::GetSingleton();
        auto* const third   = player ? player->GetBiped1(false).get() : nullptr;
        spdlog::debug("[dump {}] awmBiped={} currentBiped={} match={} thirdPerson={}", a_when,
                     static_cast<const void*>(a_biped), static_cast<const void*>(current),
                     a_biped == current, static_cast<const void*>(third));

        auto* const biped = a_biped ? a_biped : current;
        if (!biped) {
            spdlog::debug("[dump {}] no biped.", a_when);
            return;
        }
        for (std::size_t i = 0; i < static_cast<std::size_t>(RE::BIPED_OBJECTS::kTotal); ++i) {
            const auto& obj  = biped->objects[i];
            auto* const item = obj.item;
            auto* const node = obj.partClone.get();
            if (!item && !node) {
                continue;
            }
            const char* name = "?";
            int         at   = -1;
            if (item && item->Is(RE::FormType::Armor)) {
                name = item->GetName();
                at   = static_cast<int>(item->As<RE::TESObjectARMO>()->GetArmorType());
            }
            spdlog::debug("[dump {}] slot {:2}: item={:08X} '{}' armorType={} ({}) partClone={}",
                         a_when, i, item ? item->GetFormID() : 0, name, at,
                         at == 0 ? "Light" : at == 1 ? "Heavy" : "-",
                         static_cast<const void*>(node));
        }
    }
}  // namespace OS::BipedPost
