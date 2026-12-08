#include "LoreModule.h"

#include "DirectEntry.h"  // the summon-a-host-then-open flow, owned there
#include "EditorWindow.h"
#include "Settings.h"

namespace OS::LoreModule {
    namespace {
        constexpr const char* kEsp         = "FittingRoomLore.esp";
        constexpr RE::FormID  kNoteID      = 0x801;  // BOOK "On the Outward Art"
        constexpr RE::FormID  kSeamstoneID = 0x805;  // MISC "The Seamstone"

        constexpr RE::FormID kFarengarFactionID = 0x000ABB43;  // fallback only
        constexpr RE::FormID kFarengarNPCID     = 0x00013BBB;  // FarengarSecretFire
        constexpr RE::FormID kFarengarRefID     = 0x0001A67E;  // his placed ACHR

        RE::TESObjectMISC* g_seamstone = nullptr;
        RE::TESObjectBOOK* g_note      = nullptr;

        struct EquipSink : RE::BSTEventSink<RE::TESEquipEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESEquipEvent* a_event,
                RE::BSTEventSource<RE::TESEquipEvent>*) override {
                if (!a_event || !a_event->equipped || !g_seamstone ||
                    a_event->baseObject != g_seamstone->GetFormID()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!player || a_event->actor.get() != player) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* ui = RE::UI::GetSingleton();
                if (!ui || !ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME)) {
                    OS::DirectEntry::SummonHostAndOpen();
                    return RE::BSEventNotifyControl::kContinue;
                }
                OS::EditorWindow::RequestOpen();
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        EquipSink g_equipSink;

