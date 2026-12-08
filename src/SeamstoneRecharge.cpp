#include "SeamstoneRecharge.h"

#include "DyeUnlocks.h"
#include "HookSite.h"  // brings Windows.h and the GetObject #undef with it
#include "LoreModule.h"
#include "SeamstoneCharge.h"
#include "Settings.h"

namespace OS::SeamstoneRecharge {
    namespace {
        constexpr std::uint64_t kApplyAE = 51859;

        // The three callees, in the order the apply calls them.
        constexpr std::uint64_t kMaxChargeAE = 15992;  // float(entry)
        constexpr std::uint64_t kPercentAE   = 51895;  // float(entry, bool)
        constexpr std::uint64_t kSetChargeAE = 16021;  // void(entry, float, void*, void*)

        using MaxCharge_t = float (*)(RE::InventoryEntryData*);
        using Percent_t   = float (*)(RE::InventoryEntryData*, bool);
        using SetCharge_t = void (*)(RE::InventoryEntryData*, float, void*, void*);

        MaxCharge_t g_origMax{};
        Percent_t   g_origPct{};
        SetCharge_t g_origSet{};
        bool        g_installed = false;

        [[nodiscard]] bool IsStone(RE::InventoryEntryData* a_entry) {
            if (!a_entry) {
                return false;
            }
            auto* stone = LoreModule::Stone();
            return stone && a_entry->GetObject() == stone;
        }

        [[nodiscard]] float Capacity() {
            return static_cast<float>(Settings::GetSingleton().seamstoneCapacity);
        }

        float MaxChargeHook(RE::InventoryEntryData* a_entry) {
            if (IsStone(a_entry)) {
                return Capacity();
            }
            return g_origMax ? g_origMax(a_entry) : 0.0f;
        }

        float PercentHook(RE::InventoryEntryData* a_entry, bool a_arg) {
            if (IsStone(a_entry)) {
                const auto cap = Settings::GetSingleton().seamstoneCapacity;
                return SeamstoneCharge::Fraction(DyeUnlocks::CurrentCharge(), cap) * 100.0f;
            }
            return g_origPct ? g_origPct(a_entry, a_arg) : 0.0f;
        }

        void SetChargeHook(RE::InventoryEntryData* a_entry, float a_charge, void* a_c, void* a_d) {
            if (!IsStone(a_entry)) {
                if (g_origSet) {
                    g_origSet(a_entry, a_charge, a_c, a_d);
                }
                return;
            }
            try {
                const auto& cfg  = Settings::GetSingleton();
                const auto  held = DyeUnlocks::CurrentCharge();
                const auto asked = a_charge <= 0.0f
                                       ? 0u
                                       : static_cast<std::uint32_t>(a_charge);
                if (asked <= held) {
                    spdlog::warn(
                        "Seamstone recharge: the engine offered {} against a held {}, so nothing was credited and the "
                        "gem is spent",
                                 asked, held);
                    return;
                }
                const auto    gained = asked - held;
                std::uint32_t applied = 0;
                DyeUnlocks::With([&](DyeUnlockSet& a_set) {
                    applied = a_set.AddCharge(gained, cfg.seamstoneCapacity);
                });
                spdlog::info("Seamstone recharge: the vanilla soul-gem recharge added {}, of "
                             "which {} fit. Charge is now {} of {}.",
                             gained, applied, DyeUnlocks::CurrentCharge(), cfg.seamstoneCapacity);
            } catch (...) {
                spdlog::error("Seamstone recharge: threw while crediting; the gem is gone and "
                              "the charge did not move.");
            }
        }

        template <typename Fn>
        [[nodiscard]] bool HookOne(std::uintptr_t a_caller, std::uint64_t a_calleeId,
                                   const char* a_name, Fn a_hook, Fn& a_orig) {
            const REL::Relocation<std::uintptr_t> callee{ REL::ID(a_calleeId) };
            const auto offset = HookSite::FindLoneCallTo(a_caller, callee.address(),
                                                         "SeamstoneRecharge");
            if (offset == 0) {
                spdlog::error("SeamstoneRecharge: no unique call to {} (AE {}) inside the "
                              "recharge apply; refusing.",
                              a_name, a_calleeId);
                return false;
            }
            const auto site = a_caller + offset;
            if (*reinterpret_cast<std::uint8_t*>(site) != 0xE8) {
                spdlog::error("SeamstoneRecharge: no E8 at the {} site (+0x{:X}); refusing.",
                              a_name, offset);
                return false;
            }
            // write_call, not write_branch. write_branch<5> does not relocate stolen bytes; on anything that is not
            // already a rel32 branch the "original" it returns is garbage that crashes later, somewhere else
            a_orig = reinterpret_cast<Fn>(SKSE::GetTrampoline().write_call<5>(site, a_hook));
            spdlog::info("SeamstoneRecharge: hooked {} at +0x{:X}, original 0x{:X} in {}.", a_name,
                         offset, reinterpret_cast<std::uintptr_t>(a_orig),
                         HookSite::OwningModule(reinterpret_cast<std::uintptr_t>(a_orig)));
            return true;
        }
    }  // namespace

    bool Installed() { return g_installed; }

    void Install() {
        if (!Settings::GetSingleton().seamstoneCharging) {
            return;
        }
        if (REL::Module::IsSE() || REL::Module::IsVR()) {
            spdlog::warn("SeamstoneRecharge: AE only (the SE call sites have not been "
                         "measured); not installed.");
            return;
        }
        if (Settings::GetSingleton().seamstoneCapacity == 0) {
            spdlog::warn("SeamstoneRecharge: iSeamstoneCapacity is 0, so there is nowhere for a "
                         "soul to go; not installed.");
            return;
        }

        const REL::Relocation<std::uintptr_t> apply{ REL::ID(kApplyAE) };
        spdlog::info("SeamstoneRecharge: recharge apply (AE {}) resolves to 0x{:X} in {}.",
                     kApplyAE, apply.address(), HookSite::OwningModule(apply.address()));

        const bool ok = HookOne(apply.address(), kMaxChargeAE, "GetMaxCharge",
                                &MaxChargeHook, g_origMax) &&
                        HookOne(apply.address(), kPercentAE, "GetChargePercent",
                                &PercentHook, g_origPct) &&
                        HookOne(apply.address(), kSetChargeAE, "SetCharge",
                                &SetChargeHook, g_origSet);
        if (!ok) {
            spdlog::error("SeamstoneRecharge: not armed, so the stone can't be charged");
            return;
        }
        g_installed = true;
        spdlog::info("SeamstoneRecharge: armed. Skyrim's own Charge prompt will now fill the "
                     "Seamstone, up to {}.",
                     Settings::GetSingleton().seamstoneCapacity);
    }
}  // namespace OS::SeamstoneRecharge
