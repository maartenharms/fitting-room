#include "OverlayApi.h"

#include "MakeupApi.h"  // ArmDelayedFaceRebake: a layer write provokes the re-bind

#include "OverlayBake.h"
#include "OverlayBaseline.h"  // every write is recorded so a load can put it back
#include "OverlayReconcile.h"  // NoteFaceInstall, the repair's trigger

#include <chrono>
#include <cstdint>
#include <cstring>  // strncmp, the Face node test in the callback
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../extern/RaceMenu/IPluginInterface.h"

namespace OS::OverlayApi {
    namespace {
        IOverlayInterface*  g_overlay{ nullptr };
        IOverrideInterface* g_override{ nullptr };
        Status              g_status{ Status::kNotRequested };

        std::vector<OverlayPlan::Layer> g_layers;

        [[nodiscard]] TESObjectREFR* AsRaceMenuRef(RE::Actor* a_actor) {
            return reinterpret_cast<TESObjectREFR*>(a_actor);
        }

        void OnOverlayInstalled(TESObjectREFR* a_ref, NiAVObject* a_node) {
            auto* const ref  = reinterpret_cast<RE::TESObjectREFR*>(a_ref);
            auto* const node = reinterpret_cast<RE::NiAVObject*>(a_node);
            if (ref && node && ref == RE::PlayerCharacter::GetSingleton()) {
                const char* name = node->name.c_str();
                if (name && std::strncmp(name, "Face [", 6) == 0) {
                    OverlayReconcile::NoteFaceInstall();
                }
            }
        }

        [[nodiscard]] bool IsFemaleActor(RE::Actor* a_actor) {
            auto* const base = a_actor ? a_actor->GetActorBase() : nullptr;
            return base && base->IsFemale();
        }

        [[nodiscard]] IOverlayInterface::OverlayLocation ToSkee(
            OverlayPlan::Location a_location) {
            switch (a_location) {
                case OverlayPlan::Location::kFace:
                    return IOverlayInterface::OverlayLocation::Face;
                case OverlayPlan::Location::kBody:
                    return IOverlayInterface::OverlayLocation::Body;
                case OverlayPlan::Location::kHands:
                    return IOverlayInterface::OverlayLocation::Hand;
                case OverlayPlan::Location::kFeet:
                    return IOverlayInterface::OverlayLocation::Feet;
            }
            return IOverlayInterface::OverlayLocation::Body;
        }

        class SetString final : public IOverrideInterface::SetVariant {
        public:
            explicit SetString(std::string a_value) : m_value(std::move(a_value)) {}
            Type        GetType() override { return Type::String; }
            const char* String() override { return m_value.c_str(); }

        private:
            std::string m_value;
        };

        class SetInt final : public IOverrideInterface::SetVariant {
        public:
            explicit SetInt(skee_i32 a_value) : m_value(a_value) {}
            Type     GetType() override { return Type::Int; }
            skee_i32 Int() override { return m_value; }

        private:
            skee_i32 m_value;
        };

        class SetFloat final : public IOverrideInterface::SetVariant {
        public:
            explicit SetFloat(float a_value) : m_value(a_value) {}
            Type  GetType() override { return Type::Float; }
            float Float() override { return m_value; }

        private:
            float m_value;
        };

        class Reader final : public IOverrideInterface::GetVariant {
        public:
            void Int(const skee_i32 a_i) override {
                gotInt = true;
                i      = a_i;
            }
            void Float(const float a_f) override {
                gotFloat = true;
                f        = a_f;
            }
            void String(const char* a_str) override {
                gotString = true;
                if (a_str) {
                    s = a_str;
                }
            }
            void Bool(const bool a_b) override {
                gotBool = true;
                b       = a_b;
            }
            void TextureSet(const BGSTextureSet*) override { gotTextureSet = true; }

            bool        gotInt{ false };
            bool        gotFloat{ false };
            bool        gotString{ false };
            bool        gotBool{ false };
            bool        gotTextureSet{ false };
            skee_i32    i{ 0 };
            float       f{ 0.0f };
            bool        b{ false };
            std::string s;
        };

