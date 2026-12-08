#pragma once

namespace OS::EditorWindow {
    // The Outfit Slots editor, hosted as a FUCK IWindow (Phase 3)
    void Register();

    [[nodiscard]] bool IsOpen();
    [[nodiscard]] bool WantsTextInput();
    // The editor was opened over Screen Archer Menu, so SAM framed this shot and owns the camera, and the wheel is
    // passed through for SAM's zoom
    [[nodiscard]] bool OpenedFromSam();

    // The preview grid's per-present pump: release last present's evicted FUCK handles, then drain the build queue
    void PumpPreviews();

    void Toggle();        // gated open/close, marshaled to the main thread
    // Open if a menu HostGuard allows is up - for the seamstone, the
    // OutfitSlots_Open mod-event, and the SAM Papyrus entry.
    void RequestOpen();
    void RequestClose(bool a_openRaceMenu = false);  // close from the render thread (the on-screen Close button)

    // Close, but ask first when there is unpaid work to lose
    void RequestCloseAsking(bool a_openRaceMenu = false);

    void RequestRestage();
}  // namespace OS::EditorWindow
