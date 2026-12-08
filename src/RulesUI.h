#pragma once

#include <string>
#include <vector>

namespace OS::RulesUI {
    // Draws the complete Rules tab body (pin banner, status strip, rule list, "Load shared rules")
    void Draw(const std::vector<std::string>& a_playerOutfitNames);
}  // namespace OS::RulesUI
