#include "NpcLoadSink.h"

#include "NpcHair.h"  // HoldsHeadPartFor: the other half of "is she one of ours"
#include "NpcIdentity.h"
#include "OutfitSession.h"

namespace OS::NpcLoadSink {
    namespace {
        // Split out of ProcessEvent so the sink stays a one-line try/catch
        // wrapper, exactly as RaceSwitchSink does.
        void Handle(const RE::TESObjectLoadedEvent* a_event) {
            if (!a_event || !a_event->loaded) {
                return;  // an unload has no geometry to put anything back onto
            }
            auto* const form  = RE::TESForm::LookupByID(a_event->formID);
            auto* const actor = form ? form->As<RE::Actor>() : nullptr;
            if (!actor) {
                return;
            }
            if (actor->IsPlayerRef()) {
                static int playerLoads = 0;
                spdlog::debug("NpcLoadSink: the player's 3D reported loaded (#{}), so the follower re-apply skips him",
                             ++playerLoads);
                return;
            }
            auto* const base = actor->GetActorBase();
            if (!base || base->IsDynamicForm()) {
                return;  // no persistent identity, so nothing could be assigned
            }
            const auto key = NpcKeyFor(base);
            if (!key) {
                return;
            }
            const auto assignments = OutfitSession::GetSingleton().SnapshotNpcAssignments();
            if (!assignments.contains(*key) && !NpcHair::HoldsHeadPartFor(actor)) {
                return;  // not one of ours, by either store
            }
            OutfitSession::RequestRefreshActor(actor->GetHandle());
            spdlog::debug("NpcLoadSink: '{}' {:08X} loaded 3D - re-applying her look "
                          ".",
                          actor->GetName(), actor->GetFormID());
        }

        struct Sink : RE::BSTEventSink<RE::TESObjectLoadedEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESObjectLoadedEvent*               a_event,
                RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override {
                // BSTEventSink contract: never throw into the engine.
                try {
                    Handle(a_event);
                } catch (const std::exception& e) {
                    spdlog::error("NpcLoadSink threw: {}", e.what());
                } catch (...) {
                    spdlog::error("NpcLoadSink threw a non-standard exception.");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        Sink g_sink;
    }  // namespace

    void Register() {
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
            holder->AddEventSink<RE::TESObjectLoadedEvent>(&g_sink);
            spdlog::info("NpcLoadSink: registered (re-apply follower looks when their 3D "
                         "is rebuilt - cell change, fast travel, streaming).");
        }
    }
}  // namespace OS::NpcLoadSink
