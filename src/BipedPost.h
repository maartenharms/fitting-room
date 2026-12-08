#pragma once

#include "Outfit.h"

namespace OS::BipedPost {
    // Put the real worn armor back into objects[slot].item for every slot in a_touchedMask, leaving .part/.partClone
    // showing the outfit
    void RestoreRealItems(RE::BipedAnim* a_biped, std::uint32_t a_touchedMask,
                          RE::TESObjectARMO* const* a_realWorn,
                          RE::TESObjectARMO* a_nakedSkin);

    void DumpBipedObjects(const char* a_when, RE::BipedAnim* a_biped);

    void CullNodes(RE::BipedAnim* a_biped, std::uint32_t a_hiddenAttachmentMask);
    void QueueNodeCull(RE::ActorHandle a_actor, std::uint32_t a_hiddenAttachmentMask);

    // Generalized biped-object cull used by the transient Presets preview
    void CullObjectNodes(RE::BipedAnim* a_biped, std::uint64_t a_objectMask);
    void QueueObjectNodeCull(RE::ActorHandle a_actor, std::uint64_t a_objectMask);

    // Hide preview equipment and any separate weapon sheath it owns.
    void CullPreviewEquipment(RE::Actor* a_actor, std::uint64_t a_mask);
    void QueuePreviewEquipmentCull(RE::ActorHandle a_actor);
    void ResetPreviewScabbards();

    // Symmetric restore for preview-only culls
    void ShowObjectNodes(RE::BipedAnim* a_biped, std::uint64_t a_objectMask);
    void QueueObjectNodeShow(RE::ActorHandle a_actor, std::uint64_t a_objectMask);

    // Put back the skin a real piece that isn't drawing took with it, hidden or stood in for by a style: body partitions by slot (30 to
    // 61) and the head's (130 to 143)
    void RestoreDismemberPartitions(RE::Actor* a_actor, std::uint32_t a_slots);

    void QueueRestoreDismemberPartitions(RE::ActorHandle a_actor, std::uint32_t a_slots);

    // Styled pieces drawn whole, as they're authored: the partitions the engine hid on them for what's really worn put back, all but those
    // another styled piece claims, which hides them as a worn one would. Real leg wear claiming the calves can't take a styled shoe's shin
    void ShowStyledPartitions(RE::BipedAnim* a_biped, std::uint32_t a_styled);
    void QueueShowStyledPartitions(RE::ActorHandle a_actor, std::uint32_t a_styled);

    // The style pass's partition fixes, run again over the next few seconds, as a styled piece's 3D loads after the pass and the engine
    // hides its partitions as it attaches. One ladder an actor, begun again by each pass, with that pass's masks.
    // a_ears: 1 hides the ear partition, -1 shows it, 0 leaves it
    void ArmStyledPartitionSettle(RE::ActorHandle a_actor, std::uint32_t a_restore, std::uint32_t a_styled, int a_ears);

    // Hide the head's own partitions (130 + slot) for these slots, on the face alone, as the engine does for a worn piece claiming
    // them, e.g. the ear tips (143) under a styled helmet that claims the ears
    void HideHeadPartitions(RE::Actor* a_actor, std::uint32_t a_slots);
    void QueueHideHeadPartitions(RE::ActorHandle a_actor, std::uint32_t a_slots);

    std::uint32_t RestoreHeadPartPartitions(RE::Actor* a_actor, const char* a_note);
    void          QueueRestoreHeadPartPartitions(RE::ActorHandle a_actor, const char* a_note);

    void               ArmHeadPartitionSettle(RE::ActorHandle a_actor);
    [[nodiscard]] bool HeadSettleActive();
}  // namespace OS::BipedPost
