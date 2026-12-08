#pragma once

namespace OS {
    // The weapon/quiver render override
    class WeaponHooks {
    public:
        static void Install();

        // False if any of the three sites failed its install-time byte check
        static bool AllInstalled();

        static std::uint64_t PlayerWeaponPartCount();
        static std::uint64_t NpcWeaponPartCount();

    private:
        // One record per site so a byte-check failure disables only its own
        static inline bool weaponPlayerOk_{ false };  // SE 15506+0x17F / AE 15683+0x2B1
        static inline bool weaponNPCOk_{ false };     // SE 15506+0x1D0 / AE 15683+0x2FA
        static inline bool quiverOk_{ false };        // SE 15511+0x141 / AE 15688+0x199
    };
}  // namespace OS
