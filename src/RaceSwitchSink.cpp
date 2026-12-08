#include "RaceSwitchSink.h"

#include "NpcResolve.h"
#include "OutfitSession.h"

namespace OS::RaceSwitchSink {
    namespace {
        // The ActorTypeCreature keyword (Skyrim.esm 0x00013795): every beast/ creature race carries it, no humanoid
        // race does
        constexpr RE::FormID kActorTypeCreatureID = 0x00013795;

        // Written on the game thread by the sink, read from the menu thread by HeadEditorSink
        std::atomic<std::uint32_t> g_playerSwitches{ 0 };

        RE::BGSKeyword* ActorTypeCreature() noexcept {
            static RE::BGSKeyword* kw = []() -> RE::BGSKeyword* {
                auto* dh = RE::TESDataHandler::GetSingleton();
                auto* k  = dh ? dh->LookupForm<RE::BGSKeyword>(kActorTypeCreatureID, "Skyrim.esm")
                              : nullptr;
                if (!k) {
                    spdlog::warn(
                        "RaceSwitchSink: ActorTypeCreature keyword not found, so beast forms don't suspend the "
                        "override");
                }
                return k;
            }();
            return kw;
        }

        // True iff a_race is a beast/creature race (no styleable humanoid biped)
        bool RaceIsBeast(RE::TESRace* a_race) noexcept {
            auto* kw = ActorTypeCreature();
            return kw && a_race && a_race->HasKeyword(kw);
        }

        void Handle(const RE::TESSwitchRaceCompleteEvent* a_event) {
            if (!a_event || !a_event->subject) {
                return;
            }
            auto* actor = a_event->subject->As<RE::Actor>();
            if (!actor) {
                return;  // a non-actor reference "switched race" - never happens; defensive
            }
            auto* base = actor->GetActorBase();
            if (!base) {
                return;
            }
            const bool suspend = NpcResolve::ShouldSuspendForRace(RaceIsBeast(actor->GetRace()));

            auto&       session = OutfitSession::GetSingleton();
            auto* const player  = RE::PlayerCharacter::GetSingleton();
            if (player && actor == player) {
                g_playerSwitches.fetch_add(1, std::memory_order_relaxed);
                if (suspend) {
                    session.Suspend();
                } else {
                    session.Resume();
                }
                return;
            }

            const std::uint32_t baseFormID = base->GetFormID();
            if (suspend) {
                session.SuspendActor(baseFormID);
            } else {
                session.ResumeActor(baseFormID);
                OutfitSession::RequestRefreshActor(actor->GetHandle());
            }
        }

        struct Sink : RE::BSTEventSink<RE::TESSwitchRaceCompleteEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESSwitchRaceCompleteEvent*               a_event,
                RE::BSTEventSource<RE::TESSwitchRaceCompleteEvent>*) override {
                try {
                    Handle(a_event);
                } catch (const std::exception& e) {
                    spdlog::error("RaceSwitchSink threw: {}", e.what());
                } catch (...) {
                    spdlog::error("RaceSwitchSink threw a non-standard exception.");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        Sink g_sink;
    }  // namespace

    std::uint32_t PlayerSwitchCount() {
        return g_playerSwitches.load(std::memory_order_relaxed);
    }

    void Register() {
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESSwitchRaceCompleteEvent>(&g_sink);
            spdlog::info("RaceSwitchSink: registered (race-switch suspension, player + NPC).");
        }
    }
}  // namespace OS::RaceSwitchSink