        [[nodiscard]] bool PlayerHas(RE::TESBoundObject* a_obj) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !a_obj) {
                return false;
            }
            const auto inv = player->GetInventory(
                [&](RE::TESBoundObject& a_o) { return &a_o == a_obj; });
            const auto it = inv.find(a_obj);
            return it != inv.end() && it->second.first > 0;
        }

        [[nodiscard]] std::int32_t CountIn(RE::TESObjectREFR* a_holder) {
            if (!a_holder || !g_seamstone) {
                return -1;
            }
            const auto inv = a_holder->GetInventory(
                [](RE::TESBoundObject& a_o) { return &a_o == g_seamstone; });
            const auto it = inv.find(g_seamstone);
            return it != inv.end() ? it->second.first : 0;
        }

        // Farengar's active vendor faction, straight from his NPC record -
        // survives any override or runtime patcher that swaps his factions.
        [[nodiscard]] RE::TESFaction* LiveVendorFaction() {
            if (auto* npc = RE::TESForm::LookupByID<RE::TESNPC>(kFarengarNPCID)) {
                for (const auto& f : npc->factions) {
                    if (f.faction && f.faction->IsVendor()) {
                        return f.faction;
                    }
                }
            }
            return RE::TESForm::LookupByID<RE::TESFaction>(kFarengarFactionID);
        }

        void EnsureTradableWith(RE::TESFaction* a_fac) {
            if (!a_fac || !g_seamstone) {
                return;
            }
            auto* list = a_fac->vendorData.vendorSellBuyList;
            if (!list) {
                return;  // no list: the vendor trades everything
            }
            const bool     blacklist = a_fac->vendorData.vendorValues.notBuySell;
            bool           matched   = false;
            RE::BGSKeyword* first    = nullptr;
            for (auto* form : list->forms) {
                auto* kywd = form ? form->As<RE::BGSKeyword>() : nullptr;
                if (!kywd) {
                    continue;
                }
                if (!first) {
                    first = kywd;
                }
                if (g_seamstone->HasKeyword(kywd)) {
                    matched = true;
                    break;
                }
            }
            if (blacklist) {
                if (matched) {
                    spdlog::warn("Lore module: the vendor list is a blacklist that "
                                 "matches the Seamstone - it cannot be traded here.");
                }
                return;
            }
            if (!matched && first) {
                g_seamstone->AddKeyword(first);
                spdlog::info("Lore module: adopted live vendor keyword {:08X} - the "
                             "shipped one was not in this list.", first->GetFormID());
            }
        }

        [[nodiscard]] RE::TESContainer* MerchantStockList() {
            auto* fac   = LiveVendorFaction();
            auto* chest = fac ? fac->vendorData.merchantContainer : nullptr;
            auto* base  = chest ? chest->GetBaseObject() : nullptr;
            if (!base || base->GetFormType() != RE::FormType::Container) {
                return nullptr;
            }
            return static_cast<RE::TESObjectCONT*>(base);
        }

        void SyncBaseStock(const char* a_why) {
            if (!g_seamstone) {
                return;
            }
            auto* stock = MerchantStockList();
            if (!stock) {
                spdlog::warn(
                    "Lore module: Farengar's merchant chest has no container form ({}), so the stone is placed loose "
                    "and a barter rebuild drops it", a_why);
                return;
            }
            const bool wanted = !PlayerHas(g_seamstone);
            const auto held   = stock->GetObjectCount(g_seamstone);
            if (wanted && held <= 0) {
                stock->AddObjectToContainer(g_seamstone, 1, nullptr);
                spdlog::info("Lore module: the Seamstone is on Farengar's stock list "
                             "now, {} -> {} ({}).", held,
                             stock->GetObjectCount(g_seamstone), a_why);
            } else if (!wanted && held > 0) {
                stock->RemoveObjectFromContainer(g_seamstone, held);
                spdlog::info("Lore module: the player has a Seamstone, so it comes off "
                             "Farengar's stock list, {} -> {} ({}).", held,
                             stock->GetObjectCount(g_seamstone), a_why);
            } else {
                spdlog::debug("Lore module: the stock list already reads {} and that is "
                              "right ({}).", held, a_why);
            }
        }

        void StockFarengar(const char* a_why) {
            if (!g_seamstone) {
                return;
            }
            auto* fac   = LiveVendorFaction();
            auto* chest = fac ? fac->vendorData.merchantContainer : nullptr;
            auto* list  = fac ? fac->vendorData.vendorSellBuyList : nullptr;
            static bool s_announced = false;
            const auto  where =
                fmt::format("Lore module: vendor faction {:08X}, chest {:08X}, VEND "
                            "list {:08X}{} ({}).",
                            fac ? fac->GetFormID() : 0,
                            chest ? chest->GetFormID() : 0,
                            list ? list->GetFormID() : 0,
                            (fac && fac->vendorData.vendorValues.notBuySell)
                                ? " (blacklist mode)" : "",
                            a_why);
            if (!s_announced) {
                s_announced = true;
                spdlog::info("{}", where);
            } else {
                spdlog::debug("{}", where);
            }
            EnsureTradableWith(fac);
            SyncBaseStock(a_why);
            if (PlayerHas(g_seamstone)) {
                spdlog::debug("Lore module: nothing to stock ({}) - the player is "
                              "already carrying a Seamstone.", a_why);
                return;  // never duplicate while the player owns one
            }
            if (chest) {
                const auto before = CountIn(chest);
                if (before > 0) {
                    spdlog::debug("Lore module: the chest already holds {} ({}).",
                                  before, a_why);
                    return;
                }
                chest->AddObjectToContainer(g_seamstone, nullptr, 1, nullptr);
                const auto after = CountIn(chest);
                spdlog::info("Lore module: chest stock read-back {} -> {} ({}).",
                             before, after, a_why);
                if (after > 0) {
                    return;
                }
                spdlog::warn("Lore module: chest add did not land - stocking "
                             "Farengar himself.");
            }
            auto* farengar = RE::TESForm::LookupByID<RE::TESObjectREFR>(kFarengarRefID);
            if (!farengar) {
                spdlog::warn("Lore module: Farengar's reference not found.");
                return;
            }
            const auto before = CountIn(farengar);
            if (before > 0) {
                spdlog::debug("Lore module: Farengar already carries {} ({}).", before,
                              a_why);
                return;
            }
            farengar->AddObjectToContainer(g_seamstone, nullptr, 1, nullptr);
            spdlog::info("Lore module: Farengar-actor stock read-back {} -> {} ({}).",
                         before, CountIn(farengar), a_why);
        }

        void StockSoon(const char* a_why) {
            if (!g_seamstone) {
                return;
            }
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([a_why] { StockFarengar(a_why); });
                return;
            }
            StockFarengar(a_why);
        }

        struct AttachSink : RE::BSTEventSink<RE::TESCellAttachDetachEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESCellAttachDetachEvent* a_event,
                RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override {
                if (a_event && a_event->attached && a_event->reference &&
                    a_event->reference->GetFormID() == kFarengarRefID) {
                    StockSoon("Farengar's cell attached");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        AttachSink g_attachSink;

        [[nodiscard]] bool FarengarLoaded() {
            auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(kFarengarRefID);
            return ref && ref->Is3DLoaded();
        }

        struct VendorMenuSink : RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent* a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                if (!a_event || !a_event->opening || !g_seamstone) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const bool talking = a_event->menuName == RE::DialogueMenu::MENU_NAME;
                const bool trading = a_event->menuName == RE::BarterMenu::MENU_NAME;
                if ((!talking && !trading) || !FarengarLoaded()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                StockSoon(talking ? "a conversation opened beside Farengar"
                                  : "a barter menu opened beside Farengar");
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        VendorMenuSink g_vendorMenuSink;
    }

    RE::TESObjectMISC* Stone() { return g_seamstone; }

    void Init() {
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh || !dh->LookupModByName(kEsp)) {
            spdlog::info("Lore module: {} not found - running in pure-UI mode.", kEsp);
            return;
        }
        g_seamstone = dh->LookupForm<RE::TESObjectMISC>(kSeamstoneID, kEsp);
        g_note      = dh->LookupForm<RE::TESObjectBOOK>(kNoteID, kEsp);
        if (!g_seamstone) {
            spdlog::error("Lore module: {} present but the Seamstone form is missing "
                          "(pre-Seamstone esp?) - pure-UI mode.", kEsp);
            return;
        }
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESEquipEvent>(&g_equipSink);
            holder->AddEventSink<RE::TESCellAttachDetachEvent>(&g_attachSink);
        }
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_vendorMenuSink);
        }
        SyncBaseStock("the plugin loaded");
        spdlog::info("Lore module active: Seamstone {:08X}, note {}.",
                     g_seamstone->GetFormID(), g_note ? "present" : "MISSING");
    }

    void OnPostLoadGame() {
        if (!Available()) {
            return;
        }
        if (g_note) {
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                const auto inv = player->GetInventory(
                    [](RE::TESBoundObject& a_o) { return &a_o == g_note; });
                if (const auto it = inv.find(g_note);
                    it != inv.end() && it->second.first > 0) {
                    player->RemoveItem(g_note, it->second.first,
                                       RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                    spdlog::info("Lore module: retired note reclaimed ({} copy/copies).",
                                 it->second.first);
                }
            }
        }
        StockSoon("the game finished loading");
    }

    bool Available() { return g_seamstone != nullptr; }

    bool HasSeamstone() { return PlayerHas(g_seamstone); }

    bool RequirementActive() {
        return Settings::GetSingleton().requireSeamstone && Available();
    }

    bool GateSatisfied() { return !RequirementActive() || HasSeamstone(); }
}  // namespace OS::LoreModule
