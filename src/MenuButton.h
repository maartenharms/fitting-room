#pragma once
#include "PCH.h"

#include <set>
#include <string>

namespace OS {
    // The editor's key as a hint in SkyUI's inventory and magic bottom bars, re-added each time the menu redraws its bar
    class MenuButton : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
    public:
        static MenuButton& GetSingleton();
        static void        Register();  // kDataLoaded

        RE::BSEventNotifyControl ProcessEvent(
            const RE::MenuOpenCloseEvent* a_event,
            RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override;

        // Menus already warned about, per menu, so each is logged once
        std::set<std::string> loggedMissingPanel_;

    private:
        MenuButton() = default;
    };
}  // namespace OS
