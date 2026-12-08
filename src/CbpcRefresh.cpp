#include "CbpcRefresh.h"

#include "CbpcArmorClass.h"  // Reassert: the ladder's rebuild may wipe the push
#include "VmCall.h"  // a static call that refuses instead of dereferencing null

#include <chrono>
#include <thread>

namespace OS::CbpcRefresh {
    namespace {
        // Answer sink for the fire-and-forget dispatch; the VM requires a
        // functor and the answer is worth one debug line.
        class RefreshAnswer final : public RE::BSScript::IStackCallbackFunctor {
        public:
            explicit RefreshAnswer(const char* a_native) : native(a_native) {}

            void operator()(RE::BSScript::Variable) override {
                spdlog::debug("CbpcRefresh: {} answered.", native);
            }
            void SetObject(
                const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            const char* native;
        };

        void DispatchGlobal(const char* a_native) {
            auto* const vm =
                RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) {
                return;
            }
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{
                new RefreshAnswer(a_native)
            };
            auto* const args = RE::MakeFunctionArguments();
            const bool  ok =
                VmCall::Static(vm, "CBPCPluginScript", a_native, args, cb);
            spdlog::info("CbpcRefresh: CBPCPluginScript.{} {}.", a_native,
                         ok ? "dispatched" : "REFUSED");
        }

        void DispatchBoth() {
            auto* const player = RE::PlayerCharacter::GetSingleton();
            auto* const vm =
                RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!player || !vm) {
                return;
            }
            for (const char* native : { "RefreshActorBounceSettings",
                                        "RefreshActorCollisionSettings" }) {
                RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{
                    new RefreshAnswer(native)
                };
                auto* const args =
                    RE::MakeFunctionArguments(static_cast<RE::Actor*>(player));
                const bool ok =
                    VmCall::Static(vm, "CBPCPluginScript", native, args, cb);
                spdlog::info(
                    "CbpcRefresh: CBPCPluginScript.{} {}, as CBPC never rebuilds its bone list on a sex change",
                    native, ok ? "dispatched for the player" :
                                 "REFUSED (CBPC absent or too old); the body "
                                 "stays still until a save load");
            }
        }

        void SendNiNodeUpdate() {
            auto* const player = RE::PlayerCharacter::GetSingleton();
            auto* const source = SKSE::GetNiNodeUpdateEventSource();
            if (!player || !source) {
                return;
            }
            SKSE::NiNodeUpdateEvent evt{ player };
            source->SendEvent(&evt);
            spdlog::info(
                "CbpcRefresh: NiNodeUpdate sent for the player, so CBPC rescans its bones");
        }
    }  // namespace

    void QueueAfterSwitch() {
        std::thread([] {
            std::this_thread::sleep_for(std::chrono::milliseconds(2500));
            if (auto* const tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([] { DispatchBoth(); });
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            if (auto* const tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([] { SendNiNodeUpdate(); });
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            if (auto* const tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([] { CbpcArmorClass::Reassert(); });
            }
        }).detach();
    }
}  // namespace OS::CbpcRefresh
