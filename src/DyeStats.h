#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <unordered_map>

namespace OS::DyeStats {
    void Request(const std::set<std::string, std::less<>>& a_names,
                 std::function<void()>                     a_onSettled);

    // Everything that has arrived for the current generation
    [[nodiscard]] std::unordered_map<std::string, std::uint32_t> Values();

    void Forget();
}  // namespace OS::DyeStats