        void PutString(TESObjectREFR* a_refr, bool a_female, const char* a_node,
                       std::uint16_t a_key, std::uint8_t a_slot, const std::string& a_value) {
            SetString value{ a_value };
            g_override->AddNodeOverride(a_refr, a_female, a_node, a_key,
                                        OverlayPlan::IndexFor(a_key, a_slot), value);
        }

        void Drop(TESObjectREFR* a_refr, bool a_female, const char* a_node,
                  std::uint16_t a_key, std::uint8_t a_slot) {
            g_override->RemoveNodeOverride(a_refr, a_female, a_node, a_key,
                                           OverlayPlan::IndexFor(a_key, a_slot));
        }

        [[nodiscard]] bool Fetch(TESObjectREFR* a_refr, bool a_female, const char* a_node,
                                 std::uint16_t a_key, std::uint8_t a_slot, Reader& a_out) {
            return g_override->GetNodeOverride(a_refr, a_female, a_node, a_key,
                                               OverlayPlan::IndexFor(a_key, a_slot), a_out);
        }

        void BuildLayerList() {
            OverlayPlan::Formats formats;
            OverlayPlan::Counts  counts{};
            for (const auto& info : OverlayPlan::kLocations) {
                const auto slot     = OverlayPlan::Slot(info.location);
                const auto skeeLoc  = ToSkee(info.location);
                counts[slot]        = g_overlay->GetOverlayCount(
                    IOverlayInterface::OverlayType::Normal, skeeLoc);
                const char* format = g_overlay->GetOverlayFormat(
                    IOverlayInterface::OverlayType::Normal, skeeLoc);
                formats[slot] = format ? format : "";
            }
            g_layers = OverlayPlan::BuildLayers(formats, counts);

            spdlog::info("Overlays: {} layers (face {}, body {}, hands {}, feet {}).",
                         g_layers.size(),
                         counts[OverlayPlan::Slot(OverlayPlan::Location::kFace)],
                         counts[OverlayPlan::Slot(OverlayPlan::Location::kBody)],
                         counts[OverlayPlan::Slot(OverlayPlan::Location::kHands)],
                         counts[OverlayPlan::Slot(OverlayPlan::Location::kFeet)]);
        }
    }  // namespace

    void Request() {
        if (g_overlay && g_override) {
            return;
        }
        auto* messaging = SKSE::GetMessagingInterface();
        if (!messaging) {
            g_status = Status::kNoMessaging;
            spdlog::error("Overlays: SKSE messaging unavailable; RaceMenu not acquired.");
            return;
        }

        InterfaceExchangeMessage exchange{};
        messaging->Dispatch(
            static_cast<std::uint32_t>(InterfaceExchangeMessage::kMessage_ExchangeInterface),
            &exchange, sizeof(exchange), "skee");
        if (!exchange.interfaceMap) {
            g_status = Status::kRaceMenuAbsent;
            spdlog::warn("Overlays: RaceMenu interface exchange got no map; the Overlays "
                         "page is unavailable this session.");
            return;
        }

        auto* overlay = static_cast<IOverlayInterface*>(
            exchange.interfaceMap->QueryInterface("Overlay"));
        if (!overlay) {
            g_status = Status::kNoOverlay;
            spdlog::warn("Overlays: RaceMenu has no Overlay interface.");
            return;
        }
        auto* overrides = static_cast<IOverrideInterface*>(
            exchange.interfaceMap->QueryInterface("Override"));
        if (!overrides) {
            g_status = Status::kNoOverride;
            spdlog::warn("Overlays: RaceMenu has no Override interface; the slots exist "
                         "and nothing could be painted into them.");
            return;
        }

        const auto overlayVersion  = overlay->GetVersion();
        const auto overrideVersion = overrides->GetVersion();
        if (overlayVersion < IOverlayInterface::kCurrentPluginVersion ||
            overrideVersion < IOverrideInterface::kCurrentPluginVersion) {
            g_status = Status::kTooOld;
            spdlog::error(
                "Overlays: RaceMenu Overlay v{} / Override v{} is older than v{} / v{}, so overlays are off. Another "
                "mod probably ships an older skee64.dll",
                          overlayVersion, overrideVersion,
                          static_cast<std::uint32_t>(IOverlayInterface::kCurrentPluginVersion),
                          static_cast<std::uint32_t>(
                              IOverrideInterface::kCurrentPluginVersion));
            return;
        }

        g_overlay  = overlay;
        g_override = overrides;
        BuildLayerList();

        if (g_layers.empty()) {
            g_status = Status::kOverlaysDisabled;
            spdlog::warn("Overlays: RaceMenu reports no overlay slots at all; overlays are "
                         "switched off in skee64.ini.");
            return;
        }

        g_status = Status::kReady;
        spdlog::info("Overlays: RaceMenu Overlay v{} and Override v{} acquired.",
                     overlayVersion, overrideVersion);
    }

