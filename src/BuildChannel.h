#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#ifndef FR_BUILD_ID
#define FR_BUILD_ID "release"
#endif

#ifndef FR_DATA_SUBDIR
#define FR_DATA_SUBDIR "Fitting Room"
#endif

namespace OS::BuildChannel {
#if defined(FR_BODY_STUDIO_DEV)
    inline constexpr bool kBodyStudioDev = true;
#else
    inline constexpr bool kBodyStudioDev = false;
#endif

#if defined(FR_BODY_STUDIO) || defined(FR_BODY_STUDIO_DEV)
    inline constexpr bool kBodyStudio = true;
#else
    inline constexpr bool kBodyStudio = false;
#endif

    static_assert(!kBodyStudioDev || kBodyStudio,
                  "the isolated channel must carry the feature it exists to test");

    inline constexpr std::string_view kBuildId{ FR_BUILD_ID };
    inline constexpr std::string_view kDataSubdir{ FR_DATA_SUBDIR };

    [[nodiscard]] inline std::filesystem::path DataRoot() {
        return std::filesystem::path{ "Data/FUCKs" } / kDataSubdir;
    }

    [[nodiscard]] inline std::filesystem::path DataPath(std::string_view a_relative) {
        return DataRoot() / std::filesystem::path{ a_relative };
    }

    [[nodiscard]] inline std::filesystem::path CustomBodyPresetRoot() {
        return DataPath("BodyPresets");
    }

    [[nodiscard]] inline std::filesystem::path BodySlideExportPath() {
        if constexpr (kBodyStudioDev) {
            return std::filesystem::path{ "Data/CalienteTools/BodySlide/SliderPresets" } /
                   ("FittingRoom.BodyStudioDev." + std::string{ kBuildId } + ".xml");
        }
        return "Data/CalienteTools/BodySlide/SliderPresets/FittingRoom.xml";
    }

    [[nodiscard]] inline std::string LogName() {
        if constexpr (kBodyStudioDev) {
            return "FittingRoom.BodyStudioDev." + std::string{ kBuildId } + ".log";
        }
        return "FittingRoom.log";
    }

    [[nodiscard]] inline std::string PreviousLogName() {
        if constexpr (kBodyStudioDev) {
            return "FittingRoom.BodyStudioDev." + std::string{ kBuildId } + ".prev.log";
        }
        return "FittingRoom.prev.log";
    }

    [[nodiscard]] inline std::string Label() {
        if constexpr (kBodyStudioDev) {
            return "Fitting Room - Body Studio Dev " + std::string{ kBuildId };
        }
        return "Fitting Room";
    }

    // SKSE permits one serialization owner per loaded plugin
    inline constexpr std::uint32_t kSerializationUniqueId =
        kBodyStudioDev ? static_cast<std::uint32_t>('FBSD')
                       : static_cast<std::uint32_t>('OSLT');
}  // namespace OS::BuildChannel
