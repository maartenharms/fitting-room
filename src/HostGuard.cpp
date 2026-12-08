#include "HostGuard.h"

#include "CameraFrame.h"
#include "EditorWindow.h"
#include "FUCK/FUCK_API.h"
#include "SamCompat.h"
#include "Settings.h"

namespace OS::HostGuard {
    static_assert(kInventoryMenu == RE::InventoryMenu::MENU_NAME);
    static_assert(kMagicMenu == RE::MagicMenu::MENU_NAME);

    namespace {
        void Handle(const RE::MenuOpenCloseEvent* a_event) {
            if (!a_event || a_event->opening) {
                return;  // only closes matter, and this runs on every transition
            }

            if (OS::EditorWindow::IsOpen()) {
                if (!HostMenuOpen()) {
                    spdlog::info(
                        "HostGuard: the editor's host menu closed, so the editor closes and hands back the camera");
                    OS::EditorWindow::RequestClose();
                }
                return;
            }

            FUCK::SetGamepadNavBlocked(false);
            if (OS::CameraFrame::Held()) {
                spdlog::warn("HostGuard: the editor is closed but its follower is "
                             "still shown - showing the player.");
                OS::CameraFrame::Release();
            }
        }

        struct Sink : RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent*               a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                // BSTEventSink contract: never throw into the engine.
                try {
                    Handle(a_event);
                } catch (const std::exception& e) {
                    spdlog::error("HostGuard threw: {}", e.what());
                } catch (...) {
                    spdlog::error("HostGuard threw a non-standard exception.");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        Sink g_sink;
    }  // namespace

    Host CurrentHost() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return {};
        }
        return ClassifyHost(ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME),
                            ui->IsMenuOpen(kGridInventoryMenu),
                            ui->IsMenuOpen(RE::MagicMenu::MENU_NAME),
                            OS::SamCompat::IsMenuOpen(),
                            OS::Settings::GetSingleton().samMenuName);
    }

    bool HostMenuOpen() { return CurrentHost().Present(); }

    bool Blocked() {
        if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->IsOnMount()) {
            return true;
        }
        auto* ui = RE::UI::GetSingleton();
        return ui && (ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME) || ui->IsMenuOpen(RE::BarterMenu::MENU_NAME) ||
                         ui->IsMenuOpen(RE::GiftMenu::MENU_NAME) || ui->IsMenuOpen(RE::CraftingMenu::MENU_NAME));
    }

    void Register() {
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_sink);
            spdlog::debug("HostGuard: registered");
        }
    }

    void OnPreLoadGame() {
        // Release first, as RequestClose is queued and may not run before the
        // load, and a follower left shown would carry into gameplay
        OS::CameraFrame::Release();
        if (OS::EditorWindow::IsOpen()) {
            spdlog::info("HostGuard: game loading with the editor open - camera "
                         "released and the editor asked to close.");
            OS::EditorWindow::RequestClose();
        }
    }
}  // namespace OS::HostGuard