    void RegisterInstallCallback() {
        if (!Available()) {
            return;
        }
        const bool registered =
            g_overlay->RegisterInstallCallback("FittingRoom", &OnOverlayInstalled);
        spdlog::debug("Overlays: RegisterInstallCallback(\"FittingRoom\") returned {}",
                     registered);
    }

    Status GetStatus() { return g_status; }

    bool Available() { return g_status == Status::kReady; }

    std::uint32_t OverlayVersion() { return g_overlay ? g_overlay->GetVersion() : 0u; }

    std::uint32_t OverrideVersion() { return g_override ? g_override->GetVersion() : 0u; }

    const std::vector<OverlayPlan::Layer>& Layers() { return g_layers; }

    bool HasOverlays(RE::Actor* a_actor) {
        if (!Available() || !a_actor) {
            return false;
        }
        return g_overlay->HasOverlays(AsRaceMenuRef(a_actor));
    }

    void Install(RE::Actor* a_actor) {
        if (!Available() || !a_actor) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        auto*      task   = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        task->AddTask([handle] {
            const auto ptr   = handle.get();
            auto*      actor = ptr ? ptr.get() : nullptr;
            if (!actor || !g_overlay) {
                return;
            }
            auto* const refr = AsRaceMenuRef(actor);
            if (g_overlay->HasOverlays(refr)) {
                return;
            }
            g_overlay->AddOverlays(refr, true);
            spdlog::info("Overlays: installed slots on '{}'.",
                         actor->GetName() ? actor->GetName() : "(unnamed)");
        });
    }

    OverlayPlan::LayerState Read(RE::Actor* a_actor, const std::string& a_node) {
        OverlayPlan::LayerState state;
        if (!Available() || !a_actor || a_node.empty()) {
            return state;
        }
        auto* const refr   = AsRaceMenuRef(a_actor);
        const bool  female = IsFemaleActor(a_actor);

        Reader diffuse;
        if (Fetch(refr, female, a_node.c_str(), OverlayPlan::kKeyTexture,
                  OverlayPlan::kSlotDiffuse, diffuse) &&
            diffuse.gotString) {
            state.hasTexture = true;
            state.texture    = diffuse.s;
            if (OverlayTransform::IsBakedPath(state.texture)) {
                const auto decoded = OverlayBake::ReadSidecar(state.texture);
                if (decoded.ok) {
                    state.transform = decoded.transform;
                    state.texture   = decoded.source;
                } else {
                    static std::unordered_set<std::string> s_said;
                    if (s_said.insert(state.texture).second) {
                        spdlog::warn(
                            "Overlays: '{}' on '{}' is a baked overlay with no sidecar, so it's shown as it is",
                                     state.texture, a_node);
                    }
                }
            }
        }
        Reader normal;
        if (Fetch(refr, female, a_node.c_str(), OverlayPlan::kKeyTexture,
                  OverlayPlan::kSlotNormal, normal) &&
            normal.gotString) {
            state.hasNormal = true;
            state.normal    = normal.s;
        }
        Reader tint;
        if (Fetch(refr, female, a_node.c_str(), OverlayPlan::kKeyTint,
                  OverlayPlan::kSlotDiffuse, tint) &&
            tint.gotInt) {
            state.hasTint = true;
            state.tint    = OverlayPlan::UnpackTint(static_cast<std::uint32_t>(tint.i));
        }
        Reader alpha;
        if (Fetch(refr, female, a_node.c_str(), OverlayPlan::kKeyAlpha,
                  OverlayPlan::kSlotDiffuse, alpha) &&
            alpha.gotFloat) {
            state.hasAlpha = true;
            state.alpha    = OverlayPlan::ClampAlpha(alpha.f);
        }
        Reader emissive;
        if (Fetch(refr, female, a_node.c_str(), OverlayPlan::kKeyEmissiveColour,
                  OverlayPlan::kSlotDiffuse, emissive) &&
            emissive.gotInt) {
            state.glow = OverlayPlan::UnpackTint(static_cast<std::uint32_t>(emissive.i));
        }
        Reader gloss;
        if (Fetch(refr, female, a_node.c_str(), OverlayPlan::kKeyGloss,
                  OverlayPlan::kSlotDiffuse, gloss) &&
            gloss.gotFloat) {
            state.hasFinish = true;
            state.gloss     = OverlayPlan::ClampGloss(gloss.f);
        }
        Reader specular;
        if (Fetch(refr, female, a_node.c_str(), OverlayPlan::kKeySpecular,
                  OverlayPlan::kSlotDiffuse, specular) &&
            specular.gotFloat) {
            state.hasFinish = true;
            state.specular  = OverlayPlan::ClampSpecular(specular.f);
        }
        return state;
    }

