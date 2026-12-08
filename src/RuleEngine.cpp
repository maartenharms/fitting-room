#include "RuleEngine.h"

#include <algorithm>
#include <vector>

namespace OS::Rules {
    namespace {
        Target NoRuleTarget() {
            Target t;
            t.ruleId = "";
            t.base   = Base{ BaseKind::kKeep, "" };
            return t;
        }

        struct PendingBypass {
            bool combat{};
            bool sneaking{};
            bool swimming{};
            bool mounted{};
            bool dialogue{};
            bool casting{};
        };

        bool WantsBypass(const Rule& a_rule, const PendingBypass& a_pending) {
            for (const auto& c : a_rule.conditions) {
                switch (c.kind) {
                    case ConditionKind::kCombat:
                        if (a_pending.combat && !c.negate) {
                            return true;
                        }
                        break;
                    case ConditionKind::kSneaking:
                        if (a_pending.sneaking) {
                            return true;
                        }
                        break;
                    case ConditionKind::kSwimming:
                        if (a_pending.swimming) {
                            return true;
                        }
                        break;
                    case ConditionKind::kMounted:
                        if (a_pending.mounted) {
                            return true;
                        }
                        break;
                    case ConditionKind::kDialogue:
                        if (a_pending.dialogue) {
                            return true;
                        }
                        break;
                    case ConditionKind::kCasting:
                        if (a_pending.casting) {
                            return true;
                        }
                        break;
                    default:
                        break;
                }
            }
            return false;
        }
    }

    Decision RuleEngine::Evaluate(const RuleSet& a_rules, const WorldSnapshot& a_snapshot) {
        const bool rising = a_snapshot.inCombat && hasPrevState_ && !prevInCombat_;
        if (rising) {
            bypassCombat_ = true;
        }
        if (!a_snapshot.inCombat) {
            bypassCombat_ = false;  // the fight ended; nothing to rush
        }
        if (hasPrevState_) {
            if (a_snapshot.sneaking != prevSneaking_) {
                bypassSneaking_ = true;
            }
            if (a_snapshot.swimming != prevSwimming_) {
                bypassSwimming_ = true;
            }
            if (a_snapshot.mounted != prevMounted_) {
                bypassMounted_ = true;
            }
            if (a_snapshot.inDialogue != prevInDialogue_) {
                bypassDialogue_ = true;
            }
            if (a_snapshot.casting != prevCasting_) {
                bypassCasting_ = true;
            }
        }
        prevInCombat_ = a_snapshot.inCombat;
        prevSneaking_ = a_snapshot.sneaking;
        prevSwimming_ = a_snapshot.swimming;
        prevMounted_  = a_snapshot.mounted;
        prevInDialogue_ = a_snapshot.inDialogue;
        prevCasting_    = a_snapshot.casting;
        hasPrevState_ = true;

        if (pinned_) {
            Decision d;
            d.outcome    = Outcome::kPaused;
            d.pinnedName = pinnedName_;
            return d;
        }

        std::vector<const Rule*> matching;
        for (const auto& r : a_rules) {
            if (!r.packName.empty()) {
                continue;
            }
            if (!r.enabled || r.invalid) {
                continue;
            }
            if (!AllMatch(r, a_snapshot)) {
                continue;
            }
            matching.push_back(&r);
        }
        std::ranges::stable_sort(
            matching, [](const Rule* a, const Rule* b) { return a->priority > b->priority; });

        Target target = NoRuleTarget();
        for (const auto* r : matching) {
            if (r->base.kind != BaseKind::kKeep) {
                target.ruleId = r->id;
                target.base   = r->base;
                break;  // highest-priority base wins; the rest contribute overlay only
            }
        }
        Decision d;
        for (auto it = matching.rbegin(); it != matching.rend(); ++it) {
            for (const auto& [bit, entry] : (*it)->overlay) {
                target.overlay[bit] = entry;
                d.overlaySource[bit] = (*it)->id;
            }
        }
        d.activeOverlay = target.overlay;
        const auto contributes = [](const Rule* a_r) {
            return a_r->base.kind != BaseKind::kKeep || !a_r->overlay.empty();
        };
        d.activeRuleIds.reserve(matching.size());
        for (const auto* r : matching) {
            if (!contributes(r)) {
                continue;
            }
            if (d.matchedRuleId.empty()) {
                d.matchedRuleId = r->id;  // highest-priority contributing match
            }
            d.activeRuleIds.push_back(r->id);
        }
        if (hasApplied_ && applied_ == target) {
            d.outcome = Outcome::kNoChange;
            return d;
        }
        if (!hasApplied_ && target.ruleId.empty() && target.overlay.empty()) {
            // Nothing applied and nothing to apply: the empty-rule-list case.
            d.outcome = Outcome::kNoChange;
            return d;
        }

        d.ruleId  = target.ruleId;
        d.base    = target.base;
        d.overlay = target.overlay;

        const PendingBypass pending{ bypassCombat_,  bypassSneaking_, bypassSwimming_,
                                     bypassMounted_, bypassDialogue_, bypassCasting_ };

        const Rule* leaving = nullptr;
        if (hasApplied_ && !applied_.ruleId.empty()) {
            for (const auto& r : a_rules) {
                if (r.id == applied_.ruleId) {
                    leaving = &r;
                    break;
                }
            }
        }
        bool bypass = bypassUserEdit_;
        if (!bypass) {
            for (const auto* r : matching) {
                if (WantsBypass(*r, pending)) {
                    bypass = true;
                    break;
                }
            }
        }
        if (!bypass && leaving != nullptr && WantsBypass(*leaving, pending)) {
            bypass = true;
        }

        const double minDwellSeconds = static_cast<double>(minDwell_);
        const double elapsed         = a_snapshot.nowSeconds - appliedAt_;
        const bool   inWindow        = hasApplied_ && elapsed < minDwellSeconds;

        if (inWindow && !bypass) {
            d.outcome        = Outcome::kSuppressed;
            d.dwellRemaining = static_cast<float>(minDwellSeconds - elapsed);
            return d;
        }
        d.outcome = Outcome::kApply;
        return d;
    }

