#pragma once

#include <cstddef>
#include <filesystem>

// 1.x kept its files in Data/SKSE/Plugins/FittingRoom. The ones players made come
// across once, and nothing already in the new folder is overwritten
namespace OS::LegacyFiles {
    struct Result {
        bool        ran{ false };  // false when already done or there's no old folder
        std::size_t copied{ 0 };
        std::size_t kept{ 0 };  // already in the new folder, left as it is
        std::size_t failed{ 0 };
    };

    Result CopyOnce(const std::filesystem::path& a_oldRoot, const std::filesystem::path& a_newRoot);
}
