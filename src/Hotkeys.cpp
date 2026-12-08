#include "Hotkeys.h"

#include "DirectEntry.h"
#include "EditorGate.h"
#include "EditorWindow.h"
#include "HostGuard.h"
#include "LoreModule.h"
#include "OutfitSession.h"
#include "Requip.h"
#include "RequipDiff.h"
#include "Settings.h"
#include "TextEntry.h"
#include "WorldWatch.h"

namespace OS::Hotkeys {
    namespace {
        using Fields = FUCK::INI::Fields<FUCK::ManagedHotkey>;

        struct Key {
            Fields              fields;
            FUCK::ManagedHotkey defaults;
            FUCK::ManagedHotkey value;
        };

        Fields MakeFields(const char* a_section) {
            return Fields{ a_section, {
                { "Key",    &FUCK::ManagedHotkey::kKey  },
                { "Mod1",   &FUCK::ManagedHotkey::kMod1 },
                { "Mod2",   &FUCK::ManagedHotkey::kMod2 },
                { "GPKey",  &FUCK::ManagedHotkey::gKey  },
                { "GPMod1", &FUCK::ManagedHotkey::gMod1 },
                { "GPMod2", &FUCK::ManagedHotkey::gMod2 },
            } };
        }

        FUCK::ManagedHotkey KeyboardDefault(std::uint32_t a_dik) {
            FUCK::ManagedHotkey key;
            key.kKey = a_dik;
            return key;
        }

        // Y opens the editor out of the box. The other two are left for the
        // player to choose, as they act outside any menu
        Key g_editor{ MakeFields("Editor"), KeyboardDefault(0x15), KeyboardDefault(0x15) };
        Key g_next{ MakeFields("NextOutfit"), {}, {} };
        Key g_direct{ MakeFields("DirectEntry"), {}, {} };

        Key* const kAll[]{ &g_editor, &g_next, &g_direct };

        void CycleOutfit() {
            auto&       session = OutfitSession::GetSingleton();
            std::string name;
            bool        changed = false;
            auto* const requipPlayer = RE::PlayerCharacter::GetSingleton();
            const auto  requipBefore =
                OS::RequipDiff::SnapshotActive(session.ActiveOutfitFor(requipPlayer));
            // The outfit the cycle landed on, copied out under the lock
            std::optional<Outfit> nowActive;
            session.WithLibrary([&](OutfitLibrary& lib) {
                const auto count = lib.Count();
                if (count == 0) {
                    return;
                }
                const int before = lib.ActiveIndex();
                const int next   = lib.CycleIncludingEquipped(true);
                changed          = next != before;
                if (next < 0) {
                    name = "Base gear";
                } else if (const auto* o = lib.At(static_cast<std::size_t>(next))) {
                    name = o->name;
                    nowActive = *o;
                }
            });
            if (changed && !name.empty()) {
                session.PushPlayerLookFor(nowActive ? &*nowActive : nullptr);
                OS::Requip::Begin(requipPlayer,
                                  OS::RequipDiff::ChangedMask(
                                      requipBefore, OS::RequipDiff::SnapshotActive(nowActive)),
                                  [] { OutfitSession::RequestRefresh(); });
                RE::SendHUDMessage::ShowHUDMessage(("Outfit: " + name).c_str());
                spdlog::info("quick-switch: '{}' activated.", name);
                OS::WorldWatch::NotifyManualPick(nowActive ? nowActive->name : "");
            }
        }

        // The editor key: opens or closes the editor where it may be
        void OnEditorKey() {
            auto* ui = RE::UI::GetSingleton();
            const bool canOpenHere = HostGuard::HostMenuOpen();
            const bool gameWantsText =
                (ui && ui->IsMenuOpen(RE::Console::MENU_NAME)) ||
                TextEntry::Active();
            const bool seamstoneOk = LoreModule::GateSatisfied();
            // The editor hotkey opens/closes the FUCK IWindow (Phase 3).
            switch (EditorGate::DecideGate(EditorWindow::IsOpen(),
                                           EditorWindow::WantsTextInput(),
                                           canOpenHere, seamstoneOk,
                                           gameWantsText)) {
                case EditorGate::GateAction::kClose:
                case EditorGate::GateAction::kOpen:
                    EditorWindow::Toggle();
                    break;
                case EditorGate::GateAction::kNeedContext:
                    spdlog::info("editor hotkey: refused, neither the inventory "
                                 "nor Screen Archer Menu is open. Nothing shown, "
                                 "by design.");
                    break;
                case EditorGate::GateAction::kNeedSeamstone:
                    spdlog::info(
                        "editor hotkey: refused, as the lore module is on and the player isn't carrying the Seamstone");
                    break;
                case EditorGate::GateAction::kIgnore:
                    if (gameWantsText) {
                        spdlog::debug("editor hotkey: ignored, the game is "
                                      "taking typed characters.");
                    }
                    break;
            }
        }
    }  // namespace

    FUCK::ManagedHotkey& Editor() { return g_editor.value; }
    FUCK::ManagedHotkey& NextOutfit() { return g_next.value; }
    FUCK::ManagedHotkey& DirectEntry() { return g_direct.value; }

    void Load() {
        FUCK::PluginSettings{}.LoadKeybinds([](CSimpleIniA& a_ini) {
            for (auto* key : kAll) {
                key->fields.Load(a_ini, key->value, key->defaults);
            }
        });
    }

    void Save() {
        FUCK::PluginSettings{}.SaveKeybinds([](CSimpleIniA& a_ini) {
            for (auto* key : kAll) {
                key->fields.Save(a_ini, key->value, key->defaults);
            }
        });
    }

    bool Pressed(const void* a_events, FUCK::ManagedHotkey& a_key) {
        return !a_key.isBinding && Bound(a_key) && FUCK::ProcessManagedHotkey(a_events, a_key);
    }

    bool Bound(const FUCK::ManagedHotkey& a_key) { return a_key.kKey != 0 || a_key.gKey != 0; }

    bool UpdateBinding(const void* a_events) {
        for (auto* key : kAll) {
            if (key->value.isBinding) {
                if (FUCK::UpdateManagedHotkey(a_events, key->value)) {
                    Save();
                    return true;
                }
                return false;
            }
        }
        return false;
    }

    void Handle(const void* a_events) {
        if (Pressed(a_events, DirectEntry())) {
            OS::DirectEntry::Fire();
        }
        if (Pressed(a_events, Editor())) {
            OnEditorKey();
        }
        if (Pressed(a_events, NextOutfit())) {
            CycleOutfit();
        }
    }

    void AbortBinding() {
        for (auto* key : kAll) {
            FUCK::AbortManagedHotkey(key->value);
        }
    }
}  // namespace OS::Hotkeys
