#include "ItemCardCharge.h"

#include <array>
#include <utility>

#include "DyeUnlocks.h"
#include "HookSite.h"  // brings Windows.h and the GetObject #undef with it
#include "LoreModule.h"
#include "SeamstoneCharge.h"
#include "SeamstoneRecharge.h"
#include "Settings.h"

namespace OS::ItemCardCharge {
    namespace {
        using Populate_t = void (*)(RE::ItemCard*, RE::InventoryEntryData*, bool);

        constexpr std::uint64_t kPopulateAE = 51897;

        struct CallerSite {
            std::uint64_t id;
            std::size_t   hintOffset;
        };
        constexpr CallerSite kCallersAE[] = {
            { 50949, 0x80 }, { 51130, 0xB2 }, { 51218, 0x35 },
            { 51458, 0x87 }, { 51569, 0x7A }, { 51852, 0x7A },
        };
        constexpr std::size_t kSiteCount = std::size(kCallersAE);

        std::array<Populate_t, kSiteCount> g_orig{};
        bool                               g_installed = false;

        // The stamp itself, shared by every thunk.
        void Stamp(RE::ItemCard* a_card, RE::InventoryEntryData* a_entry) {
            try {
                if (!a_card || !a_entry) {
                    return;
                }
                auto* stone = LoreModule::Stone();
                if (!stone || a_entry->GetObject() != stone) {
                    return;
                }
                const auto&  cfg  = Settings::GetSingleton();
                const auto   held = DyeUnlocks::CurrentCharge();
                const double pct =
                    static_cast<double>(SeamstoneCharge::Fraction(held, cfg.seamstoneCapacity)) *
                    100.0;
                // The weapon path's own scale: current * 100 / max, the 100
                // being a float constant read out of the binary.
                a_card->obj.SetMember("charge", RE::GFxValue(pct));
                a_card->obj.SetMember("usedCharge", RE::GFxValue(pct));

                constexpr std::int32_t kSweepMax = 16;
                std::int32_t           type      = cfg.itemCardType;
                static std::int32_t    sweep     = 0;
                if (type == -2) {
                    type  = sweep;
                    sweep = sweep >= kSweepMax ? 0 : sweep + 1;
                }
                if (type >= 0) {
                    a_card->obj.SetMember("type", RE::GFxValue(static_cast<double>(type)));
                }

                if (cfg.itemCardShape >= 1) {
                    a_card->obj.SetMember(
                        "effects",
                        RE::GFxValue("Holds the charge that styles your gear. "
                                     "Refill it with filled soul gems."));
                }
                if (cfg.itemCardShape >= 2) {
                    a_card->obj.SetMember("damage", RE::GFxValue(0.0));
                    a_card->obj.SetMember("damageChange", RE::GFxValue(0.0));
                    a_card->obj.SetMember("poisoned", RE::GFxValue(false));
                }

                static std::uint32_t lastLogged = ~0u;
                static std::int32_t  lastShape  = -1;
                static std::int32_t  lastType   = INT32_MIN;
                if (cfg.itemCardType == -2 || held != lastLogged ||
                    cfg.itemCardShape != lastShape || type != lastType) {
                    lastLogged = held;
                    lastShape  = cfg.itemCardShape;
                    lastType   = type;
                    spdlog::info("ItemCardCharge: stamped charge={:.1f}% ({} of {}), type={}, "
                                 "shape={}.",
                                 pct, held, cfg.seamstoneCapacity, type, cfg.itemCardShape);
                }
            } catch (...) {
                // A UI nicety must never take the menu down with it.
            }
        }

        template <std::size_t I>
        void Thunk(RE::ItemCard* a_card, RE::InventoryEntryData* a_entry, bool a_flag) {
            if (g_orig[I]) {
                g_orig[I](a_card, a_entry, a_flag);
            }
            Stamp(a_card, a_entry);
        }

        template <std::size_t... I>
        constexpr auto MakeThunks(std::index_sequence<I...>) {
            return std::array<Populate_t, sizeof...(I)>{ &Thunk<I>... };
        }
        constexpr auto kThunks = MakeThunks(std::make_index_sequence<kSiteCount>{});
    }  // namespace

    bool Installed() { return g_installed; }

    void Install() {
        if (!Settings::GetSingleton().seamstoneCharging) {
            return;
        }
        if (REL::Module::IsSE() || REL::Module::IsVR()) {
            spdlog::warn("ItemCardCharge: spike is AE-only (the SE call sites have not been "
                         "measured); not installed.");
            return;
        }
        if (!SeamstoneRecharge::Installed()) {
            spdlog::error("ItemCardCharge: the recharge hooks aren't armed, so charging isn't installed");
            return;
        }

        const REL::Relocation<std::uintptr_t> callee{ REL::ID(kPopulateAE) };
        spdlog::info("ItemCardCharge: populate callee (AE {}) resolves to 0x{:X} in {}.",
                     kPopulateAE, callee.address(),
                     HookSite::OwningModule(callee.address()));

        std::size_t installed = 0;
        std::size_t chained   = 0;
        for (std::size_t n = 0; n < kSiteCount; ++n) {
            const auto&                           c = kCallersAE[n];
            const REL::Relocation<std::uintptr_t> caller{ REL::ID(c.id) };
            auto offset = HookSite::FindLoneCallTo(caller.address(), callee.address(),
                                                   "ItemCardCharge");
            const bool byAnchor = offset != 0;
            if (!byAnchor) {
                offset = c.hintOffset;
            }
            const auto site = caller.address() + offset;
            if (*reinterpret_cast<std::uint8_t*>(site) != 0xE8) {
                spdlog::error("ItemCardCharge: no E8 at AE {}+0x{:X} (found {:02X}); skipped.",
                              c.id, offset, *reinterpret_cast<std::uint8_t*>(site));
                continue;
            }
            if (!byAnchor) {
                std::int32_t rel = 0;
                std::memcpy(&rel, reinterpret_cast<const void*>(site + 1), sizeof(rel));
                const auto current = site + 5 + static_cast<std::intptr_t>(rel);
                spdlog::warn("ItemCardCharge: AE {}+0x{:X} already targets 0x{:X} in {}, not the "
                             "callee. Chaining below it.",
                             c.id, offset, current, HookSite::OwningModule(current));
                ++chained;
            }
            g_orig[n] = reinterpret_cast<Populate_t>(
                SKSE::GetTrampoline().write_call<5>(site, kThunks[n]));
            ++installed;
            spdlog::info("ItemCardCharge: hooked AE {}+0x{:X} ({}), original 0x{:X} in {}.", c.id,
                         offset, byAnchor ? "by callee anchor" : "chained",
                         reinterpret_cast<std::uintptr_t>(g_orig[n]),
                         HookSite::OwningModule(reinterpret_cast<std::uintptr_t>(g_orig[n])));
        }

        g_installed = installed > 0;
        if (g_installed) {
            spdlog::debug("ItemCardCharge: active on {} of {} item menus, {} chained below another plugin",
                         installed, kSiteCount, chained);
        } else {
            spdlog::error("ItemCardCharge: no call site could be hooked; spike not active.");
        }
    }
}  // namespace OS::ItemCardCharge
