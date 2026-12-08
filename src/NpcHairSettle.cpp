#include "NpcHairSettle.h"

#include "FuckCompat.h"
#include "NpcHair.h"

namespace OS::NpcHairSettle {
    namespace {
        class SettleTicker final : public FUCK::IWindow {
        public:
            const char* Id() const override { return "NpcHairSettleTicker"; }
            const char* Title() const override { return "Fitting Room Hair Settle"; }

            // A data query, never user state, the card window's contract.
            // Lock-free: FUCK asks every frame for the life of the session.
            bool IsOpen() const override { return NpcHair::SettleChecksPending(); }
            void SetOpen(bool) override {}

            FUCK::WindowFlags GetFlags() const override {
                using F = FUCK::WindowFlags;
                return static_cast<F>(static_cast<unsigned>(F::kNoDecoration) |
                                      static_cast<unsigned>(F::kNoBackground) |
                                      static_cast<unsigned>(F::kNoMove) |
                                      static_cast<unsigned>(F::kNoResize) |
                                      static_cast<unsigned>(F::kPassInputToGame) |
                                      static_cast<unsigned>(F::kRenderDuringTM));
            }

            ImVec2 GetDefaultSize() const override { return ImVec2(1.0f, 1.0f); }
            ImVec2 GetDefaultPos() const override { return ImVec2(0.0f, 0.0f); }

            void Draw() override { NpcHair::TickSettleChecks(); }
        };

        SettleTicker g_window;
    }  // namespace

    void Register() {
        FUCK::RegisterWindow(&g_window);
        spdlog::info("NpcHairSettle: ticker registered, so a styled follower's "
                     "settle checks run with the editor shut.");
    }
}  // namespace OS::NpcHairSettle