    namespace {
        // The write proper: every key of one layer, then one push. a_diffuse is
        // what key 9 gets, the source or the bake of it, decided by the caller.
        void WriteNow(RE::ActorHandle a_handle, const std::string& a_node,
                      const OverlayPlan::LayerState& a_state, const std::string& a_diffuse) {
            auto* task = SKSE::GetTaskInterface();
            if (!task) {
                return;
            }
            task->AddTask([handle = a_handle, node = a_node, state = a_state,
                           diffuse = a_diffuse] {
                const auto ptr   = handle.get();
                auto*      actor = ptr ? ptr.get() : nullptr;
                if (!actor || !g_override) {
                    return;
                }
                auto* const refr   = AsRaceMenuRef(actor);
                const bool  female = IsFemaleActor(actor);

                PutString(refr, female, node.c_str(), OverlayPlan::kKeyTexture,
                          OverlayPlan::kSlotDiffuse, diffuse);

                if (state.hasNormal && !state.normal.empty()) {
                    PutString(refr, female, node.c_str(), OverlayPlan::kKeyTexture,
                              OverlayPlan::kSlotNormal, state.normal);
                } else {
                    Drop(refr, female, node.c_str(), OverlayPlan::kKeyTexture,
                         OverlayPlan::kSlotNormal);
                }

                const auto packedTint = OverlayPlan::PackTint(
                    state.tint.r, state.tint.g, state.tint.b,
                    OverlayPlan::AlphaByte(OverlayPlan::ClampAlpha(state.alpha)));
                SetInt tint{ static_cast<skee_i32>(packedTint) };
                g_override->AddNodeOverride(
                    refr, female, node.c_str(), OverlayPlan::kKeyTint,
                    OverlayPlan::IndexFor(OverlayPlan::kKeyTint, 0), tint);

                SetFloat alpha{ OverlayPlan::ClampAlpha(state.alpha) };
                g_override->AddNodeOverride(
                    refr, female, node.c_str(), OverlayPlan::kKeyAlpha,
                    OverlayPlan::IndexFor(OverlayPlan::kKeyAlpha, 0), alpha);

                const auto glowAlpha  = OverlayPlan::GlowAlphaByte(state.glowStrength);
                const auto packedGlow = OverlayPlan::PackTint(state.glow.r, state.glow.g,
                                                              state.glow.b, glowAlpha);
                SetInt     emissive{ static_cast<skee_i32>(packedGlow) };
                g_override->AddNodeOverride(
                    refr, female, node.c_str(), OverlayPlan::kKeyEmissiveColour,
                    OverlayPlan::IndexFor(OverlayPlan::kKeyEmissiveColour, 0), emissive);

                SetFloat multiple{ OverlayPlan::ClampGlow(state.glowStrength) };
                g_override->AddNodeOverride(
                    refr, female, node.c_str(), OverlayPlan::kKeyEmissiveMultiple,
                    OverlayPlan::IndexFor(OverlayPlan::kKeyEmissiveMultiple, 0), multiple);

                {
                    struct Last {
                        bool  has{ false };
                        float gloss{ 0.0f };
                        float specular{ 0.0f };
                        bool  seen{ false };
                    };
                    static std::unordered_map<std::string, Last> s_lastFinish;
                    auto&      last = s_lastFinish[node];
                    const Last now{ state.hasFinish, OverlayPlan::ClampGloss(state.gloss),
                                    OverlayPlan::ClampSpecular(state.specular), true };
                    if (!last.seen || last.has != now.has || last.gloss != now.gloss ||
                        last.specular != now.specular) {
                        if (now.has) {
                            spdlog::info("Overlays: finish on '{}' -> gloss {:.1f}, specular "
                                         "{:.2f} (skee keys 2 and 3).",
                                         node, now.gloss, now.specular);
                        } else if (last.seen) {
                            spdlog::info("Overlays: finish on '{}' removed, so the layer takes "
                                         "the skin's own again.",
                                         node);
                        }
                        last = now;
                    }
                }

                if (state.hasFinish) {
                    SetFloat gloss{ OverlayPlan::ClampGloss(state.gloss) };
                    g_override->AddNodeOverride(
                        refr, female, node.c_str(), OverlayPlan::kKeyGloss,
                        OverlayPlan::IndexFor(OverlayPlan::kKeyGloss, 0), gloss);

                    SetFloat specular{ OverlayPlan::ClampSpecular(state.specular) };
                    g_override->AddNodeOverride(
                        refr, female, node.c_str(), OverlayPlan::kKeySpecular,
                        OverlayPlan::IndexFor(OverlayPlan::kKeySpecular, 0), specular);
                } else {
                    Drop(refr, female, node.c_str(), OverlayPlan::kKeyGloss,
                         OverlayPlan::kSlotDiffuse);
                    Drop(refr, female, node.c_str(), OverlayPlan::kKeySpecular,
                         OverlayPlan::kSlotDiffuse);
                }

                g_override->SetNodeProperties(refr, false);
                MakeupApi::ArmDelayedFaceRebake();
            });
        }
    }  // namespace

