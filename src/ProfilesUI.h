#pragma once

namespace RE {
    class Actor;
}

// The Looks page (W2): the library of saved whole-character profiles, over the W1 spine (ProfileStore / ProfileCapture
// / ProfileApply)
namespace OS::ProfilesUI {
    // Re-read the store from disk and rebuild the page's rows
    void OnOpen(RE::Actor* a_player);

    void Draw(RE::Actor* a_player);
}  // namespace OS::ProfilesUI
