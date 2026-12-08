#include "BodyWeight.h"

#include "BodyStudioProof.h"
#include "OutfitSession.h"

#include <spdlog/spdlog.h>

namespace OS::BodyWeight {
    namespace {
        [[nodiscard]] RE::TESNPC* BaseOf(RE::Actor* a_actor) {
            return a_actor ? a_actor->GetActorBase() : nullptr;
        }
    }  // namespace

    float Of(RE::Actor* a_actor) {
        if (auto* base = BaseOf(a_actor)) {
            return base->GetWeight();
        }
        return 0.0f;
    }

    bool CanEdit(RE::Actor* a_actor) {
        auto* base = BaseOf(a_actor);
        return base && base->IsUnique();
    }

    void Set(RE::Actor* a_actor, float a_weight) {
        if (!a_actor || !CanEdit(a_actor)) {
            return;
        }
        const float weight = a_weight < 0.0f ? 0.0f : (a_weight > 100.0f ? 100.0f : a_weight);

        const auto handle = a_actor->GetHandle();
        auto*      task   = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        task->AddTask([handle, weight] {
            const auto ptr = handle.get();
            auto*      actor = ptr ? ptr.get() : nullptr;
            auto*      base  = actor ? actor->GetActorBase() : nullptr;
            if (!base || !base->IsUnique()) {
                return;
            }
            if (base->weight == weight) {
                return;  // nothing moved; do not pay for a refresh
            }
            const float was = base->weight;
            base->weight    = weight;

            spdlog::info("BodyWeight: '{}' weight {:.1f} -> {:.1f}.",
                         actor->GetName() ? actor->GetName() : "(unnamed)", was, weight);
        });
    }
}  // namespace OS::BodyWeight
