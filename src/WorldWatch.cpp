#include "WorldWatch.h"

#include "AdvancedCondition.h"
#include "CrashGuard.h"
#include "OutfitSession.h"
#include "MakeupApi.h"         // ReassertSkinTone: the held tone, between head builds
#include "OverlayApi.h"        // RunNodePropertyPush: the layers a skin repaint took
#include "OverlayReconcile.h"  // Tick, the repair's armed check
#include "RaceMenuMorphApi.h"  // RunPushUpProbe: does our key survive OBody
#include "RealWorn.h"
#include "RefreshGate.h"
#include "RuleEngine.h"
#include "RuleStore.h"
#include "SamCompat.h"
#include "Settings.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>
#include <utility>

namespace OS::WorldWatch {
    namespace {
        // ---- Engine state ------------------------------------------------

        Rules::RuleEngine g_engine;
        bool              g_engineEnabled{ true };
        std::string g_pinnedNameMirror;

        Rules::Base g_editorEntryBase{};

        std::atomic<bool> g_editorChangedOutfits{ false };

        bool g_exitApplyOnce{ false };

        bool g_editorOpen{ false };

        bool g_rulesViewOpen{ false };

        RefreshGate::BlockingCooldown g_loadGate;

        std::string g_lastAppliedRuleId;
        std::string g_lastAppliedRuleName;

        bool          g_hasLastSuppressed{ false };
        Rules::Target g_lastSuppressed;
        bool          g_pinnedLogged{ false };

        std::set<std::string> g_loggedMissingOutfit;

        std::unordered_map<std::string, std::pair<bool, std::string>> g_lastPushedAdvancedValidity;

        std::mutex                         g_publishedLock;
        Rules::Decision                    g_publishedDecision;
        Rules::WorldSnapshot               g_publishedSnapshot;
        std::map<std::string, std::string> g_publishedAdvancedInvalid;

        std::atomic<bool> g_evalQueued{ false };

        // Heartbeat on its own timer thread
        std::atomic<bool> g_heartbeatStarted{ false };  // guards a double Init() from starting two chains
        float g_heartbeatSeconds = 2.0f;

        void SafeRun(const char* a_what, const std::function<void()>& a_fn) noexcept {
            try {
                a_fn();
            } catch (const std::exception& e) {
                spdlog::error("WorldWatch: {} threw: {}", a_what, e.what());
            } catch (...) {
                spdlog::error("WorldWatch: {} threw a non-standard exception.", a_what);
            }
        }

