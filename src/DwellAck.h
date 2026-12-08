#pragma once

#include "DyePreview.h"  // Decide: the dwell transition, pure and already tested

namespace OS {
    // How long a mark-bearing thing sits under the pointer before its mark counts as read
    inline constexpr double kAckDwellSeconds = 0.0;

    // The dwell as state
    template <class Id>
    class DwellAck {
    public:
        // True on exactly one frame per hover: the frame the dwell completes
        [[nodiscard]] bool Rested(bool a_hasCandidate, const Id& a_candidate, double a_now,
                                  double a_delay = kAckDwellSeconds) {
            const bool sameArmed   = m_armed && a_candidate == m_id;
            const bool samePending = m_pendingSet && a_candidate == m_pending;
            switch (DyePreview::Decide(a_hasCandidate, sameArmed, samePending, a_now, m_since,
                                       a_delay)) {
                case DyePreview::Hover::kClear:
                    Forget();
                    return false;
                case DyePreview::Hover::kKeep:
                    return false;
                case DyePreview::Hover::kRepend:
                    m_pending    = a_candidate;
                    m_pendingSet = true;
                    m_since      = a_now;
                    return false;
                case DyePreview::Hover::kArm:
                    m_armed = true;
                    m_id    = a_candidate;
                    return true;
            }
            return false;
        }

        // Drop the dwell: the pane went away, or whoever is being dressed did.
        void Forget() {
            m_armed      = false;
            m_pendingSet = false;
            m_id         = Id{};
            m_pending    = Id{};
            m_since      = 0.0;
        }

    private:
        Id     m_id{};       // banked for this rest: never fires twice
        Id     m_pending{};  // dwelling, not yet long enough
        double m_since{ 0.0 };
        bool   m_armed{ false };
        bool   m_pendingSet{ false };
    };
}  // namespace OS
