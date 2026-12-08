#include "CameraFrame.h"

#include "Settings.h"

#include "FUCK/FUCK_Camera.h"

namespace OS::CameraFrame {
    namespace {
        class Client final : public FUCK::ICameraClient {
        public:
            // Another plugin ended it, so there's nothing left to drive
            void OnCameraTakenOver() override {
                held.store(false, std::memory_order_relaxed);
            }

            std::atomic<bool> held{ false };
        };

        Client g_client;

        // Main thread only, through Queue
        RE::ActorHandle g_subject{};
        std::string     g_partNode;
        bool            g_sideView = false;
        bool            g_appliedSideView = false;
        float           g_partSize = 0.0f;
        std::chrono::steady_clock::time_point g_lastTick{};
        std::chrono::steady_clock::time_point g_reframeAt{};  // none while it's the epoch

        // Long enough for the new pose to blend in, as the framing's measured from the pose as it stands
        constexpr auto kReframeDelay = std::chrono::milliseconds(600);

        std::string       g_appliedPart;  // what FLICK was last asked to frame
        float             g_appliedSize = 0.0f;  // and how closely, as the head's shots share a node
        std::atomic<bool> g_framingPart{ false };

        // A model swapped on a measured part reads a stale size for a few frames before its own, so the framing waits for it
        constexpr auto kModelSettleMin = std::chrono::milliseconds(50);
        constexpr auto kModelSettleMax = std::chrono::milliseconds(400);
        std::chrono::steady_clock::time_point g_modelHeldAt{};  // none while it's the epoch
        float                                 g_modelRadius = -1.0f;

        // How the player faced as the editor opened: the 3D, which a paused menu turns, and the heading, which a running one does
        std::optional<RE::NiMatrix3> g_startRotate;
        float                        g_startHeading = 0.0f;

        // After the handover, so FLICK eases the camera from the editor's view rather than from a reset one
        void TurnPlayerBack(RE::PlayerCharacter* a_player) {
            auto* const root = a_player->Get3D(false);
            if (!root || !g_startRotate) {
                return;
            }
            if (a_player->data.angle.z != g_startHeading) {
                a_player->data.angle.z = g_startHeading;
                a_player->Update3DPosition(true);
            }
            root->local.rotate = *g_startRotate;
            RE::NiUpdateData ctx;
            root->Update(ctx);
        }

        float MeasuredRadius() {
            const auto  subject = g_subject.get();
            auto* const root    = subject ? subject->Get3D(false) : nullptr;
            auto* const obj     = root && !g_appliedPart.empty() ? root->GetObjectByName(g_appliedPart) : nullptr;
            return obj ? obj->worldBound.radius : -1.0f;
        }

        void LetGoOfModel() {
            if (g_modelHeldAt != std::chrono::steady_clock::time_point{}) {
                g_modelHeldAt = {};
                FUCK::SetCameraFramingHeld(&g_client, false);
            }
        }

        void Queue(std::function<void()> a_task) {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask(std::move(a_task));
            }
        }

        void ApplyPart(bool a_force = false) {
            if (!g_client.held.load(std::memory_order_relaxed)) {
                return;
            }
            const bool        part = Settings::GetSingleton().cameraFramePart && !g_partNode.empty();
            const std::string want = part ? g_partNode : std::string{};
            g_framingPart.store(part, std::memory_order_relaxed);
            if (want == g_appliedPart && g_appliedSize == g_partSize && g_appliedSideView == g_sideView && !a_force) {
                return;
            }
            g_appliedSideView = g_sideView;
            g_appliedPart = want;
            g_appliedSize = g_partSize;
            FUCK::SetCameraPartFraming(&g_client, part ? want.c_str() : nullptr, g_partSize, part && g_sideView);
        }

