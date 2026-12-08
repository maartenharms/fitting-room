#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace OS {
    enum class DyeCardKind : std::uint8_t {
        kColour,  // one earned colour, drawn with its swatch
        kMore     // the overflow tail: "and N more"
    };

    // One entry on screen
    struct DyeCard {
        DyeCardKind kind{ DyeCardKind::kColour };

        std::string id;
        std::string name;
        std::string rarity;

        std::uint8_t r{ 0 };
        std::uint8_t g{ 0 };
        std::uint8_t b{ 0 };

        // The second stop, for a pearlescent or metallic colour
        bool         secondSet{ false };
        std::uint8_t r2{ 0 };
        std::uint8_t g2{ 0 };
        std::uint8_t b2{ 0 };

        // How many colours this tail stands for. Zero on a kColour card.
        std::size_t more{ 0 };

        // When this card reached a visible slot
        double shownAt{ 0.0 };
    };

    struct DyeCardTiming {
        // How many sit on screen together. Past about five the stack reaches
        // the compass and stops reading as a notification.
        std::size_t maxVisible{ 5 };
        // How long a card holds at full opacity once it has finished arriving.
        double dwellSec{ 6.0 };
        // The fade out at the end.
        double fadeSec{ 0.6 };
        // The fade in at the start.
        double fadeInSec{ 0.10 };
        // How long the card takes to slide in from past the screen edge
        double entrySec{ 0.40 };
        // The gap between two cards entering, so a batch reads as a stream
        // rather than as a wall appearing in one frame.
        double staggerSec{ 0.35 };
        // Past this many waiting, the rest collapse into one "and N more" tail
        std::size_t burstCap{ 6 };
    };

    class DyeCardQueue {
    public:
        void SetTiming(const DyeCardTiming& a_timing) { timing_ = a_timing; }
        [[nodiscard]] const DyeCardTiming& Timing() const { return timing_; }

        // Queue a batch of freshly earned colours
        void Push(std::vector<DyeCard> a_cards, double a_now);

        // Promote what is due and retire what has expired
        void Tick(double a_now);

        // Did the last Tick take the visible stack from empty to occupied
        [[nodiscard]] bool WokeFromEmpty() const { return wokeFromEmpty_; }

        [[nodiscard]] const std::vector<DyeCard>& Visible() const { return visible_; }
        [[nodiscard]] std::size_t Waiting() const { return waiting_.size(); }
        [[nodiscard]] bool Empty() const { return visible_.empty() && waiting_.empty(); }

        // 0 while arriving, 1 through the dwell, back to 0 through the fade.
        [[nodiscard]] float AlphaOf(const DyeCard& a_card, double a_now) const;

        [[nodiscard]] float SlideOf(const DyeCard& a_card, double a_now) const;

        // Everything goes, immediately. The load boundary, and the setting being
        // switched off mid-session.
        void Clear();

    private:
        [[nodiscard]] double LifeSec() const {
            return timing_.fadeInSec + timing_.dwellSec + timing_.fadeSec;
        }

        DyeCardTiming        timing_{};
        std::vector<DyeCard> visible_{};
        std::vector<DyeCard> waiting_{};
        double               lastEnteredAt_{ 0.0 };
        bool                 everEntered_{ false };
        bool                 wokeFromEmpty_{ false };
    };
}  // namespace OS