    void Write(RE::Actor* a_actor, const std::string& a_node,
               const OverlayPlan::LayerState& a_state) {
        if (!Available() || !a_actor || a_node.empty()) {
            return;
        }
        if (!OverlayBaseline::OccupiedLoose(a_state)) {
            Clear(a_actor, a_node);
            return;
        }
        OverlayBaseline::Note(a_actor, a_node, a_state);
        const auto handle = a_actor->GetHandle();

        if (a_state.hasTexture && !a_state.texture.empty() &&
            !OverlayTransform::IsIdentity(a_state.transform)) {
            const auto wire = OverlayPlan::WirePath(a_state);
            OverlayBake::Ensure(a_state.texture, a_state.transform,
                                [handle, node = a_node, state = a_state, wire](bool a_ok) {
                                    if (a_ok) {
                                        WriteNow(handle, node, state, wire);
                                        OverlayBake::ProbeLater(handle, node, wire);
                                    } else {
                                        spdlog::warn("Overlays: the bake for '{}' on '{}' could "
                                                     "not be made, so the layer shows the art "
                                                     "as authored.",
                                                     state.texture, node);
                                        WriteNow(handle, node, state, state.texture);
                                    }
                                });
            return;
        }
        WriteNow(handle, a_node, a_state, OverlayPlan::WirePath(a_state));
    }

