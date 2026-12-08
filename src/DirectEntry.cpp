#include "PCH.h"

#include "DirectEntry.h"

#include "EditorUI.h"  // RequestOpenOnActor, for the actor under the crosshair
#include "EditorWindow.h"
#include "HostGuard.h"
#include "LoreModule.h"
#include "Hotkeys.h"
#include "TextEntry.h"

#include <atomic>

namespace OS::DirectEntry {
    namespace {
        std::atomic<bool> g_pending{ false };
        std::atomic<bool> g_summoned{ false };

        [[nodiscard]] bool Bound() { return OS::Hotkeys::Bound(OS::Hotkeys::DirectEntry()); }

        struct MenuSink : RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent* a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!a_event || a_event->menuName != RE::InventoryMenu::MENU_NAME) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (!a_event->opening) {
                    g_pending.store(false, std::memory_order_relaxed);
                    g_summoned.store(false, std::memory_order_relaxed);
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (!g_pending.exchange(false, std::memory_order_relaxed)) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                OS::EditorWindow::RequestOpen();
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MenuSink g_menuSink;
    }  // namespace

    void Register() {
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_menuSink);
        }
    }

    bool SummonPending() { return g_pending.load(std::memory_order_relaxed); }

    void SummonHostAndOpen() {
        if (g_pending.exchange(true, std::memory_order_relaxed)) {
            return;  // already on its way
        }
        g_summoned.store(true, std::memory_order_relaxed);
        if (auto* q = RE::UIMessageQueue::GetSingleton()) {
            q->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow,
                          nullptr);
        }
        spdlog::info("DirectEntry: no host open, asking for the inventory; the editor "
                     "opens when it lands.");
    }

    void OnEditorClosed() {
        if (!g_summoned.exchange(false, std::memory_order_relaxed)) {
            return;
        }
        auto* ui = RE::UI::GetSingleton();
        if (!ui || !ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME)) {
            return;  // already gone, which is the same destination
        }
        if (auto* q = RE::UIMessageQueue::GetSingleton()) {
            q->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide,
                          nullptr);
        }
        spdlog::info("DirectEntry: dismissing the inventory this key summoned, so the "
                     "player lands back in gameplay.");
    }

    void Fire() {
        Ask ask;
        ask.bound         = Bound();
        ask.editorOpen    = OS::EditorWindow::IsOpen();
        ask.hostOpen      = OS::HostGuard::HostMenuOpen();
        ask.loreOk        = OS::LoreModule::GateSatisfied();
        ask.typing        = OS::TextEntry::Active() ||
                     (RE::UI::GetSingleton() &&
                      RE::UI::GetSingleton()->IsMenuOpen(RE::Console::MENU_NAME));
        ask.summonPending = SummonPending();

        switch (Decide(ask)) {
            case Entry::kCloseEditor:
                OS::EditorWindow::Toggle();  // its own close edge, asking as Escape does
                break;
            case Entry::kOpenHere:
                OS::EditorWindow::RequestOpen();
                break;
            case Entry::kSummonHost:
                if (auto* const pick = RE::CrosshairPickData::GetSingleton()) {
                    if (const auto ref = pick->targetActor.get()) {
                        if (auto* const actor = ref->As<RE::Actor>()) {
                            OS::EditorUI::RequestOpenOnActor(actor->GetHandle());
                        }
                    }
                }
                SummonHostAndOpen();
                break;
            case Entry::kRefusedLore:
                spdlog::info("DirectEntry: refused, the lore module is active and the "
                             "player is not carrying the Seamstone. Nothing shown, by "
                             "design.");
                break;
            case Entry::kIgnore:
                break;
        }
    }
}  // namespace OS::DirectEntry
