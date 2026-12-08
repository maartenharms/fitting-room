#pragma once

namespace OS::EditorUI {
    void OnOpen(bool a_restage = false);   // begin staging from the active outfit; a restage keeps the page it's on
    void OnClose();
    void Draw(bool a_focusRail = false);   // called inside the ImGui frame (Present-hook thread)

    // The "Hide outfit" button, drawn first on the bottom bar of the page that calls it
    void DrawHideOutfitButton();

    // The Dye page's colour picker, the pane's width: saturation and brightness over a hue bar. True when it changed a_rgb
    bool DrawColourPicker(const char* a_id, float a_rgb[3]);

    // Open the editor already pointed at this actor instead of at the player
    void RequestOpenOnActor(RE::ActorHandle a_actor);

    // The current edit target's actor handle, empty when the target is the
    // player or an "(away)" assignee.
    [[nodiscard]] RE::ActorHandle CurrentNpcTargetHandle();

    [[nodiscard]] bool CloseWouldLoseWork();

    // Ask before closing. Opens a modal on the next drawn frame; answering it
    // is what actually closes the window.
    void RequestCloseConfirm(bool a_openRaceMenu);

    // Empty the current character's Recent colours
    void ForgetMixedColours();

    void RequestSourceRescan();

    // Controller: seat nav on the first card the right-hand pane draws next.
    // Call it wherever a left-hand list opens a right-hand pane.
    void FocusRightPaneOnGamepad();

    // What that button's tooltip should say, which depends on which source the browser is showing
    [[nodiscard]] const char* SourceRescanTip();

    [[nodiscard]] bool CanAffordLooksMenu();

    void PublishLooksMenuAffordability(bool a_force);
}
