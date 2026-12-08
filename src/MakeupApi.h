#pragma once

#include "MakeupPlan.h"

#include <cstdint>
#include <string>
#include <vector>

namespace RE {
    class Actor;
}

// The player's tint mask layers, which is what makeup actually is
namespace OS::MakeupApi {
    enum class Status : std::uint8_t {
        kNoPlayer,      // no player singleton yet
        kNotThePlayer,  // the edit target is a follower, which has no such list
        kEmptyList,     // the player has one and it is empty
        kReady,
    };

    [[nodiscard]] Status GetStatus(RE::Actor* a_actor);

    [[nodiscard]] bool IsPlayer(RE::Actor* a_actor);

    // The slots this character actually has, in list order
    [[nodiscard]] std::vector<MakeupPlan::Layer> Layers(RE::Actor* a_actor);

    // Every layer's current appearance, read straight off the live masks
    [[nodiscard]] MakeupPlan::Snapshot Read(RE::Actor* a_actor);

    // Write a batch of layers and re-tint the face once, at the end
    void Write(RE::Actor* a_actor, const std::vector<std::size_t>& a_indices,
               const MakeupPlan::Snapshot& a_state);

    // Put the whole list back to a snapshot, writing only what differs.
    void Restore(RE::Actor* a_actor, const MakeupPlan::Snapshot& a_from,
                 const MakeupPlan::Snapshot& a_to);

    void SyncBodyToSkinTone(RE::Actor* a_actor);

    // Paint the body from a colour the caller already has, with no live list involved at all
    void PaintBodyFromTint(RE::Actor* a_actor, const OverlayPlan::Rgb& a_tint,
                           float a_strength);

    // ---- holding a skin tone against the head build -------------------------
    void HoldSkinTone(const OverlayPlan::Rgb& a_tint, float a_strength);
    void ReleaseSkinTone();  // a load restores the character's own colour
    [[nodiscard]] bool HoldsSkinTone();
    // What is held, for the co-save
    [[nodiscard]] bool HeldSkinTone(OverlayPlan::Rgb& a_tint, float& a_strength);
    // Main thread, from the head-build hook
    void ReassertSkinTone(RE::Actor* a_actor);

    // A reassert cannot answer this one, and that is the whole reason this exists
    void ArmDelayedFaceRebake();

    // The game's own retint (chargen, load) binds the shared tint render target to the face; every NPC tint job is
    // drawn into that target
    void PrivatiseAliasedFace(RE::Actor* a_actor);

    // The head-build edge, and it does not require a held tone
    void ArmFaceRebakeAfterHeadBuild();

    // Called from the world tick
    void RunDelayedFaceRebake(RE::Actor* a_actor);

    // Disarm the face watch and keep it disarmed for a_milliseconds
    void StandDownFaceWatch(int a_milliseconds);

    void NoteHeadEditorClosed(RE::Actor* a_actor);

    // Mirror the live tint list into the character's saved tint layers, the copy on the player's own actor base that
    // the character editor's init rebuilds the list from and the vanilla save carries
    void SyncSavedLayers(RE::Actor* a_actor, bool a_editorClosing);

    // Instruments, debug level, one line each
    void DumpWorn(RE::Actor* a_actor, const char* a_where);
    void DumpSavedLayers(RE::Actor* a_actor, const char* a_where);

    void NoteHeartbeat(RE::Actor* a_actor);
    void NoteOwnWrite(RE::Actor* a_actor);
    void NoteEditorOpened();

    void NoteEditorClosed(RE::Actor* a_actor);

    // Rebuild the player's live tint list to the current race's slots, the way the character editor's init does it,
    // through the engine's own function on both builds (SE 39610 / AE 40696)
    bool RebuildListForRace(RE::Actor* a_actor, bool a_switched);

    // Rebuild the player's baked face tint texture from the live tint list
    void RebakeFaceTint();
    void ArmFaceRebake();      // at kPostLoadGame; also opens the 20 s window
    void RunOwedFaceRebake();  // from the head-build hook, so it lands after the build
    void CancelFaceRebake();   // an apply owns the face; debt and window are void
    [[nodiscard]] bool FaceRebakeWindowOpen();

    [[nodiscard]] std::string ListOrigin(RE::Actor* a_actor);

    // A cheap identity of the live list: its length folded with every mask pointer
    [[nodiscard]] std::uint64_t Fingerprint(RE::Actor* a_actor);
}  // namespace OS::MakeupApi
