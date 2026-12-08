#pragma once

#include "ProfileCodec.h"

#include <atomic>
#include <memory>
#include <string>

namespace RE {
    class Actor;
}

// The capture half of W1: read every block off the live actor into a ProfileCodec::Profile and save it through
// ProfileStore
namespace OS::ProfileCapture {
    // Capture a_player into a profile named a_name and save it
    void Capture(RE::Actor* a_player, const std::string& a_name,
                 bool a_captureFace);

    // The synchronous block reads alone - everything Capture reads off the live actor except the face - handed back for
    // callers that pair them with a face of their own
    [[nodiscard]] ProfileCodec::Profile SnapshotBlocks(RE::Actor* a_player,
                                                       const std::string& a_name);

    [[nodiscard]] bool FacePending(const std::string& a_name);

    // The scratch Exported jslot the face is kept in while presets are tried on, so the first can be taken back
    inline constexpr const char* kUndoFace = "FR_UndoFace";

    // Saves the face as it is now to kUndoFace through CharGen.SaveCharacter. The flag is set once the VM has answered
    [[nodiscard]] std::shared_ptr<std::atomic<bool>> SaveUndoFace();

    // Whether kUndoFace is on disk
    [[nodiscard]] bool UndoFaceSaved();

    void OnRevert();

    // Export the player's head as RaceMenu's external-character trio: CharGen\Exported\<name>.jslot always, plus
    // <name>.nif and .dds through skee's own export task when RaceMenu's bEnableHeadExport is on
    void ExportHeadTrio(const std::string& a_name);

    [[nodiscard]] bool ExportPending();

    // Reconcile faceless profiles against CharGen\Exported: one whose own FR_ jslot exists gains its face block, since
    // that jslot was captured under this profile's name and is its face by construction
    void HealFacelessFromDisk(void (*a_onHealed)() = nullptr);
}  // namespace OS::ProfileCapture
