#pragma once

#include <cstdint>

namespace OS::DirectEntry {
    // What one press of the direct-entry key should do.
    enum class Entry : std::uint8_t {
        kIgnore,       // nothing, and nothing is drawn or said
        kCloseEditor,  // the editor is up: this is its close edge
        kOpenHere,     // a host is already up, so open over it
        kSummonHost,   // no host: ask for the inventory, open when it arrives
        kRefusedLore   // lore mode, and the player is not carrying the Seamstone
    };

    // Everything the decision needs, so the decision itself can be tested
    // without a game.
    struct Ask {
        bool bound{ false };          // the player has assigned a key
        bool editorOpen{ false };     // the editor window is up
        bool hostOpen{ false };       // HostGuard::HostMenuOpen()
        bool loreOk{ true };          // LoreModule::GateSatisfied()
        bool typing{ false };
        bool summonPending{ false };  // a host was already asked for
    };

    [[nodiscard]] constexpr Entry Decide(const Ask& a_ask) {
        if (!a_ask.bound) {
            return Entry::kIgnore;
        }
        if (a_ask.editorOpen) {
            return Entry::kCloseEditor;
        }
        if (a_ask.typing) {
            return Entry::kIgnore;
        }
        if (!a_ask.loreOk) {
            return Entry::kRefusedLore;
        }
        if (a_ask.hostOpen) {
            return Entry::kOpenHere;
        }
        if (a_ask.summonPending) {
            return Entry::kIgnore;
        }
        return Entry::kSummonHost;
    }

    // The runtime half. The key is Hotkeys::DirectEntry, and this is what a
    // press means.

    // Register the menu sink that opens the editor once a summoned host is up.
    void Register();

    // One press, already matched by the input sink.
    void Fire();

    void OnEditorClosed();

    void SummonHostAndOpen();

    [[nodiscard]] bool SummonPending();
}  // namespace OS::DirectEntry
