#include "MenuStudioCompat.h"

#include "DyeUnlocks.h"    // CurrentCharge, for the tile's charge meter
#include "EditorWindow.h"
#include "HostGuard.h"
#include "LoreModule.h"
#include "MenuStudioApi.h"
#include "Settings.h"      // costMode / seamstoneCapacity, the meter's two gates

#include "FUCK/IconsGameIcons.h"

#include <Windows.h>

namespace OS::MenuStudioCompat {
    namespace {
        using RegisterAction_t = bool (*)(const char* a_id, const char* a_label,
                                          const char* a_iconPath,
                                          void (*a_onClick)());

        using SetActionMenus_t = bool (*)(const char* a_id, const char* a_menus);

        // The click lands on the FLICK render thread
        void OnClick() {
            if (EditorWindow::IsOpen()) {
                // Deliberate exit, so unpaid work gets asked about.
                EditorWindow::RequestCloseAsking();
            } else {
                EditorWindow::RequestOpen();
            }
        }

        struct Sink : RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent*               a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                // BSTEventSink contract: never throw into the engine.
                try {
                    if (a_event && a_event->opening) {
                        RefreshVisibility();
                    }
                } catch (const std::exception& e) {
                    spdlog::error("MenuStudioCompat sink threw: {}", e.what());
                } catch (...) {
                    spdlog::error("MenuStudioCompat sink threw a non-standard exception.");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        void PublishCharge() {
            const auto& cfg = Settings::GetSingleton();
            if (cfg.costMode != OS::CostMode::kCharge || cfg.seamstoneCapacity == 0) {
                MenuStudioApi::SetActionMeter("FittingRoom.Open", -1.0f);
                return;
            }
            const float held = static_cast<float>(DyeUnlocks::CurrentCharge());
            const float cap  = static_cast<float>(cfg.seamstoneCapacity);
            MenuStudioApi::SetActionMeter("FittingRoom.Open", held / cap);
        }

        Sink g_sink;
    }

    void Register() {
        const HMODULE ms = ::GetModuleHandleW(L"MenuStudio.dll");
        if (!ms) {
            spdlog::debug("MenuStudioCompat: Menu Studio not loaded - no bar button.");
            return;
        }
        const auto reg = reinterpret_cast<RegisterAction_t>(
            ::GetProcAddress(ms, "MenuStudio_RegisterAction"));
        if (!reg) {
            spdlog::info("MenuStudioCompat: Menu Studio is loaded but has no action "
                         "bar (older build) - no button.");
            return;
        }
        // lorc/robe from game-icons.net, through FUCK's icon font so it takes the theme like the strip's other buttons. "gi:" says
        // it's a game-icons glyph, as their codes overlap Font Awesome's
        if (!reg("FittingRoom.Open", "Fitting Room", "gi:" ICON_GI_ROBE, &OnClick)) {
            spdlog::warn("MenuStudioCompat: Menu Studio refused the bar button.");
            return;
        }
        spdlog::info("MenuStudioCompat: 'Fitting Room' registered on Menu "
                     "Studio's action bar.");

        const auto scope = reinterpret_cast<SetActionMenus_t>(
            ::GetProcAddress(ms, "MenuStudio_SetActionMenus"));
        if (!scope) {
            spdlog::info("MenuStudioCompat: this Menu Studio can't scope a button to a menu, so it shows in every menu");
            return;
        }
        if (!scope("FittingRoom.Open", "InventoryMenu,GridInventoryMenu,MagicMenu")) {
            spdlog::warn("MenuStudioCompat: Menu Studio refused the menu scope - the "
                         "button shows in every menu it draws over.");
        }
        // Born correct rather than born visible: a save loaded straight into lore mode without the stone must not flash
        // the tile on its first inventory
        RefreshVisibility();
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_sink);
            spdlog::info("MenuStudioCompat: watching menu opens to keep the button's "
                         "visibility matched to the Seamstone gate.");
        }
    }

    void RefreshVisibility() {
        const bool show = LoreModule::GateSatisfied() && !HostGuard::Blocked();
        MenuStudioApi::SetActionVisible("FittingRoom.Open", show);
        PublishCharge();
    }

    void RefreshCharge() {
        PublishCharge();
    }
}  // namespace OS::MenuStudioCompat
