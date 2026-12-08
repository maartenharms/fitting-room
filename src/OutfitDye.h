#pragma once

#include "PCH.h"

#include "DyeFlash.h"    // DyeFlash::Key, for the stripe flash below
#include "DyePreview.h"  // DyePreview::State, for the hover preview below
#include "Outfit.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// Per-outfit armour dye: one colour per mesh shape, painted by swapping each shape's material for a
// BSLightingShaderMaterialFacegenTint and writing its tintColor
namespace OS::OutfitDye {
    // Moved to Outfit.h so the pure DyeGrid module can take it as input.
    // Aliased here because every existing caller says OutfitDye::ShapeInfo.
    using ShapeInfo = OS::ShapeInfo;

    struct RepaintResult {
        std::size_t written{ 0 };  // materials swapped on this pass
        // Dyed slots whose geometry is STAGED but whose partClone has not been attached yet
        std::size_t pending{ 0 };
    };

    // Paint a_outfit's dye onto a_actor's live geometry
    RepaintResult Repaint(RE::Actor* a_actor, const Outfit& a_outfit);

    void QueueRepaint(RE::ActorHandle a_actor);

    // Put every displaced material back and forget them
    void Restore(RE::Actor* a_actor);

    // Drop every record without writing to any of them, releasing their material references
    void Clear();

    // The shapes currently on a_actor, for the editor's channel labels
    [[nodiscard]] std::vector<ShapeInfo> SnapshotShapes(RE::FormID a_actor);

    // Light the shapes one dye stripe owns
    std::size_t FlashChannel(RE::Actor* a_actor, const DyeFlash::Key& a_key);
    void        EndFlash();
    [[nodiscard]] bool FlashActive();

    std::size_t FlashNode(RE::Actor* a_actor, const char* a_nodeName);

    std::size_t FlashHeadPart(RE::Actor* a_actor, const char* a_partEditorId,
                              std::size_t a_channel);

    std::size_t ArmRequip(RE::Actor* a_actor, std::uint32_t a_slotMask,
                          bool a_logEmpty = true);

    // The nodes the changed slots hang off, deduped, for hanging art on a garment rather than the actor
    [[nodiscard]] std::vector<RE::NiAVObject*> RequipSlotNodes(RE::Actor* a_actor,
                                                               std::uint32_t a_slotMask);

    // Drive one frame. a_mix is 0 for "exactly as recorded" and 1 for "fully at the peak", and it is clamped to that
    // range rather than trusted
    void PulseRequip(float a_mix, const RE::NiColor& a_peakColour);

    // Put every recorded shape back. Safe when nothing is armed.
    void EndRequip();

    [[nodiscard]] bool RequipActive();

    [[nodiscard]] std::size_t RequipLiveShapes();

    void PulseFlash(float a_mult);

    void ArmPassDump();

    // The hover dye preview: a transient overlay the walk consults ahead of the staged channel, in the
    // ApparelPreviewSignal shape
    void SetDyePreview(const DyePreview::State& a_state);
    void ClearDyePreview();
}  // namespace OS::OutfitDye