    void RuleEngine::NoteApplied(const Decision& a_decision, double a_nowSeconds) {
        if (a_decision.outcome != Outcome::kApply || pinned_) {
            return;
        }
        applied_    = Target{ a_decision.ruleId, a_decision.base, a_decision.overlay };
        hasApplied_ = true;
        appliedAt_  = a_nowSeconds;
        bypassCombat_   = false;
        bypassSneaking_ = false;
        bypassSwimming_ = false;
        bypassMounted_  = false;
        bypassDialogue_ = false;
        bypassCasting_  = false;
        bypassUserEdit_ = false;
    }

    void RuleEngine::ForgetApplied() {
        applied_    = Target{};
        hasApplied_ = false;
        appliedAt_  = 0.0;
    }

    void RuleEngine::SetPinned(std::string a_outfitName) {
        pinned_     = true;
        pinnedName_ = std::move(a_outfitName);
        ForgetApplied();
    }

    void RuleEngine::ClearPin() {
        pinned_ = false;
        pinnedName_.clear();
    }

    void RuleEngine::RenamePin(std::string_view a_from, std::string_view a_to) {
        if (pinned_ && pinnedName_ == a_from) {
            pinnedName_ = std::string(a_to);
        }
    }

    void RuleEngine::ResetForLoad() {
        ForgetApplied();
        prevInCombat_   = false;
        prevSneaking_   = false;
        prevSwimming_   = false;
        prevMounted_    = false;
        prevInDialogue_ = false;
        prevCasting_    = false;
        hasPrevState_   = false;
        bypassCombat_   = false;
        bypassSneaking_ = false;
        bypassSwimming_ = false;
        bypassMounted_  = false;
        bypassDialogue_ = false;
        bypassCasting_  = false;
    }
}  // namespace OS::Rules
