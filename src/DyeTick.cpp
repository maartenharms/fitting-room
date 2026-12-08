#include "DyeTick.h"

#include "DyePromotion.h"  // TickIntervalFor, PokeActionFor: the pure decisions
#include "DyeUnlockCard.h"
#include "EditorWindow.h"
#include "Settings.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

namespace OS::DyeTick {
    namespace {
        double NowSeconds() {
            using Seconds = std::chrono::duration<double>;
            return Seconds(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        std::mutex            g_passLock;
        std::function<void()> g_pass;

        std::atomic<bool>   g_started{ false };  // the thread exists
        std::atomic<bool>   g_running{ false };  // a save is live
        std::atomic<int>    g_intervalSec{ 30 };
        std::atomic<bool>   g_inFlight{ false };
        std::atomic<double> g_lastRun{ 0.0 };
        std::atomic<int>    g_passesThisLoad{ 0 };

        std::atomic<double> g_pokeDue{ 0.0 };
        constexpr double    kPokeDelaySec  = 1.5;
        constexpr double    kPokeMinGapSec = 5.0;
        // Which tracked stats are worth a poke: the ones the rules name, set
        // beside the stats request so it follows a rules reload.
        std::mutex                         g_filterLock;
        std::set<std::string, std::less<>> g_statFilter;

        // The engine events a rule can turn on, each a poke. They arrive on
        // the game thread; Poke is atomics only, so the thread does not matter.
        struct PokeSink final : RE::BSTEventSink<RE::TESQuestStageEvent>,
                                RE::BSTEventSink<RE::TESTrackedStatsEvent>,
                                RE::BSTEventSink<RE::LevelIncrease::Event>,
                                RE::BSTEventSink<RE::SkillIncrease::Event> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESQuestStageEvent*,
                RE::BSTEventSource<RE::TESQuestStageEvent>*) override {
                Poke("a quest stage");
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESTrackedStatsEvent* a_event,
                RE::BSTEventSource<RE::TESTrackedStatsEvent>*) override {
                if (a_event && a_event->stat.c_str() && *a_event->stat.c_str()) {
                    bool named = false;
                    {
                        std::scoped_lock lk(g_filterLock);
                        named = g_statFilter.contains(std::string_view{ a_event->stat.c_str() });
                    }
                    if (named) {
                        Poke("a tracked stat the rules name");
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(
                const RE::LevelIncrease::Event*,
                RE::BSTEventSource<RE::LevelIncrease::Event>*) override {
                Poke("a level");
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(
                const RE::SkillIncrease::Event*,
                RE::BSTEventSource<RE::SkillIncrease::Event>*) override {
                Poke("a skill");
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        PokeSink g_pokeSink;

        constexpr double kFirstTickSec = 10.0;

        [[nodiscard]] bool MayRunNow() {
            if (!g_running.load(std::memory_order_acquire)) {
                return false;
            }
            if (OS::EditorWindow::IsOpen()) {
                return false;
            }
            return true;
        }

        void RunOnGameThread() {
            if (g_inFlight.exchange(true, std::memory_order_acq_rel)) {
                return;
            }
            auto* task = SKSE::GetTaskInterface();
            if (!task) {
                g_inFlight.store(false, std::memory_order_release);
                return;
            }
            task->AddTask([] {
                // Re-checked on the game thread: the editor can have opened, or
                // a load started, between the post and the run.
                if (MayRunNow()) {
                    if (g_passesThisLoad.load(std::memory_order_relaxed) >= 1 &&
                        !OS::DyeUnlockCard::Armed()) {
                        OS::DyeUnlockCard::Arm();
                        spdlog::info("Dye unlocks: the baseline is taken, so colours "
                                     "earned from here on are announced on screen.");
                    }
                    std::function<void()> pass;
                    {
                        std::scoped_lock lk(g_passLock);
                        pass = g_pass;
                    }
                    if (pass) {
                        pass();
                        g_passesThisLoad.fetch_add(1, std::memory_order_relaxed);
                    }
                }
                g_inFlight.store(false, std::memory_order_release);
            });
        }

        void Loop() {
            constexpr auto kSlice = std::chrono::milliseconds(100);
            for (;;) {
                std::this_thread::sleep_for(kSlice);
                if (!g_running.load(std::memory_order_acquire)) {
                    continue;
                }
                const int interval = g_intervalSec.load(std::memory_order_relaxed);
                if (interval <= 0) {
                    continue;  // parked by the INI
                }
                const double now  = NowSeconds();
                const double last = g_lastRun.load(std::memory_order_relaxed);
                switch (PokeActionFor(now, g_pokeDue.load(std::memory_order_relaxed), last,
                                      OS::DyeUnlockCard::Armed(), kPokeMinGapSec)) {
                    case PokeAction::kRun:
                        if (MayRunNow()) {
                            g_pokeDue.store(0.0, std::memory_order_relaxed);
                            g_lastRun.store(now, std::memory_order_relaxed);
                            RunOnGameThread();
                            continue;
                        }
                        break;  // the editor is up: the poke keeps waiting
                    case PokeAction::kDrop:
                        g_pokeDue.store(0.0, std::memory_order_relaxed);
                        break;
                    case PokeAction::kWait:
                        break;
                }
                const double due =
                    g_passesThisLoad.load(std::memory_order_relaxed) == 0
                        ? kFirstTickSec
                        : static_cast<double>(interval);
                if (now - last < due) {
                    continue;
                }
                g_lastRun.store(now, std::memory_order_relaxed);
                RunOnGameThread();
            }
        }

        void StartThreadOnce() {
            if (g_started.exchange(true, std::memory_order_acq_rel)) {
                return;
            }
            try {
                std::thread(Loop).detach();
                spdlog::info("Dye unlocks: the gameplay tick is running");
            } catch (const std::exception& e) {
                spdlog::error(
                    "Dye unlocks: couldn't start the gameplay tick ({}), so colours are only earned at load and on "
                    "opening the editor, with no announcement",
                              e.what());
                g_started.store(false, std::memory_order_release);
            }
        }
    }  // namespace

    void SetPass(std::function<void()> a_pass) {
        std::scoped_lock lk(g_passLock);
        g_pass = std::move(a_pass);
    }

    void ApplySettings() {
        const auto& cfg = OS::Settings::GetSingleton();
        g_intervalSec.store(TickIntervalFor(cfg.dyeUnlocks, cfg.dyeTickSeconds),
                            std::memory_order_relaxed);
        if (g_running.load(std::memory_order_acquire) &&
            g_intervalSec.load(std::memory_order_relaxed) > 0) {
            StartThreadOnce();
        }
    }

    void Poke(const char* a_why) {
        if (!g_running.load(std::memory_order_acquire)) {
            return;
        }
        double       expected = 0.0;
        const double due      = NowSeconds() + kPokeDelaySec;
        if (g_pokeDue.compare_exchange_strong(expected, due, std::memory_order_acq_rel)) {
            spdlog::debug("Dye unlocks: poked by {}, so a pass runs in about {:.1f} s "
                          "rather than at the next tick.",
                          a_why ? a_why : "an event", kPokeDelaySec);
        }
    }

    void InstallEventSinks() {
        if (auto* const holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESQuestStageEvent>(&g_pokeSink);
            holder->AddEventSink<RE::TESTrackedStatsEvent>(&g_pokeSink);
        }
        if (auto* const src = RE::LevelIncrease::GetEventSource()) {
            src->AddEventSink(
                static_cast<RE::BSTEventSink<RE::LevelIncrease::Event>*>(&g_pokeSink));
        }
        if (auto* const src = RE::SkillIncrease::GetEventSource()) {
            src->AddEventSink(
                static_cast<RE::BSTEventSink<RE::SkillIncrease::Event>*>(&g_pokeSink));
        }
        spdlog::info(
            "Dye unlocks: quest stages, tracked stats, levels and skills trigger a pass, so earned colours arrive "
            "within seconds");
    }

    void SetStatFilter(std::set<std::string, std::less<>> a_names) {
        std::scoped_lock lk(g_filterLock);
        g_statFilter = std::move(a_names);
    }

    void Start() {
        ApplySettings();
        g_passesThisLoad.store(0, std::memory_order_relaxed);
        g_lastRun.store(NowSeconds(), std::memory_order_relaxed);
        g_running.store(true, std::memory_order_release);
        if (g_intervalSec.load(std::memory_order_relaxed) > 0) {
            StartThreadOnce();
        }
    }

    void Stop() {
        g_running.store(false, std::memory_order_release);
        g_passesThisLoad.store(0, std::memory_order_relaxed);
    }
}  // namespace OS::DyeTick