    void Clear(RE::Actor* a_actor, const std::string& a_node) {
        if (!Available() || !a_actor || a_node.empty()) {
            return;
        }
        OverlayBaseline::Forget(a_actor, a_node);
        const auto handle = a_actor->GetHandle();
        auto*      task   = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        task->AddTask([handle, node = a_node] {
            const auto ptr   = handle.get();
            auto*      actor = ptr ? ptr.get() : nullptr;
            if (!actor || !g_override) {
                return;
            }
            auto* const refr   = AsRaceMenuRef(actor);
            const bool  female = IsFemaleActor(actor);

            Drop(refr, female, node.c_str(), OverlayPlan::kKeyTint, 0);
            Drop(refr, female, node.c_str(), OverlayPlan::kKeyAlpha, 0);
            Drop(refr, female, node.c_str(), OverlayPlan::kKeyEmissiveColour, 0);
            Drop(refr, female, node.c_str(), OverlayPlan::kKeyEmissiveMultiple, 0);
            Drop(refr, female, node.c_str(), OverlayPlan::kKeyTexture,
                 OverlayPlan::kSlotNormal);

            PutString(refr, female, node.c_str(), OverlayPlan::kKeyTexture,
                      OverlayPlan::kSlotDiffuse,
                      std::string{ OverlayPlan::kDefaultTexture });

            g_override->SetNodeProperties(refr, false);

            if (auto* const later = SKSE::GetTaskInterface()) {
                later->AddTask([handle, node] {
                    const auto again = handle.get();
                    auto*      who   = again ? again.get() : nullptr;
                    if (!who || !g_override) {
                        return;
                    }
                    Drop(AsRaceMenuRef(who), IsFemaleActor(who), node.c_str(),
                         OverlayPlan::kKeyTexture, OverlayPlan::kSlotDiffuse);
                });
            }
        });
    }

    namespace {
        constexpr auto kNodePushDelay = std::chrono::milliseconds(250);

        RE::ActorHandle                       g_pushActor{};
        std::chrono::steady_clock::time_point g_pushDueAt{};
        bool                                  g_pushArmed{ false };

        std::chrono::steady_clock::time_point g_pushQuietUntil{};
    }

    void StandDownNodePush(int a_milliseconds) {
        g_pushArmed      = false;
        g_pushQuietUntil = std::chrono::steady_clock::now() +
                           std::chrono::milliseconds(a_milliseconds);
        spdlog::info("Overlays: the layer push stands down for {} ms, because these layers "
                     "were just chosen rather than remembered.",
                     a_milliseconds);
    }

    void ArmNodePropertyPush(RE::Actor* a_actor) {
        if (!Available() || !a_actor) {
            return;
        }
        // The quiet period outranks every arming edge, because the thing it
        // protects is a decision and the thing it refuses is a memory.
        if (std::chrono::steady_clock::now() < g_pushQuietUntil) {
            return;
        }
        g_pushActor = a_actor->GetHandle();
        g_pushDueAt = std::chrono::steady_clock::now() + kNodePushDelay;
        g_pushArmed = true;
    }

    void RunNodePropertyPush() {
        if (!g_pushArmed || std::chrono::steady_clock::now() < g_pushDueAt) {
            return;
        }
        // Belt as well as braces: a push armed a frame before the stand-down
        // must not get in afterwards.
        if (std::chrono::steady_clock::now() < g_pushQuietUntil) {
            g_pushArmed = false;
            return;
        }
        g_pushArmed       = false;
        const auto  ptr   = g_pushActor.get();
        auto* const actor = ptr ? ptr.get() : nullptr;
        if (!actor) {
            return;
        }
        spdlog::debug("Overlays: the skin was repainted, so the character's "
                      "stored layer appearance is pushed back onto it.");
        PushNodeProperties(actor);
    }

    void PushNodeProperties(RE::Actor* a_actor) {
        if (!Available() || !a_actor) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        auto*      task   = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        task->AddTask([handle] {
            const auto ptr   = handle.get();
            auto*      actor = ptr ? ptr.get() : nullptr;
            if (!actor || !g_override) {
                return;
            }
            g_override->SetNodeProperties(AsRaceMenuRef(actor), false);
        });
    }
}  // namespace OS::OverlayApi
