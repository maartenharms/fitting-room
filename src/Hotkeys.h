#pragma once

#include "FUCK/FUCK_API.h"

namespace OS::Hotkeys {
    // The editor's, next outfit's and direct entry's keys, bound in the settings panel and kept in FLICK's keybinds.ini
    [[nodiscard]] FUCK::ManagedHotkey& Editor();
    [[nodiscard]] FUCK::ManagedHotkey& NextOutfit();
    [[nodiscard]] FUCK::ManagedHotkey& DirectEntry();

    void Load();  // after FUCK::Connect
    void Save();

    // Pressed in this batch of input (a const RE::InputEvent* const*), and not
    // while it's being bound
    [[nodiscard]] bool Pressed(const void* a_events, FUCK::ManagedHotkey& a_key);

    [[nodiscard]] bool Bound(const FUCK::ManagedHotkey& a_key);

    // Feeds input to a key being bound. True once it's set, and it's saved then
    bool UpdateBinding(const void* a_events);

    // What the bound keys do outside the editor: open or close it, cycle the
    // player's outfits, enter a host menu. FLICK's input, every batch
    void Handle(const void* a_events);

    // Stops any binding, as the panel closes
    void AbortBinding();
}  // namespace OS::Hotkeys
