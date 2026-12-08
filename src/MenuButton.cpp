#include "MenuButton.h"

#include "HostGuard.h"  // the menus the editor can be hosted by, and so hinted in
#include "Hotkeys.h"
#include "Settings.h"

namespace OS {
    namespace {
        // Where the menu's own updateBottomBar is kept once ours replaces it. Also marks the menu as done
        constexpr const char* kOriginalBottomBar = "_frUpdateBottomBar";

        bool IsItemSelected(const RE::GFxValue& a_menu) {
            RE::GFxValue lists;
            RE::GFxValue itemList;
            RE::GFxValue index;
            return a_menu.GetMember("inventoryLists", &lists) && lists.IsObject() &&
                   lists.GetMember("itemList", &itemList) && itemList.IsObject() &&
                   itemList.GetMember("selectedIndex", &index) && index.IsNumber() && index.GetNumber() != -1.0;
        }

        // The editor's key added after the menu's own buttons, for the device the menu shows its bar for
        void AddHint(RE::GFxMovie* a_movie, RE::GFxValue& a_menu) {
            RE::GFxValue navPanel;
            if (!a_menu.GetMember("navPanel", &navPanel) || !navPanel.IsObject()) {
                return;
            }
            // The menu's own platform, so the hint switches with the rest of the bar. 0 is keyboard and mouse
            RE::GFxValue platform;
            const bool   gamepad = a_menu.GetMember("_platform", &platform) && platform.IsNumber() ?
                                       platform.GetNumber() != 0.0 :
                                       FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad;
            const auto&  hotkey  = Hotkeys::Editor();
            const auto   key     = gamepad ? hotkey.gKey : hotkey.kKey;
            if (key == 0) {
                return;
            }

            // FUCK's key codes are SKSE's, which is what SkyUI's buttons take
            RE::GFxValue controls;
            a_movie->CreateObject(&controls);
            controls.SetMember("keyCode", static_cast<double>(key));
            RE::GFxValue data;
            a_movie->CreateObject(&data);
            data.SetMember("text", FUCK::Translate("$MFR_MenuHint"));
            data.SetMember("controls", controls);

            RE::GFxValue button;
            navPanel.Invoke("addButton", &button, &data, 1);
            if (button.IsUndefined()) {
                static bool s_warnedFull = false;
                if (!s_warnedFull) {
                    s_warnedFull = true;
                    spdlog::warn("MenuButton: the bottom bar is full, so the Outfits hint was left out");
                }
                return;
            }
            RE::GFxValue instant(true);
            navPanel.Invoke("updateButtons", nullptr, &instant, 1);
        }

        // Stands in for the menu's updateBottomBar, which clears the bar each time the selection changes: runs the menu's own,
        // then adds the hint after its buttons
        class UpdateBottomBarHandler : public RE::GFxFunctionHandler {
        public:
            void Call(Params& a_params) override {
                if (!a_params.thisPtr) {
                    return;
                }
                RE::GFxValue& menu = *a_params.thisPtr;
                RE::GFxValue  original;
                if (menu.GetMember(kOriginalBottomBar, &original) && original.IsObject()) {
                    // Function.call(this, args...), which argsWithThisRef is
                    original.Invoke("call", a_params.retVal, a_params.argsWithThisRef, a_params.argCount + 1);
                }
                if (const auto& cfg = Settings::GetSingleton(); cfg.enabled && cfg.menuHint) {
                    AddHint(a_params.movie, menu);
                }
            }
        };

        // Swaps in our updateBottomBar. False while the menu isn't set up yet, to try again
        bool HookBottomBar(RE::GFxMovieView* a_movie) {
            RE::GFxValue menu;
            if (!a_movie->GetVariable(&menu, "_root.Menu_mc") || !menu.IsObject()) {
                return false;
            }
            if (menu.HasMember(kOriginalBottomBar)) {
                return true;
            }
            RE::GFxValue original;
            RE::GFxValue navPanel;
            if (!menu.GetMember("updateBottomBar", &original) || !original.IsObject() ||
                !menu.GetMember("navPanel", &navPanel) || !navPanel.IsObject()) {
                return false;
            }
            // Kept for the session, so the function never outlives its handler
            static auto s_handler = RE::make_gptr<UpdateBottomBarHandler>();
            RE::GFxValue replacement;
            a_movie->CreateFunction(&replacement, s_handler.get());
            menu.SetMember(kOriginalBottomBar, original);
            menu.SetMember("updateBottomBar", replacement);

            // Redrawn now, so the hint is there without waiting for the selection to change
            RE::GFxValue selected(IsItemSelected(menu));
            menu.Invoke("updateBottomBar", nullptr, &selected, 1);
            return true;
        }

        // On the UI thread, a frame at a time, as the menu takes a frame or two to set itself up. Still missing after a
        // second, it's not a bar Fitting Room knows
        void TryHook(std::string a_menu, int a_tries) {
            auto* const ui   = RE::UI::GetSingleton();
            const auto  menu = ui ? ui->GetMenu(a_menu) : nullptr;
            if (!menu || !menu->uiMovie) {
                return;
            }
            if (HookBottomBar(menu->uiMovie.get())) {
                return;
            }
            if (a_tries >= 60) {
                auto& self = MenuButton::GetSingleton();
                if (self.loggedMissingPanel_.insert(a_menu).second) {
                    spdlog::warn("MenuButton: {} has no SkyUI bottom bar Fitting Room knows, so no Outfits hint there. The hotkey still works",
                                 a_menu);
                }
                return;
            }
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddUITask([menu = std::move(a_menu), a_tries] { TryHook(menu, a_tries + 1); });
            }
        }
    }

    MenuButton& MenuButton::GetSingleton() {
        static MenuButton instance;
        return instance;
    }

    void MenuButton::Register() {
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&GetSingleton());
        }
    }

    RE::BSEventNotifyControl MenuButton::ProcessEvent(
        const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) {
        if (!a_event || !a_event->opening) {
            return RE::BSEventNotifyControl::kContinue;
        }
        const std::string_view name{ a_event->menuName.c_str() };
        if (name != HostGuard::kInventoryMenu && name != HostGuard::kMagicMenu) {
            return RE::BSEventNotifyControl::kContinue;
        }
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddUITask([menu = std::string(name)] { TryHook(menu, 0); });
        }
        return RE::BSEventNotifyControl::kContinue;
    }
}  // namespace OS
