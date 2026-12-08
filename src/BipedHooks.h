#pragma once

namespace OS {
    class BipedHooks {
    public:
        static void Install();
        static bool AllInstalled();

        static std::uint64_t PlayerWornPassCount();

        // The slots an actor's styled pieces cover as last drawn, 0 when none or not drawn lately
        static std::uint32_t StyledCoverage(RE::Actor* a_actor) noexcept;

    private:
        static void InstallInjection();     // 24231+0x81
        static void InstallWornMaskShim();  // 24220+0x7C

        static inline bool injectionOk_{ false };
        static inline bool maskShimOk_{ false };
    };
}  // namespace OS
