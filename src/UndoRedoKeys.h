#pragma once

#include "FuckCompat.h"
#include "UndoRedoPlan.h"

// Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y for every page that keeps a history, read in one place
namespace OS::ui::UndoRedo {
    using OS::UndoRedoPlan::Action;

    // No repeat, which is the `false` on every IsKeyPressed here
    [[nodiscard]] inline Action Poll() {
        if (FUCK::IsAnyItemActive()) {
            return Action::kNone;
        }
        return OS::UndoRedoPlan::Decide(
            FUCK::IsModifierPressed(FUCK::Modifier::kCtrl),
            FUCK::IsModifierPressed(FUCK::Modifier::kShift),
            FUCK::IsKeyPressed(ImGuiKey_Z, false),
            FUCK::IsKeyPressed(ImGuiKey_Y, false));
    }
}  // namespace OS::ui::UndoRedo
