#include "NodeTransformApi.h"

#include <cstdint>

#include "../extern/RaceMenu/IPluginInterface.h"

namespace OS::NodeTransformApi {
    namespace {
        INiTransformInterface* g_transforms{ nullptr };

        [[nodiscard]] TESObjectREFR* AsRaceMenuRef(RE::Actor* a_actor) {
            return reinterpret_cast<TESObjectREFR*>(a_actor);
        }

        constexpr bool kThirdPerson = false;

        [[nodiscard]] bool IsFemaleActor(RE::Actor* a_actor) {
            auto* const base = a_actor ? a_actor->GetActorBase() : nullptr;
            return base && base->IsFemale();
        }
    }  // namespace

    namespace {
        Status        g_status{ Status::kNotRequested };
        std::uint32_t g_refusedVersion{ 0 };
    }  // namespace

    void Request() {
        if (g_transforms) {
            return;
        }
        auto* messaging = SKSE::GetMessagingInterface();
        if (!messaging) {
            g_status = Status::kNoMessaging;
            spdlog::error("Shape: SKSE messaging unavailable; RaceMenu not acquired.");
            return;
        }

        InterfaceExchangeMessage exchange{};
        messaging->Dispatch(
            static_cast<std::uint32_t>(InterfaceExchangeMessage::kMessage_ExchangeInterface),
            &exchange, sizeof(exchange), "skee");
        if (!exchange.interfaceMap) {
            g_status = Status::kRaceMenuAbsent;
            spdlog::warn("Shape: RaceMenu interface exchange got no map; the Shape "
                         "page is unavailable this session.");
            return;
        }
        auto* candidate = static_cast<INiTransformInterface*>(
            exchange.interfaceMap->QueryInterface("NiTransform"));
        if (!candidate) {
            g_status = Status::kNoNiTransform;
            spdlog::warn("Shape: RaceMenu has no NiTransform interface.");
            return;
        }
        const auto version = candidate->GetVersion();
        if (version < INiTransformInterface::kCurrentPluginVersion) {
            g_status         = Status::kTooOld;
            g_refusedVersion = version;
            spdlog::error("Shape: RaceMenu NiTransform v{} is older than the v{} this "
                          "build was written against; no transform calls will be made.",
                          version,
                          static_cast<std::uint32_t>(
                              INiTransformInterface::kCurrentPluginVersion));
            return;
        }
        g_status     = Status::kReady;
        g_transforms = candidate;
        spdlog::info("Shape: RaceMenu NiTransform v{} acquired; owned key='{}'.", version,
                     ShapeOverlay::kOwnedKey);
    }

    bool Available() { return g_transforms != nullptr; }

    Status GetStatus() { return g_status; }

    std::uint32_t RefusedVersion() { return g_refusedVersion; }

    const char* UnavailableKey() {
        switch (g_status) {
            case Status::kReady:
                return "";
            case Status::kNotRequested:
            case Status::kNoMessaging:
            case Status::kRaceMenuAbsent:
                return "$MFR_Shape_NoRaceMenu";
            case Status::kNoNiTransform:
                return "$MFR_Shape_TransformsMissing";
            case Status::kTooOld:
                return "$MFR_Shape_TransformsOld";
        }
        return "$MFR_Shape_NoRaceMenu";
    }

    std::uint32_t Version() { return g_transforms ? g_transforms->GetVersion() : 0u; }

    ApplyResult Apply(RE::Actor*                                   a_actor,
                      const std::vector<ShapeOverlay::Adjustment>& a_plan) {
        ApplyResult result;
        if (!g_transforms || !a_actor) {
            return result;
        }
        result.available   = true;
        result.actorLoaded = a_actor->Is3DLoaded();
        for (const auto& adj : a_plan) {
            if (adj.remove) {
                ++result.bonesCleared;
            } else {
                ++result.bonesWritten;
            }
        }

        const auto handle = a_actor->GetHandle();
        auto*      task   = SKSE::GetTaskInterface();
        if (!task) {
            return result;
        }
        auto plan = a_plan;
        task->AddTask([handle, plan = std::move(plan)] {
            const auto ptr   = handle.get();
            auto*      actor = ptr ? ptr.get() : nullptr;
            if (!actor || !g_transforms) {
                return;
            }
            auto* const  refr     = AsRaceMenuRef(actor);
            const bool   isFemale = IsFemaleActor(actor);
            for (const auto& adj : plan) {
                if (adj.remove) {
                    g_transforms->RemoveNodeTransformScale(refr, kThirdPerson, isFemale,
                                                           adj.bone.c_str(),
                                                           ShapeOverlay::kOwnedKey);
                } else {
                    g_transforms->AddNodeTransformScale(refr, kThirdPerson, isFemale,
                                                        adj.bone.c_str(),
                                                        ShapeOverlay::kOwnedKey, adj.scale);
                }
            }
            g_transforms->UpdateNodeAllTransforms(refr);
        });
        result.refreshed = result.actorLoaded;
        return result;
    }

    ApplyResult ClearOwned(RE::Actor* a_actor) {
        std::vector<ShapeOverlay::Adjustment> plan;
        plan.reserve(ShapeOverlay::kSliderCount * 2);
        for (const auto& slider : ShapeOverlay::kSliders) {
            for (const char* bone : slider.bones) {
                if (!bone) {
                    continue;
                }
                ShapeOverlay::Adjustment adj;
                adj.bone   = bone;
                adj.remove = true;
                plan.push_back(std::move(adj));
            }
        }
        return Apply(a_actor, plan);
    }

    std::vector<ShapeOverlay::Reading> Read(RE::Actor* a_actor) {
        std::vector<ShapeOverlay::Reading> readings;
        if (!g_transforms || !a_actor) {
            return readings;
        }
        auto* const  refr     = AsRaceMenuRef(a_actor);
        const bool   isFemale = IsFemaleActor(a_actor);
        readings.reserve(ShapeOverlay::kSliderCount * 2);
        for (const auto& slider : ShapeOverlay::kSliders) {
            for (const char* bone : slider.bones) {
                if (!bone) {
                    continue;
                }
                ShapeOverlay::Reading r;
                r.bone = bone;
                r.present = g_transforms->HasNodeTransformScale(
                    refr, kThirdPerson, isFemale, bone, ShapeOverlay::kOwnedKey);
                if (r.present) {
                    r.scale = g_transforms->GetNodeTransformScale(
                        refr, kThirdPerson, isFemale, bone, ShapeOverlay::kOwnedKey);
                }
                readings.push_back(std::move(r));
            }
        }
        return readings;
    }
}  // namespace OS::NodeTransformApi