        double NowSeconds() {
            using Seconds = std::chrono::duration<double>;
            return Seconds(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        std::atomic<double> g_lastCastAt{ -1.0e9 };

        std::atomic<RE::FormID> g_lastCastSpell{ 0 };

        bool PlayerIsCastingNow() {
            const RE::FormID id = g_lastCastSpell.load(std::memory_order_relaxed);
            if (id == 0) {
                return false;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return false;
            }
            auto* form = RE::TESForm::LookupByID(id);
            auto* spell = form ? form->As<RE::MagicItem>() : nullptr;
            return spell != nullptr && player->IsCasting(spell);
        }

        bool CastingHeld() {
            const float tail = Settings::GetSingleton().castHoldSeconds;
            if (tail <= 0.0f) {
                return false;
            }
            const double now = NowSeconds();
            if (PlayerIsCastingNow()) {
                g_lastCastAt.store(now, std::memory_order_relaxed);
                return true;
            }
            return (now - g_lastCastAt.load(std::memory_order_relaxed)) <
                   static_cast<double>(tail);
        }

        // Mirrors StyleRef::Make (StyleRef.cpp) for Rules::FormKey: identical load-order-independent shape, identical
        // GetFile(0) guard against the GetLocalFormID-on-a-runtime-form crash
        bool MakeFormKey(RE::TESForm* a_form, Rules::FormKey& a_out) {
            if (!a_form) {
                return false;
            }
            auto* file = a_form->GetFile(0);
            if (!file) {
                return false;
            }
            a_out.modName     = std::string{ file->GetFilename() };
            a_out.localFormID = a_form->GetLocalFormID();
            return true;
        }

        constexpr std::string_view kGatingMenus[] = {
            RE::InventoryMenu::MENU_NAME, RE::ContainerMenu::MENU_NAME,
            RE::BarterMenu::MENU_NAME,    RE::GiftMenu::MENU_NAME,
            RE::MagicMenu::MENU_NAME,     RE::FavoritesMenu::MENU_NAME,
            RE::JournalMenu::MENU_NAME,   RE::StatsMenu::MENU_NAME,
            RE::TweenMenu::MENU_NAME,     RE::MapMenu::MENU_NAME,
            RE::SleepWaitMenu::MENU_NAME, RE::Console::MENU_NAME,
            RE::RaceSexMenu::MENU_NAME,   RE::CraftingMenu::MENU_NAME,
        };

        std::string GateReason() {
            if (g_editorOpen && g_rulesViewOpen) {
                return {};
            }
            if (g_editorOpen) {
                return "the outfit editor is open";
            }
            if (auto* ui = RE::UI::GetSingleton()) {
                for (const auto& name : kGatingMenus) {
                    if (ui->IsMenuOpen(name)) {
                        return std::string(name) + " is open";
                    }
                }
            }
            if (OS::SamCompat::IsMenuOpen()) {
                return "the SAM menu is open";
            }
            return {};
        }

        bool GateClosed() { return !GateReason().empty(); }

        constexpr std::string_view kUndressItemMenus[] = {
            RE::InventoryMenu::MENU_NAME, RE::ContainerMenu::MENU_NAME,
            RE::BarterMenu::MENU_NAME,    RE::GiftMenu::MENU_NAME,
            RE::FavoritesMenu::MENU_NAME,
        };

        bool UndressItemMenuOpen() {
            if (g_editorOpen) {
                return true;
            }
            if (auto* ui = RE::UI::GetSingleton()) {
                for (const auto& name : kUndressItemMenus) {
                    if (ui->IsMenuOpen(name)) {
                        return true;
                    }
                }
            }
            return false;
        }

        void PushEngineState() {
            RuleStore::EngineState st;
            st.engineEnabled     = g_engineEnabled;
            st.pinned             = g_engine.IsPinned();
            st.pinnedName          = g_engine.IsPinned() ? g_pinnedNameMirror : std::string{};
            st.lastAppliedRuleId  = g_lastAppliedRuleId;
            RuleStore::SetEngineState(std::move(st));
        }

        void NoteEditorTouchedOutfits() {
            if (g_editorOpen) {
                g_editorChangedOutfits.store(true, std::memory_order_relaxed);
            }
        }

        void ClearPinState() {
            g_engine.ClearPin();
            g_pinnedNameMirror.clear();
            g_pinnedLogged      = false;
            g_hasLastSuppressed = false;
        }

        void PublishDecision(const Rules::WorldSnapshot& a_snapshot, const Rules::Decision& a_decision,
                              std::map<std::string, std::string> a_advancedInvalid) {
            std::scoped_lock l(g_publishedLock);
            g_publishedSnapshot        = a_snapshot;
            g_publishedDecision        = a_decision;
            g_publishedAdvancedInvalid = std::move(a_advancedInvalid);
        }

        const Rules::Rule* FindRule(const Rules::RuleSet& a_rules, const std::string& a_id) {
            if (a_id.empty()) {
                return nullptr;
            }
            for (const auto& r : a_rules) {
                if (r.id == a_id) {
                    return &r;
                }
            }
            return nullptr;
        }

        std::string TargetLabel(const Rules::Base& a_base) {
            switch (a_base.kind) {
                case Rules::BaseKind::kOutfit:
                    return fmt::format("'{}'", a_base.outfitName);
                case Rules::BaseKind::kRealGear:
                    return "real gear";
                case Rules::BaseKind::kKeep:
                default:
                    return "current look";
            }
        }

        std::string PinLabel(const std::string& a_pinnedName) {
            return a_pinnedName.empty() ? "real gear" : fmt::format("'{}'", a_pinnedName);
        }

        // ---- Snapshot build ----------------------------------------------

        Rules::WorldSnapshot BuildSnapshot(Rules::RuleSet& a_rules, double a_nowSeconds) {
            Rules::WorldSnapshot snap;
            snap.nowSeconds = a_nowSeconds;

            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return snap;  // default/false-everything; Evaluate() already
                              // gates on pc existing before it gets here
            }

            RE::BGSLocation* loc = player->GetCurrentLocation();
            for (int hops = 0; loc != nullptr && hops < 32; ++hops, loc = loc->parentLoc) {
                loc->ForEachKeyword([&](RE::BGSKeyword* a_kw) {
                    Rules::FormKey key;
                    if (a_kw && MakeFormKey(a_kw, key)) {
                        snap.locationKeywords.push_back(std::move(key));
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }

            if (auto* cell = player->GetParentCell()) {
                Rules::FormKey key;
                if (MakeFormKey(cell, key)) {
                    snap.cell = key;
                }
                snap.interior = cell->IsInteriorCell();

                if (auto* regions = cell->GetRegionList(false)) {
                    for (auto* region : *regions) {
                        Rules::FormKey rkey;
                        if (region && MakeFormKey(region, rkey)) {
                            snap.regions.push_back(std::move(rkey));
                        }
                    }
                }
            }

            if (auto* sky = RE::Sky::GetSingleton()) {
                if (auto* weather = sky->currentWeather) {
                    snap.raining = weather->data.flags.any(RE::TESWeather::WeatherDataFlag::kRainy);
                    snap.snowing = weather->data.flags.any(RE::TESWeather::WeatherDataFlag::kSnow);
                }
            }

            if (auto* calendar = RE::Calendar::GetSingleton()) {
                snap.gameHour = calendar->GetHour();
            }

            snap.inCombat = player->IsInCombat();
            snap.casting  = CastingHeld();  // see CastingHeld: PollFastState reads it too
            snap.sneaking = player->IsSneaking();
            // IsSwimming lives on ActorState, not Actor/PlayerCharacter
            // directly (unlike IsInCombat/IsSneaking, which are on Actor).
            if (auto* state = player->AsActorState()) {
                snap.swimming = state->IsSwimming();
            }

            RE::NiPointer<RE::Actor> mount;
            snap.mounted = player->GetMount(mount);

            if (auto* ui = RE::UI::GetSingleton()) {
                snap.inDialogue = ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME);
            }

            snap.vampire = player->HasKeywordString("Vampire");

            if (auto* changes = player->GetInventoryChanges()) {
                snap.wornSlotMask = SnapshotRealWorn(changes).coverage;
            }

            // Advanced clauses resolved last: main-thread only, per
            // AdvancedCondition.h, and needs a_rules to mark invalid rules.
            AdvancedCondition::Resolve(a_rules, snap);
            return snap;
        }

        // ---- CrashGuard filter (Step 2b) ----------------------------------

        void FilterCrashers(Rules::Overlay& a_overlay, const std::string& a_ruleName) {
            for (auto it = a_overlay.begin(); it != a_overlay.end();) {
                const auto& e = it->second;
                if (e.kind == SlotEntry::Kind::kStyle && CrashGuard::IsCrasher(e.style)) {
                    spdlog::warn(
                        "rules: dropped crasher style '{}'|{:06X} from rule '{}' (slot {})",
                        e.style.modName, e.style.localFormID, a_ruleName, it->first + 30u);
                    it = a_overlay.erase(it);
                } else {
                    ++it;
                }
            }
        }

        void LogApplySuccess(const Rules::RuleSet& a_rules, const Rules::Decision& a_decision) {
            if (a_decision.ruleId.empty()) {
                const std::string prevName =
                    g_lastAppliedRuleName.empty() ? g_lastAppliedRuleId : g_lastAppliedRuleName;
                if (!prevName.empty()) {
                    spdlog::info("rules: cleared overlay (rule '{}' stopped matching)", prevName);
                }
                g_lastAppliedRuleId.clear();
                g_lastAppliedRuleName.clear();
            } else {
                const auto*       rule     = FindRule(a_rules, a_decision.ruleId);
                const std::string ruleName = rule ? rule->name : a_decision.ruleId;
                const int         priority = rule ? rule->priority : 0;
                spdlog::info("rules: applied {} (rule '{}', prio {}, dwell ok)",
                             TargetLabel(a_decision.base), ruleName, priority);
                g_lastAppliedRuleId   = a_decision.ruleId;
                g_lastAppliedRuleName = ruleName;
            }
        }

        void LogSuppressed(const Rules::RuleSet& a_rules, const Rules::Decision& a_decision) {
            const Rules::Target key{ a_decision.ruleId, a_decision.base, a_decision.overlay };
            if (g_hasLastSuppressed && key == g_lastSuppressed) {
                return;
            }
            g_hasLastSuppressed = true;
            g_lastSuppressed    = key;

            if (a_decision.ruleId.empty()) {
                const std::string prevName =
                    g_lastAppliedRuleName.empty() ? g_lastAppliedRuleId : g_lastAppliedRuleName;
                spdlog::info(
                    "rules: suppressed overlay clear (rule '{}' stopped matching, dwell {:.1f}s "
                    "remaining)",
                    prevName.empty() ? "?" : prevName, a_decision.dwellRemaining);
            } else {
                const auto*       rule     = FindRule(a_rules, a_decision.ruleId);
                const std::string ruleName = rule ? rule->name : a_decision.ruleId;
                spdlog::info("rules: suppressed {} (rule '{}', dwell {:.1f}s remaining)",
                             TargetLabel(a_decision.base), ruleName, a_decision.dwellRemaining);
            }
        }

        void LogPaused(const Rules::Decision& a_decision) {
            if (g_pinnedLogged) {
                return;
            }
            g_pinnedLogged = true;
            spdlog::info("rules: paused (manual pin: {})", PinLabel(a_decision.pinnedName));
        }

        // ---- Missing-outfit handling (hazard 5) -----------------------------

        void HandleMissingOutfit(const Rules::Decision& a_decision, const std::string& a_ruleName) {
            if (a_decision.ruleId.empty()) {
                return;  // the no-rule target never names an outfit
            }
            if (!g_loggedMissingOutfit.insert(a_decision.ruleId).second) {
                return;
            }
            spdlog::warn(
                "rules: rule '{}' names outfit '{}' which is not in this save's library; "
                "marking the rule inert.",
                a_ruleName, a_decision.base.outfitName);

            const std::string reason =
                fmt::format("Outfit '{}' not found in this save's library.", a_decision.base.outfitName);
            RuleStore::WithRules([&](Rules::RuleSet& a_rules) {
                for (auto& r : a_rules) {
                    if (r.id == a_decision.ruleId) {
                        r.invalid       = true;
                        r.invalidReason = reason;
                        return;
                    }
                }
            });
        }

        void PersistAdvancedValidity(const Rules::RuleSet& a_rules) {
            for (const auto& r : a_rules) {
                const bool hasAdvanced = std::ranges::any_of(
                    r.conditions,
                    [](const Rules::Condition& c) { return c.kind == Rules::ConditionKind::kAdvanced; });
                if (!hasAdvanced) {
                    const auto it = g_lastPushedAdvancedValidity.find(r.id);
                    if (it == g_lastPushedAdvancedValidity.end()) {
                        continue;
                    }
                    if (it->second.first && r.invalid && r.invalidReason == it->second.second) {
                        RuleStore::WithRules([&](Rules::RuleSet& a_owned) {
                            for (auto& owned : a_owned) {
                                if (owned.id == r.id) {
                                    owned.invalid = false;
                                    owned.invalidReason.clear();
                                    return;
                                }
                            }
                        });
                        spdlog::info(
                            "rules: '{}' no longer has an Advanced clause; cleared the invalid "
                            "marker it left behind.",
                            r.id);
                    }
                    g_lastPushedAdvancedValidity.erase(it);
                    continue;
                }
                const auto it = g_lastPushedAdvancedValidity.find(r.id);
                if (it != g_lastPushedAdvancedValidity.end() && it->second.first == r.invalid &&
                    it->second.second == r.invalidReason) {
                    continue;
                }
                const bool        invalid = r.invalid;
                const std::string reason  = r.invalidReason;
                RuleStore::WithRules([&](Rules::RuleSet& a_owned) {
                    for (auto& owned : a_owned) {
                        if (owned.id == r.id) {
                            owned.invalid       = invalid;
                            owned.invalidReason = reason;
                            return;
                        }
                    }
                });
                g_lastPushedAdvancedValidity[r.id] = { invalid, reason };
            }
        }

        // ---- Application (the gated half) -----------------------------------

        // Latch so a steady deferral logs once rather than every heartbeat
        // (hazard 10, same reasoning as the kSuppressed/kPaused latches).
        std::string g_lastDeferReason;

        void ApplyDecision(const Rules::RuleSet& a_rules, const Rules::Decision& a_decision) {
            const std::string gate = (!g_engineEnabled && !g_exitApplyOnce)
                                         ? "auto-switching is turned off"
                                         : GateReason();
            if (!gate.empty()) {
                if (g_lastDeferReason != gate) {
                    g_lastDeferReason = gate;
                    spdlog::info("rules: '{}' wants to apply but is waiting - {}.",
                                 a_decision.ruleId.empty() ? "(no rule)" : a_decision.ruleId, gate);
                }
                return;
            }
            g_lastDeferReason.clear();

            const auto*       rule     = FindRule(a_rules, a_decision.ruleId);
            const std::string ruleName = rule ? rule->name : a_decision.ruleId;

            Rules::Overlay overlay = a_decision.overlay;
            FilterCrashers(overlay, ruleName.empty() ? "(no rule)" : ruleName);

            const bool realGear = a_decision.base.kind == Rules::BaseKind::kRealGear;
            const std::string_view outfitName =
                a_decision.base.kind == Rules::BaseKind::kOutfit
                    ? std::string_view(a_decision.base.outfitName)
                    : std::string_view{};

            const bool ok = OutfitSession::GetSingleton().ApplyRuleDecision(
                realGear, outfitName, std::move(overlay));
            if (!ok) {
                // hazard 5: nothing was applied, so NoteApplied must not run
                // - that would open a dwell window over a no-op.
                HandleMissingOutfit(a_decision, ruleName);
                return;
            }

            g_engine.NoteApplied(a_decision, NowSeconds());
            OutfitSession::RequestRefresh();
            LogApplySuccess(a_rules, a_decision);
            PushEngineState();  // lastAppliedRuleId just changed
        }

        // ---- The evaluate-and-apply pass -------------------------------------

        void Evaluate() {
            g_evalQueued.store(false, std::memory_order_release);

            auto*      player   = RE::PlayerCharacter::GetSingleton();
            const bool notReady = player == nullptr || player->Get3D() == nullptr;
            if (!g_loadGate.Ready(notReady, NowSeconds())) {
                return;
            }

            Rules::RuleSet       rules    = RuleStore::Merged();
            const double         now      = NowSeconds();
            Rules::WorldSnapshot snapshot = BuildSnapshot(rules, now);
            OutfitSession::GetSingleton().ReconcileStripped(snapshot.wornSlotMask);
            PersistAdvancedValidity(rules);

            std::map<std::string, std::string> advancedInvalid;
            for (const auto& r : rules) {
                if (r.invalid) {
                    advancedInvalid.emplace(r.id, r.invalidReason);
                }
            }

            const Rules::Decision decision = g_engine.Evaluate(rules, snapshot);
            PublishDecision(snapshot, decision, std::move(advancedInvalid));

            switch (decision.outcome) {
                case Rules::Outcome::kNoChange:
                    g_hasLastSuppressed = false;
                    g_pinnedLogged      = false;
                    break;
                case Rules::Outcome::kPaused:
                    g_hasLastSuppressed = false;
                    LogPaused(decision);
                    break;
                case Rules::Outcome::kSuppressed:
                    g_pinnedLogged = false;
                    LogSuppressed(rules, decision);
                    break;
                case Rules::Outcome::kApply:
                    g_hasLastSuppressed = false;
                    g_pinnedLogged      = false;
                    ApplyDecision(rules, decision);
                    break;
            }
        }

        void QueueEvaluate() {
            if (g_evalQueued.exchange(true, std::memory_order_acq_rel)) {
                return;  // already queued; it will see the latest world state
            }
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([] { SafeRun("Evaluate", &Evaluate); });
            } else {
                g_evalQueued.store(false, std::memory_order_release);
            }
        }

        // ---- Sinks -----------------------------------------------------------

        struct MenuSink : RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent* a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                SafeRun("MenuSink", [&] {
                    if (a_event) {
                        QueueEvaluate();
                    }
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MenuSink g_menuSink;

        struct CombatSink : RE::BSTEventSink<RE::TESCombatEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESCombatEvent* a_event,
                RE::BSTEventSource<RE::TESCombatEvent>*) override {
                SafeRun("CombatSink", [&] {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (a_event && player &&
                        (a_event->actor.get() == player || a_event->targetActor.get() == player)) {
                        QueueEvaluate();
                    }
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        CombatSink g_combatSink;

        struct SpellCastSink : RE::BSTEventSink<RE::TESSpellCastEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESSpellCastEvent* a_event,
                RE::BSTEventSource<RE::TESSpellCastEvent>*) override {
                SafeRun("SpellCastSink", [&] {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (!a_event || !player || a_event->object.get() != player) {
                        return;
                    }
                    g_lastCastSpell.store(a_event->spell, std::memory_order_relaxed);
                    g_lastCastAt.store(NowSeconds(), std::memory_order_relaxed);
                    QueueEvaluate();
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        SpellCastSink g_spellCastSink;

        struct DeathSink : RE::BSTEventSink<RE::TESDeathEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESDeathEvent* a_event,
                RE::BSTEventSource<RE::TESDeathEvent>*) override {
                SafeRun("DeathSink", [&] {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (a_event && player &&
                        (a_event->actorDying.get() == player || a_event->actorKiller.get() == player)) {
                        QueueEvaluate();
                    }
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        DeathSink g_deathSink;

        struct EquipSink : RE::BSTEventSink<RE::TESEquipEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESEquipEvent* a_event,
                RE::BSTEventSource<RE::TESEquipEvent>*) override {
                SafeRun("EquipSink", [&] {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (a_event && player && a_event->actor && a_event->actor.get() == player) {
                        if (!a_event->equipped) {
                            if (const auto* armo =
                                    RE::TESForm::LookupByID<RE::TESObjectARMO>(a_event->baseObject)) {
                                OutfitSession::GetSingleton().NotePlayerUnequip(
                                    armo->GetSlotMask().underlying(), UndressItemMenuOpen());
                            }
                        }
                        QueueEvaluate();
                    }
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        EquipSink g_equipSink;

        std::atomic<bool> g_heartbeatStop{ false };

        struct FastState {
            bool sneaking{};
            bool swimming{};
            bool mounted{};
            bool inDialogue{};
            bool casting{};

            bool operator==(const FastState&) const = default;
        };
        FastState g_lastFast;
        bool      g_hasLastFast{ false };

        void PollFastState() {
            // The repair's armed check, run when it falls due. Cheap when nothing
            // is armed, which is nearly always.
            OverlayReconcile::Tick();
            auto* player = RE::PlayerCharacter::GetSingleton();
            MakeupApi::ReassertSkinTone(player);
            // The worn-set watch, an instrument: says the moment any writer
            // changes what the list wears.
            MakeupApi::NoteHeartbeat(player);
            MakeupApi::RunDelayedFaceRebake(player);
            MakeupApi::PrivatiseAliasedFace(player);
            RaceMenuMorphApi::RunPushUpProbe();
            OverlayApi::RunNodePropertyPush();
            OutfitSession::RunPushUpReassert();
            if (!player || !player->Get3D()) {
                g_hasLastFast = false;
                return;
            }
            FastState now;
            now.sneaking = player->IsSneaking();
            if (auto* state = player->AsActorState()) {
                now.swimming = state->IsSwimming();
            }
            RE::NiPointer<RE::Actor> mount;
            now.mounted = player->GetMount(mount);
            if (auto* ui = RE::UI::GetSingleton()) {
                now.inDialogue = ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME);
            }
            now.casting = CastingHeld();

            if (!g_hasLastFast) {
                g_lastFast    = now;
                g_hasLastFast = true;
                return;
            }
            if (now == g_lastFast) {
                return;
            }
            g_lastFast = now;
            QueueEvaluate();  // coalesced like every other trigger
        }

        void HeartbeatLoop() {
            constexpr auto kSlice = std::chrono::milliseconds(100);
            double         last   = NowSeconds();
            while (!g_heartbeatStop.load(std::memory_order_acquire)) {
                std::this_thread::sleep_for(kSlice);
                if (auto* task = SKSE::GetTaskInterface()) {
                    task->AddTask([] { SafeRun("PollFastState", &PollFastState); });
                }
                const double now = NowSeconds();
                if (now - last < static_cast<double>(g_heartbeatSeconds)) {
                    continue;
                }
                last = now;
                SafeRun("HeartbeatTick", [] {
                    QueueEvaluate();  // coalesced (finding 2) with every other trigger
                });
            }
        }

        void StartHeartbeatOnce() {
            if (g_heartbeatStarted.exchange(true, std::memory_order_acq_rel)) {
                return;
            }
            try {
                std::thread(HeartbeatLoop).detach();
            } catch (const std::exception& e) {
                spdlog::error(
                    "WorldWatch: could not start the heartbeat thread ({}); rules will still "
                    "evaluate on menu/combat/death/equip events.",
                    e.what());
                g_heartbeatStarted.store(false, std::memory_order_release);
            }
        }
    }  // namespace

    void Init() {
        SafeRun("Init", [] {
            const auto& settings = OS::Settings::GetSingleton();
            g_heartbeatSeconds   = settings.heartbeatSeconds;
            g_engine.SetMinDwellSeconds(settings.minDwellSeconds);

            if (auto* ui = RE::UI::GetSingleton()) {
                ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_menuSink);
            }
            if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
                holder->AddEventSink<RE::TESCombatEvent>(&g_combatSink);
                holder->AddEventSink<RE::TESDeathEvent>(&g_deathSink);
                holder->AddEventSink<RE::TESEquipEvent>(&g_equipSink);
                holder->AddEventSink<RE::TESSpellCastEvent>(&g_spellCastSink);
            }
            StartHeartbeatOnce();
            spdlog::info(
                "WorldWatch: registered (menu/combat/death/equip sinks, {}s heartbeat, {}s min dwell).",
                g_heartbeatSeconds, settings.minDwellSeconds);
        });
    }

    void OnSaveLoaded() {
        SafeRun("OnSaveLoaded", [] {
            g_engine.ResetForLoad();
            const auto state = RuleStore::GetEngineState();
            g_engineEnabled   = state.engineEnabled;
            // hazard 3: seed the engine's pin from the co-save's mirror -
            // miss this and a pinned save loads unpaused.
            if (state.pinned) {
                g_engine.SetPinned(state.pinnedName);
                g_pinnedNameMirror = state.pinnedName;
            } else {
                ClearPinState();
            }
            g_lastAppliedRuleId = state.lastAppliedRuleId;
            g_lastAppliedRuleName.clear();  // resolved lazily from the rule set on first use
            g_hasLastSuppressed = false;
            g_pinnedLogged      = false;
            g_loggedMissingOutfit.clear();
            g_lastPushedAdvancedValidity.clear();
            g_lastCastSpell.store(0, std::memory_order_relaxed);
            g_lastCastAt.store(-1.0e9, std::memory_order_relaxed);
            g_loadGate = RefreshGate::BlockingCooldown{};
            AdvancedCondition::ClearCache();
            spdlog::info("WorldWatch: save loaded ({}{}).",
                         g_engineEnabled ? "engine on" : "engine off",
                         state.pinned ? ", pinned" : "");
        });
        QueueEvaluate();
    }

    void OnRevert() {
        SafeRun("OnRevert", [] {
            g_engine.ResetForLoad();
            ClearPinState();
            g_engineEnabled = true;
            g_lastAppliedRuleId.clear();
            g_lastAppliedRuleName.clear();
            g_loggedMissingOutfit.clear();
            g_lastPushedAdvancedValidity.clear();
            g_lastCastSpell.store(0, std::memory_order_relaxed);  // see OnSaveLoaded
            g_lastCastAt.store(-1.0e9, std::memory_order_relaxed);
            g_loadGate = RefreshGate::BlockingCooldown{};  // review finding 4
            AdvancedCondition::ClearCache();                // review finding 9
            // ruleOverlay_ itself is cleared by OutfitSession::OnRevert
            // (already wired, OutfitSession.cpp) - not this function's job.
        });
    }

    void SetMenuOpen(bool a_anyMenuOpen) {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([a_anyMenuOpen] {
                SafeRun("SetMenuOpen", [a_anyMenuOpen] {
                    if (!a_anyMenuOpen) {
                        Evaluate();  // a menu just closed - retry now, not next heartbeat
                    } else {
                        QueueEvaluate();
                    }
                });
            });
        }
    }

    void SetEditorOpen(bool a_open) {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([a_open] {
                SafeRun("SetEditorOpen", [a_open] {
                    g_editorOpen = a_open;
                    if (a_open) {
                        g_editorEntryBase = g_engine.AppliedBase();
                        g_editorChangedOutfits.store(false, std::memory_order_relaxed);
                        return;
                    }

                    if (g_engine.IsPinned()) {
                        const auto  snap   = OutfitSession::GetSingleton().SnapshotLibrary();
                        const auto* active = snap.Active();
                        const bool  leftOnRulesPick =
                            g_editorEntryBase.kind == Rules::BaseKind::kOutfit
                                ? (active != nullptr &&
                                   active->name == g_editorEntryBase.outfitName)
                                : (g_editorEntryBase.kind == Rules::BaseKind::kRealGear &&
                                   active == nullptr);
                        if (Rules::ShouldClearPinOnEditorExit(g_editorChangedOutfits.load(std::memory_order_relaxed),
                                                              leftOnRulesPick)) {
                            spdlog::info(
                                "rules: editor closed after an outfit change ({}), so auto "
                                "switching resumes without a Resume press.",
                                leftOnRulesPick ? "left on the rules' own pick"
                                                : "left on a hand-picked outfit");
                            ClearPinState();
                        }
                    }
                    // Cleared either way. It describes one editor session and a
                    // later close must not be able to read an older one's answer.
                    g_editorEntryBase = Rules::Base{};

                    if (Rules::ShouldApplyOnEditorExit(g_engineEnabled,
                                                       g_editorChangedOutfits.load(
                                                           std::memory_order_relaxed))) {
                        spdlog::info(
                            "rules: editor closed after an outfit change with auto switching off, so one apply pass "
                            "runs");
                        g_exitApplyOnce = true;
                        Evaluate();
                        g_exitApplyOnce = false;
                        PushEngineState();  // the pin may have just been cleared
                        return;
                    }

                    Evaluate();  // last gate cleared - retry now, not next heartbeat
                });
            });
        }
    }

    bool PinResolvesOnEditorExit() {
        return g_editorChangedOutfits.load(std::memory_order_relaxed);
    }

    void SetRulesViewOpen(bool a_open) {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([a_open] {
                SafeRun("SetRulesViewOpen", [a_open] {
                    g_rulesViewOpen = a_open;
                    if (a_open) {
                        Evaluate();
                    }
                });
            });
        }
    }

    void NotifyManualPick(std::string_view a_outfitName) {
        const std::string name(a_outfitName);
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([name] {
                SafeRun("NotifyManualPick", [name] {
                    NoteEditorTouchedOutfits();
                    g_engine.SetPinned(name);
                    g_pinnedNameMirror  = name;
                    g_pinnedLogged      = false;
                    g_hasLastSuppressed = false;
                    OutfitSession::GetSingleton().ClearRuleOverlay();
                    OutfitSession::RequestRefresh();
                    PushEngineState();
                    Evaluate();  // logs "paused" immediately via LogPaused
                });
            });
        }
    }

    void NotifyOutfitRenamed(std::string_view a_from, std::string_view a_to) {
        const std::string from(a_from);
        const std::string to(a_to);
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([from, to] {
                SafeRun("NotifyOutfitRenamed", [from, to] {
                    NoteEditorTouchedOutfits();
                    RuleStore::RenameOutfitEverywhere(from, to);
                    if (g_engine.IsPinned() && g_pinnedNameMirror == from) {
                        g_engine.RenamePin(from, to);
                        g_pinnedNameMirror = to;
                        g_pinnedLogged     = false;
                        PushEngineState();
                        Evaluate();
                    }
                });
            });
        }
    }

    void NotifyOutfitDeleted(std::string_view a_name) {
        const std::string name(a_name);
        if (name.empty()) {
            return;  // nothing to reconsider
        }
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([name] {
                SafeRun("NotifyOutfitDeleted", [name] {
                    NoteEditorTouchedOutfits();
                    g_engine.ForgetApplied();
                    OutfitSession::GetSingleton().ClearRuleOverlay();
                    OutfitSession::RequestRefresh();
                    spdlog::info(
                        "rules: outfit '{}' deleted; forgetting the applied target so rules "
                        "re-derive.",
                        name);
                    Evaluate();
                });
            });
        }
    }

    void Resume() {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] {
                SafeRun("Resume", [] {
                    ClearPinState();
                    PushEngineState();
                    Evaluate();  // the resulting switch lands immediately
                });
            });
        }
    }