        // a_turnBack: the player turned back to how the host menu showed them, as its camera eases back to its own start.
        // FLICK only does that itself when the host turned them (SPII's Turn Character), and FLICK's reset would cut the camera
        void End(bool a_turnBack = false) {
            if (g_client.held.exchange(false, std::memory_order_relaxed)) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (player && g_subject.get().get() != player) {
                    FUCK::SetCameraSubject(&g_client, player);
                }
                LetGoOfModel();
                FUCK::EndCameraSession(&g_client);
                if (a_turnBack && player) {
                    TurnPlayerBack(player);
                }
                spdlog::info("[camera] handed back.");
            }
            g_startRotate.reset();
            g_subject = {};
            g_appliedPart.clear();
            g_appliedSize = 0.0f;
            g_reframeAt   = {};
            g_framingPart.store(false, std::memory_order_relaxed);
        }

        void Start() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Get3D() || !FUCK::IsCameraSubject(player)) {
                spdlog::info("[camera] no camera to carry on, so it's left alone.");
                return;
            }
            using F = FUCK::CameraSessionFlags;
            FUCK::CameraSessionOptions options;
            options.client = &g_client;
            options.context = "Fitting Room";
            options.base = FUCK::CameraBase::kThirdPerson;
            options.subject = player;
            options.flags = F::kContinueView | F::kResumable | F::kNoKeyboard | F::kRunPhysics | F::kRunEffects | F::kFaceCamera |
                            F::kHoldHeadStill | F::kHideObstructions;
            options.startFramed = true;
            options.framingRect = { 0.35f, 0.05f, 0.95f };

            g_subject      = player->GetHandle();
            g_startRotate  = player->Get3D(false)->local.rotate;
            g_startHeading = player->data.angle.z;
            if (!FUCK::BeginCameraSession(options)) {
                g_subject = {};
                spdlog::warn("[camera] FLICK wouldn't carry on the camera.");
                return;
            }
            g_client.held.store(true, std::memory_order_relaxed);
            g_lastTick = std::chrono::steady_clock::now();
            ApplyPart();
        }
    }  // namespace

    void Begin(RE::ActorHandle a_subject) {
        Queue([a_subject] {
            End();
            Start();
            if (a_subject) {
                // The follower the editor opened on, as it would switch to
                const auto actor = a_subject.get();
                if (actor && actor->Get3D() && g_client.held.load(std::memory_order_relaxed)) {
                    g_subject = actor->GetHandle();
                    FUCK::SetCameraSubject(&g_client, actor.get());
                }
            }
        });
    }

    void SetSubject(RE::ActorHandle a_subject) {
        Queue([a_subject] {
            if (!g_client.held.load(std::memory_order_relaxed)) {
                return;
            }
            const auto shown = a_subject.get();
            RE::Actor* const actor = shown ? shown.get() : RE::PlayerCharacter::GetSingleton();
            if (!actor || !actor->Get3D() || g_subject.get().get() == actor) {
                return;
            }
            g_subject = actor->GetHandle();
            FUCK::SetCameraSubject(&g_client, actor);
            ApplyPart(!g_appliedPart.empty());
        });
    }

    void SetPart(const std::string& a_node, float a_size, bool a_sideView) {
        Queue([a_node, a_size, a_sideView] {
            if (g_partNode == a_node && g_partSize == a_size && g_sideView == a_sideView) {
                return;
            }
            g_partNode = a_node;
            g_partSize = a_size;
            g_sideView = a_sideView;
            ApplyPart();
        });
    }

    bool FramingPart() { return g_framingPart.load(std::memory_order_relaxed); }

    void HoldForModelSwap() {
        Queue([] {
            if (!g_client.held.load(std::memory_order_relaxed) || g_appliedPart.empty() || g_appliedSize > 0.0f) {
                return;
            }
            if (g_modelHeldAt == std::chrono::steady_clock::time_point{}) {
                FUCK::SetCameraFramingHeld(&g_client, true);
            }
            g_modelHeldAt = std::chrono::steady_clock::now();
            g_modelRadius = MeasuredRadius();
        });
    }

    void ReframeSoon() {
        if (g_client.held.load(std::memory_order_relaxed)) {
            g_reframeAt = std::chrono::steady_clock::now() + kReframeDelay;
        }
    }

    void Tick() {
        if (!g_client.held.load(std::memory_order_relaxed)) {
            return;
        }
        Queue([] {
            const auto now = std::chrono::steady_clock::now();
            const float dt = std::chrono::duration<float>(now - g_lastTick).count();
            g_lastTick = now;
            if (g_reframeAt != std::chrono::steady_clock::time_point{} && now >= g_reframeAt) {
                g_reframeAt = {};
                ApplyPart(true);  // the same part or none, which frames afresh, eased
            }
            if (g_modelHeldAt != std::chrono::steady_clock::time_point{}) {
                const float radius = MeasuredRadius();
                const auto  held   = now - g_modelHeldAt;
                if (held < kModelSettleMin) {
                    g_modelRadius = radius;
                } else if (std::abs(radius - g_modelRadius) > 0.5f || held >= kModelSettleMax) {
                    spdlog::debug("[camera] the swapped model settled at radius {:.1f} after {} ms", radius,
                                 std::chrono::duration_cast<std::chrono::milliseconds>(held).count());
                    LetGoOfModel();
                }
            }
            FUCK::UpdateCamera(&g_client, std::clamp(dt, 0.0f, 0.1f));
        });
    }

    void Release(bool a_turnBack) {
        Queue([a_turnBack] {
            End(a_turnBack);
            g_partNode.clear();
            g_partSize = 0.0f;
            g_sideView = false;
        });
    }

    bool Held() { return g_client.held.load(std::memory_order_relaxed); }
}  // namespace OS::CameraFrame
