#include "DyeCardQueue.h"

#include <algorithm>

namespace OS {
    namespace {
        // What one waiting entry stands for: itself, or everything a tail has
        // already swallowed.
        [[nodiscard]] std::size_t Weight(const DyeCard& a_card) {
            return a_card.kind == DyeCardKind::kMore ? a_card.more : 1;
        }
    }  // namespace

    void DyeCardQueue::Push(std::vector<DyeCard> a_cards, double) {
        if (a_cards.empty()) {
            return;
        }
        waiting_.insert(waiting_.end(),
                        std::make_move_iterator(a_cards.begin()),
                        std::make_move_iterator(a_cards.end()));

        if (timing_.burstCap == 0 || waiting_.size() <= timing_.burstCap) {
            return;
        }
        const std::size_t keep = timing_.burstCap - 1;
        std::size_t       more = 0;
        for (std::size_t i = keep; i < waiting_.size(); ++i) {
            more += Weight(waiting_[i]);
        }
        waiting_.resize(keep);

        DyeCard tail;
        tail.kind = DyeCardKind::kMore;
        tail.more = more;
        waiting_.push_back(std::move(tail));
    }

    void DyeCardQueue::Tick(double a_now) {
        const double life = LifeSec();
        wokeFromEmpty_    = false;

        std::erase_if(visible_, [&](const DyeCard& c) {
            return a_now < c.shownAt || (a_now - c.shownAt) >= life;
        });

        const bool wasEmpty = visible_.empty();

        while (!waiting_.empty() && visible_.size() < timing_.maxVisible) {
            if (everEntered_ && (a_now - lastEnteredAt_) < timing_.staggerSec) {
                break;
            }
            DyeCard card = std::move(waiting_.front());
            waiting_.erase(waiting_.begin());
            card.shownAt = a_now;
            visible_.push_back(std::move(card));
            lastEnteredAt_ = a_now;
            everEntered_   = true;
        }
        wokeFromEmpty_ = wasEmpty && !visible_.empty();
    }

    float DyeCardQueue::AlphaOf(const DyeCard& a_card, double a_now) const {
        const double age = a_now - a_card.shownAt;
        if (age < 0.0) {
            return 0.0f;
        }
        const double in = timing_.fadeInSec;
        if (in > 0.0 && age < in) {
            return static_cast<float>(age / in);
        }
        const double holdEnd = in + timing_.dwellSec;
        if (age <= holdEnd) {
            return 1.0f;
        }
        if (timing_.fadeSec <= 0.0) {
            return 0.0f;
        }
        const double out = age - holdEnd;
        if (out >= timing_.fadeSec) {
            return 0.0f;
        }
        return static_cast<float>(1.0 - out / timing_.fadeSec);
    }

    float DyeCardQueue::SlideOf(const DyeCard& a_card, double a_now) const {
        const double age = a_now - a_card.shownAt;
        if (age < 0.0) {
            return 1.0f;
        }
        const double in = timing_.entrySec;
        if (in <= 0.0 || age >= in) {
            return 0.0f;
        }
        const double t = 1.0 - age / in;
        return static_cast<float>(t * t);
    }

    void DyeCardQueue::Clear() {
        visible_.clear();
        waiting_.clear();
        lastEnteredAt_ = 0.0;
        everEntered_   = false;
        wokeFromEmpty_ = false;
    }
}  // namespace OS
