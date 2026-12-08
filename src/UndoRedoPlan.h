#pragma once

namespace OS::UndoRedoPlan {
    enum class Action {
        kNone,
        kUndo,
        kRedo
    };

    // Shift is asked before the Z is honoured, and that order is the whole subtlety
    [[nodiscard]] inline constexpr Action Decide(bool a_ctrl, bool a_shift, bool a_z,
                                                 bool a_y) {
        if (!a_ctrl) {
            return Action::kNone;
        }
        if (a_z && !a_shift) {
            return Action::kUndo;
        }
        if (a_y || (a_z && a_shift)) {
            return Action::kRedo;
        }
        return Action::kNone;
    }
}  // namespace OS::UndoRedoPlan
