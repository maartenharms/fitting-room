#include "SamCompat.h"

#include "EditorGate.h"
#include "EditorWindow.h"
#include "MenuHandlerVtable.h"

#include <string_view>

namespace OS::SamCompat {
    namespace {
        struct EventSink : RE::BSTEventSink<SKSE::ModCallbackEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const SKSE::ModCallbackEvent*                 a_event,
                RE::BSTEventSource<SKSE::ModCallbackEvent>*) override {
                if (!a_event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const std::string_view name{ a_event->eventName.c_str()
                                                 ? a_event->eventName.c_str()
                                                 : "" };
                if (name == "OutfitSlots_Open") {
                    EditorWindow::RequestOpen();
                } else if (name == "OutfitSlots_Close") {
                    EditorWindow::RequestClose();
                } else if (name == "OutfitSlots_Toggle") {
                    EditorWindow::IsOpen() ? EditorWindow::RequestClose()
                                           : EditorWindow::RequestOpen();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        EventSink g_sink;

        struct EscapeGuard : OS::MenuHandlerVtable::Impl {
            [[nodiscard]] static bool Claims(RE::InputEvent* a_event) {
                const auto* btn = a_event ? a_event->AsButtonEvent() : nullptr;
                if (!btn || btn->GetDevice() != RE::INPUT_DEVICE::kKeyboard ||
                    btn->GetIDCode() != 0x01) {
                    return false;
                }
                return EditorGate::ShouldConsumeHostEscape(
                    EditorWindow::IsOpen(), EditorWindow::OpenedFromSam(),
                    EditorWindow::WantsTextInput());
            }

            bool CanProcess(RE::InputEvent* a_event) override { return Claims(a_event); }

            bool ProcessButton(RE::ButtonEvent* a_event) override {
                if (!Claims(a_event)) {
                    return false;
                }
                if (a_event->IsDown()) {
                    EditorWindow::RequestClose();
                }
                return true;
            }

            bool ProcessMouseMove(RE::MouseMoveEvent*) override { return false; }
            bool ProcessThumbstick(RE::ThumbstickEvent*) override { return false; }
            bool ProcessKinect(RE::KinectEvent*) override { return false; }
        };
        EscapeGuard g_escapeGuard;

        struct MenuSink : RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent* a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                const auto& menuName = Settings::GetSingleton().samMenuName;
                if (!a_event || menuName.empty() ||
                    std::string_view{ a_event->menuName.c_str() } != menuName) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (EditorGate::ShouldCloseForLostHost(
                        EditorWindow::OpenedFromSam(), a_event->opening)) {
                    EditorWindow::RequestClose();
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MenuSink g_menuSink;

        void PapyrusOpenEditor(RE::StaticFunctionTag*) {
            EditorWindow::RequestOpen();
        }

        bool RegisterPapyrusFuncs(RE::BSScript::IVirtualMachine* a_vm) {
            a_vm->RegisterFunction("OpenEditor", "OutfitSlotsSAM", PapyrusOpenEditor);
            spdlog::info("SamCompat: registered Papyrus OutfitSlotsSAM.OpenEditor.");
            return true;
        }
    }

    void ArmEscapeGuard() {
        auto* controls = RE::MenuControls::GetSingleton();
        if (!controls) {
            return;
        }
        static bool s_layoutLogged = false;
        const char* const layout = OS::MenuHandlerVtable::Install(&g_escapeGuard);
        if (!s_layoutLogged) {
            s_layoutLogged = true;
            spdlog::info("SamCompat: Escape guard vtable: {}.", layout);
        }
        controls->RemoveHandler(&g_escapeGuard);
        controls->AddHandler(&g_escapeGuard);
        spdlog::debug("SamCompat: Escape guard armed at the front of MenuControls.");
    }

    void Register() {
        if (auto* source = SKSE::GetModCallbackEventSource()) {
            source->AddEventSink(&g_sink);
            spdlog::info("SamCompat: mod-event bridge active "
                         "(OutfitSlots_Open / _Close / _Toggle).");
        }
        if (auto* papyrus = SKSE::GetPapyrusInterface()) {
            papyrus->Register(RegisterPapyrusFuncs);
        }
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_menuSink);
        }
        ArmEscapeGuard();
    }
}  // namespace OS::SamCompat
