#pragma once

namespace RE {
    class Actor;
}

namespace OS::ShapeUI {
    // Re-read the character's current shape out of RaceMenu
    void OnOpen(RE::Actor* a_actor);

    void Draw(RE::Actor* a_actor);

    void OnClose(RE::Actor* a_actor);

    // Is there an edit on this page that leaving would strand?
    [[nodiscard]] bool HasUnsavedChanges();
}  // namespace OS::ShapeUI
