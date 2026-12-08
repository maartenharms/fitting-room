#pragma once

#include <cstdint>

namespace OS::RequipFlourish {
    // The outgoing garment burns away
    inline constexpr double kBurnSeconds = 0.18;

    // The incoming garment resolves out of the light
    inline constexpr double kCondenseSeconds = 0.30;

    inline constexpr float kPeakEmissiveMult = 14.0f;

    // How many frames Wait may sit there before the whole thing is abandoned
    inline constexpr std::uint32_t kWaitFrameBudget = 30;

    namespace detail {
        [[nodiscard]] inline constexpr double Unit(double a_elapsed, double a_span) {
            if (a_span <= 0.0 || a_elapsed >= a_span) {
                return 1.0;
            }
            return a_elapsed <= 0.0 ? 0.0 : a_elapsed / a_span;
        }
    }

    // How far the outgoing garment has travelled towards the peak
    [[nodiscard]] inline constexpr float BurnMix(double a_elapsed) {
        const double u = detail::Unit(a_elapsed, kBurnSeconds);
        const double f = 1.0 - (1.0 - u) * (1.0 - u);
        return static_cast<float>(f);
    }

    [[nodiscard]] inline constexpr float BurnAlpha(double a_elapsed) {
        const double u = detail::Unit(a_elapsed, kBurnSeconds);
        if (u >= 1.0) {
            return 0.0f;
        }
        return static_cast<float>(1.0 - u * u * u);
    }

    [[nodiscard]] inline constexpr float CondenseMix(double a_elapsed) {
        const double u = detail::Unit(a_elapsed, kCondenseSeconds);
        if (u >= 1.0) {
            return 0.0f;
        }
        const double f = (1.0 - u) * (1.0 - u);
        return static_cast<float>(f);
    }

    enum class Phase : std::uint8_t {
        kIdle,      // nothing armed
        kBurn,      // the outgoing garments are going
        kWait,      // the refresh has been posted and the rebuild has not landed
        kCondense,  // the incoming garments are resolving
    };

    // The handoff out of kWait is an observation, not A DEADLINE, and that is the single most important line in this
    // file
    [[nodiscard]] inline constexpr Phase NextPhase(Phase a_phase, bool a_geometryReady,
                                                   double a_elapsed) {
        switch (a_phase) {
            case Phase::kIdle:
                return Phase::kIdle;
            case Phase::kBurn:
                return a_elapsed >= kBurnSeconds ? Phase::kWait : Phase::kBurn;
            case Phase::kWait:
                return a_geometryReady ? Phase::kCondense : Phase::kWait;
            case Phase::kCondense:
                return Phase::kCondense;
        }
        return Phase::kIdle;  // unreachable; idle, because that is the safe answer
    }

    enum class Teardown : std::uint8_t {
        kNotArmed,      // nothing is up, nothing to do
        kHold,          // running, and it keeps running
        kSessionEnded,  // kPreLoadGame, or the setting went off under it
        kActorGone,     // unloaded, cell change, death
        kSuperseded,    // a second swap arrived mid-flourish
        kWaitExpired,   // the rebuild never landed; take the pop
        kFinished,      // Condense ran out, the ordinary ending
    };

    [[nodiscard]] inline constexpr Teardown Classify(Phase a_phase, bool a_actorAlive,
                                                     bool a_sessionLive, bool a_superseded,
                                                     double a_elapsed,
                                                     std::uint32_t a_waitFrames) {
        if (a_phase == Phase::kIdle) {
            return Teardown::kNotArmed;
        }
        if (!a_sessionLive) {
            return Teardown::kSessionEnded;
        }
        if (!a_actorAlive) {
            return Teardown::kActorGone;
        }
        if (a_superseded) {
            return Teardown::kSuperseded;
        }
        if (a_phase == Phase::kWait && a_waitFrames >= kWaitFrameBudget) {
            return Teardown::kWaitExpired;
        }
        if (a_phase == Phase::kCondense && a_elapsed >= kCondenseSeconds) {
            return Teardown::kFinished;
        }
        return Teardown::kHold;
    }

    // A switch with no default, on purpose. /we4062 is on, so a new Teardown enumerator fails the build here rather
    // than falling through to "keep going"
    [[nodiscard]] inline constexpr bool EndsIt(Teardown a_t) {
        switch (a_t) {
            case Teardown::kNotArmed:
            case Teardown::kHold:
                return false;
            case Teardown::kSessionEnded:
            case Teardown::kActorGone:
            case Teardown::kSuperseded:
            case Teardown::kWaitExpired:
            case Teardown::kFinished:
                return true;
        }
        return true;  // unreachable; ends it, because that is the safe answer
    }
}  // namespace OS::RequipFlourish