    void SetEngineEnabled(bool a_enabled) {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([a_enabled] {
                SafeRun("SetEngineEnabled", [a_enabled] {
                    const bool was  = g_engineEnabled;
                    g_engineEnabled = a_enabled;
                    if (was && !a_enabled) {
                        // hazard 4: same reasoning as NotifyManualPick - the engine going quiet must not leave a stale
                        // overlay composed over whatever the player is wearing
                        OutfitSession::GetSingleton().ClearRuleOverlay();
                        OutfitSession::RequestRefresh();
                    }
                    if (!was && a_enabled) {
                        ClearPinState();
                    }
                    PushEngineState();
                    Evaluate();
                });
            });
        }
    }

    void RequestEvaluation() { QueueEvaluate(); }

    void RequestEvaluationForUserEdit() {
        // Not QueueEvaluate: the latch has to be set on the main thread before the evaluation reads it, and RulesUI
        // calls this from the render thread
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] {
                SafeRun("RequestEvaluationForUserEdit", [] {
                    g_engine.BypassDwellOnce();
                    Evaluate();
                });
            });
        }
    }

    Published GetPublished() {
        std::scoped_lock l(g_publishedLock);
        return Published{ g_publishedDecision, g_publishedSnapshot, g_publishedAdvancedInvalid };
    }
}  // namespace OS::WorldWatch
