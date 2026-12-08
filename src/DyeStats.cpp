#include "PCH.h"

#include "DyeStats.h"

#include "VmCall.h"  // a static call that refuses instead of dereferencing null

#include <mutex>
#include <utility>

namespace OS::DyeStats {
    namespace {
        std::mutex                                     g_lock;
        std::unordered_map<std::string, std::uint32_t> g_values;
        std::uint64_t g_generation = 0;
        std::size_t   g_outstanding = 0;
        // Held rather than called inline, because it must run once the last
        // answer lands and any answer might be the last.
        std::function<void()> g_onSettled;

        void LogValues();

        class StatCallback : public RE::BSScript::IStackCallbackFunctor {
        public:
            StatCallback(std::string a_name, std::uint64_t a_generation) :
                name_(std::move(a_name)), generation_(a_generation) {}

            void operator()(RE::BSScript::Variable a_result) override {
                // This runs on the VM'S thread, with the dispatching call long off the stack
                std::function<void()> settled;
                {
                    std::scoped_lock lock(g_lock);
                    if (generation_ != g_generation) {
                        return;
                    }
                    if (a_result.IsInt()) {
                        const auto v = a_result.GetSInt();
                        g_values[name_] = v > 0 ? static_cast<std::uint32_t>(v) : 0u;
                    } else {
                        spdlog::warn("Dye stats: '{}' answered a non-integer, so "
                                     "it counts as 0 and its colours stay locked.",
                                     name_);
                    }
                    if (g_outstanding > 0 && --g_outstanding == 0) {
                        settled = std::move(g_onSettled);
                        g_onSettled = nullptr;
                        LogValues();
                    }
                }
                if (!settled) {
                    return;
                }
                // Marshalled to the main thread, never run here
                if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([settled = std::move(settled)]() { settled(); });
                } else {
                    spdlog::warn(
                        "Dye stats: no task interface for the promotion pass, so the colours they gate wait for the "
                        "next load");
                }
            }

            bool CanSave() const override { return false; }

            void SetObject(
                const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            std::string   name_;
            std::uint64_t generation_{ 0 };
        };

        std::unordered_map<std::string, std::uint32_t> g_logged;

        void LogValues() {
            const bool  first = g_logged.empty();
            std::size_t moved = 0;
            for (const auto& [name, value] : g_values) {
                const auto it = g_logged.find(name);
                if (first || it == g_logged.end() || it->second != value) {
                    spdlog::info("Dye stats: '{}' = {}", name, value);
                    ++moved;
                }
            }
            g_logged = g_values;
            if (!first && moved == 0) {
                spdlog::debug("Dye stats: {} counter(s), none moved.",
                              g_values.size());
            }
        }
    }  // namespace

    void Request(const std::set<std::string, std::less<>>& a_names,
                 std::function<void()>                     a_onSettled) {
        Forget();

        if (a_names.empty()) {
            return;
        }

        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) {
            spdlog::warn("Dye stats: no Papyrus VM, so {} stat(s) cannot be "
                         "read and every colour gating on one stays locked "
                         "this session.",
                         a_names.size());
            return;
        }

        std::uint64_t generation = 0;
        {
            std::scoped_lock lock(g_lock);
            generation    = ++g_generation;
            g_outstanding = a_names.size();
            g_onSettled   = std::move(a_onSettled);
        }

        std::size_t refused = 0;
        for (const auto& name : a_names) {
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{
                new StatCallback(name, generation)
            };
            auto* args = RE::MakeFunctionArguments(RE::BSFixedString(name));
            if (!VmCall::Static(vm, "Game", "QueryStat", args, cb)) {
                ++refused;
            }
        }

        if (refused == 0) {
            spdlog::info("Dye stats: asked for {} counter(s); answers land on "
                         "the VM thread and promotion runs again when they do.",
                         a_names.size());
            return;
        }

        // A refused dispatch never calls back, so its share of the outstanding count has to come off here or the settle
        // callback waits for an answer that is not coming and the second promotion pass never runs
        std::function<void()> settled;
        {
            std::scoped_lock lock(g_lock);
            if (generation != g_generation) {
                return;              // superseded while we were dispatching
            }
            g_outstanding = refused > g_outstanding ? 0 : g_outstanding - refused;
            if (g_outstanding == 0) {
                settled     = std::move(g_onSettled);
                g_onSettled = nullptr;
            }
        }
        spdlog::warn("Dye stats: the VM refused {} of {} dispatch(es), so those counters read 0 this session",
                     refused, a_names.size());
        if (settled) {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([settled = std::move(settled)]() { settled(); });
            }
        }
    }

    std::unordered_map<std::string, std::uint32_t> Values() {
        std::scoped_lock lock(g_lock);
        return g_values;
    }

    void Forget() {
        std::scoped_lock lock(g_lock);
        g_values.clear();
        g_logged.clear();
        ++g_generation;
        g_outstanding = 0;
        g_onSettled   = nullptr;
    }
}  // namespace OS::DyeStats
