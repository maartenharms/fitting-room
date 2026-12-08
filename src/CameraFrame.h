#pragma once

#include <string>

namespace OS::CameraFrame {
    // As the editor opens.
    void Begin(RE::ActorHandle a_subject);

    // Who the shot is about, as the editor switches between characters.
    void SetSubject(RE::ActorHandle a_subject);

    // The part being edited: a node on the subject, and its height in game units, 0 to measure what hangs off it
    void SetPart(const std::string& a_node, float a_size, bool a_sideView = false);

    // A part is framed, so the Dye page can carry it over.
    [[nodiscard]] bool FramingPart();

    // Framed again once the pose has settled, e.g. after the idle's reset or a weapon's sheathed. Main thread.
    void ReframeSoon();

    // A model on the framed part is being swapped, so the framing waits for the new one's size
    void HoldForModelSwap();

    // Per editor frame.
    void Tick();

    // Ends the session, SPII easing on from the camera as it is. Idempotent.
    // Runs on every exit, the host menu closing and a load included (HostGuard).
    // a_turnBack: the editor closing back onto its host menu, so the player faces as that menu showed them
    void Release(bool a_turnBack = false);

    // A session is running, for HostGuard's backstop.
    [[nodiscard]] bool Held();
}  // namespace OS::CameraFrame
