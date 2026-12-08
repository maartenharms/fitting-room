#include "PCH.h"

#include "VersionCheck.h"

#include "HitEffects.h"

#include <unordered_set>

namespace {
    constexpr std::size_t kScanWindow = 0x1000;
    constexpr std::size_t kPadRun     = 4;
    constexpr std::size_t kAnchorLookback = 0x60;

    bool           g_ran{ false };
    bool           g_criticalOk{ false };
    std::ptrdiff_t g_wornPass{ 0 };
    std::ptrdiff_t g_wornMask{ 0 };
    std::ptrdiff_t g_inputBlock{ 0 };
    std::ptrdiff_t g_weaponPlayer{ 0 };
    std::ptrdiff_t g_weaponNpc{ 0 };
    std::ptrdiff_t g_quiver{ 0 };

    // ---- the address table -------------------------------------------------
    namespace Ids {
        // ImGuiOverlay input-block hook.
        inline constexpr REL::RelocationID InputDispatch{ 67315, 68617 };      // caller
        inline constexpr REL::RelocationID InputDispatchInner{ 67355, 68655 };  // callee

        // BipedHooks worn pass (the injection).
        inline constexpr REL::RelocationID WornPassParent{ 24231, 24725 };  // caller
        inline constexpr REL::RelocationID WornPassVisit{ 15856, 16096 };   // callee
        inline constexpr REL::RelocationID WornVisitorVtbl{ 241890, 195851 };  // anchor

        inline constexpr REL::RelocationID WeaponEquipParent{ 15506, 15683 };  // caller
        inline constexpr REL::RelocationID WeaponEquipCallee{ 15526, 15703 };  // callee
        inline constexpr REL::RelocationID QuiverParent{ 15511, 15688 };  // caller

        // BipedHooks worn-mask shim.
        inline constexpr REL::RelocationID WornMaskParent{ 24220, 24724 };   // caller
        inline constexpr REL::RelocationID GetWornMask{ 15806, 16044 };      // callee

        inline constexpr REL::RelocationID AppendInventoryModel{ 50896, 51772 };

        inline constexpr REL::RelocationID FaceGenHairPainter{ 26259, 26838 };
    }

    std::ptrdiff_t WornPassHint() { return REL::Relocate(std::ptrdiff_t{ 0x81 }, std::ptrdiff_t{ 0x1EF }); }
    std::ptrdiff_t WornMaskHint() { return REL::Relocate(std::ptrdiff_t{ 0x7C }, std::ptrdiff_t{ 0x80 }); }
    std::ptrdiff_t InputBlockHint() { return std::ptrdiff_t{ 0x7B }; }  // same on both
    std::ptrdiff_t WeaponPlayerHint() { return REL::Relocate(std::ptrdiff_t{ 0x17F }, std::ptrdiff_t{ 0x2B1 }); }
    std::ptrdiff_t WeaponNpcHint() { return REL::Relocate(std::ptrdiff_t{ 0x1D0 }, std::ptrdiff_t{ 0x2FA }); }
    std::ptrdiff_t QuiverHint() { return REL::Relocate(std::ptrdiff_t{ 0x141 }, std::ptrdiff_t{ 0x199 }); }

    const std::unordered_set<std::uint64_t>& IdSet() {
        static const std::unordered_set<std::uint64_t> set = [] {
            std::unordered_set<std::uint64_t> out;
            const REL::Offset2ID db{};
            out.reserve(db.size());
            for (const auto& entry : db) {
                out.insert(entry.id);
            }
            return out;
        }();
        return set;
    }

    std::pair<std::uintptr_t, std::uintptr_t> TextRange() {
        const auto seg = REL::Module::get().segment(REL::Segment::textx);
        return { seg.address(), seg.address() + seg.size() };
    }

    std::uintptr_t CallTarget(std::uintptr_t a_site) {
        const auto rel = *reinterpret_cast<const std::int32_t*>(a_site + 1);
        return static_cast<std::uintptr_t>(a_site + 5 + rel);
    }

    bool HasAnchor(std::uintptr_t a_site, std::uintptr_t a_anchor, std::uintptr_t a_lowBound) {
        const auto from = (std::max)(a_lowBound, a_site > kAnchorLookback ? a_site - kAnchorLookback : 0);
        for (auto at = from; at + 7 <= a_site; ++at) {
            const auto* p = reinterpret_cast<const std::uint8_t*>(at);
            if ((p[0] != 0x48 && p[0] != 0x4C) || p[1] != 0x8D || (p[2] & 0xC7) != 0x05) {
                continue;
            }
            const auto disp = *reinterpret_cast<const std::int32_t*>(at + 3);
            if (static_cast<std::uintptr_t>(at + 7 + disp) == a_anchor) {
                return true;
            }
        }
        return false;
    }

    struct Located {
        std::ptrdiff_t offset{ 0 };
        const char*    how{ "absent" };
    };

    bool HintIsHandMeasured() {
        const auto v = REL::Module::get().version();
        return v == REL::Version(1, 5, 97, 0) ||
               (v >= REL::Version(1, 6, 1130, 0) && v < REL::Version(1, 7, 0, 0));
    }

    Located LocateCall(std::uintptr_t a_start, std::uintptr_t a_callee, std::ptrdiff_t a_hint,
                       std::uintptr_t a_anchor = 0, int a_ordinal = -1) {
        if (a_start == 0 || a_callee == 0) {
            return {};
        }
        const auto [textLo, textHi] = TextRange();
        if (a_start < textLo || a_start >= textHi) {
            return {};
        }

        const auto matches = [&](std::uintptr_t a_site) {
            return *reinterpret_cast<const std::uint8_t*>(a_site) == 0xE8 &&
                   CallTarget(a_site) == a_callee &&
                   (a_anchor == 0 || HasAnchor(a_site, a_anchor, a_start));
        };

        if (a_hint != 0 && a_start + static_cast<std::uintptr_t>(a_hint) + 5 < textHi &&
            matches(a_start + static_cast<std::uintptr_t>(a_hint))) {
            return { a_hint, "hand-measured offset" };
        }

        const auto*    code = reinterpret_cast<const std::uint8_t*>(a_start);
        const auto     room = static_cast<std::size_t>(textHi - a_start);
        const auto     span = (std::min)(kScanWindow, room > 5 ? room - 5 : 0);
        std::ptrdiff_t found = 0;
        std::ptrdiff_t nth = 0;
        int            hits = 0;
        std::size_t    pad = 0;

        for (std::size_t i = 0; i < span; ++i) {
            if (code[i] == 0xCC) {
                if (++pad >= kPadRun) {
                    break;  // walked off the end of the function
                }
                continue;
            }
            pad = 0;
            if (code[i] == 0xE8 && matches(a_start + i)) {
                if (hits == a_ordinal) {
                    nth = static_cast<std::ptrdiff_t>(i);
                }
                found = static_cast<std::ptrdiff_t>(i);
                ++hits;
            }
        }

        if (a_ordinal >= 0) {
            if (hits > a_ordinal) {
                return { nth, "located by scan (ordinal)" };
            }
            spdlog::error("  only {} matching call(s), needed at least {} - the function's "
                          "shape changed; not guessing.", hits, a_ordinal + 1);
            return {};
        }
        if (hits == 1) {
            return { found, "located by scan" };
        }
        if (hits > 1) {
            spdlog::error("  {} calls match inside the function - ambiguous, refusing to guess.",
                          hits);
            return {};
        }

        if (a_hint != 0 && HintIsHandMeasured() &&
            a_start + static_cast<std::uintptr_t>(a_hint) + 5 < textHi &&
            *reinterpret_cast<const std::uint8_t*>(a_start + a_hint) == 0xE8) {
            return { a_hint, "hand-measured offset, ALREADY HOOKED by another mod - chaining" };
        }
        return {};
    }

    // ---- reporting ---------------------------------------------------------
    struct Entry {
        const char*              name;
        const REL::RelocationID& id;
    };

    const Entry kTable[] = {
        { "input dispatch (caller)",   Ids::InputDispatch },
        { "input dispatch (callee)",   Ids::InputDispatchInner },
        { "worn-pass parent (caller)", Ids::WornPassParent },
        { "worn-pass visit (callee)",  Ids::WornPassVisit },
        { "worn visitor vtable",       Ids::WornVisitorVtbl },
        { "worn-mask parent (caller)", Ids::WornMaskParent },
        { "GetWornMask (callee)",      Ids::GetWornMask },
        { "weapon equip parent",       Ids::WeaponEquipParent },
        { "weapon equip (callee)",     Ids::WeaponEquipCallee },
        { "quiver parent",             Ids::QuiverParent },
        { "item-preview appender",     Ids::AppendInventoryModel },
        { "facegen hair painter",      Ids::FaceGenHairPainter },
        // The two hit-effect bodies this mod carries since the library stopped
        // defining them (HitEffects.h). Called by id, never hooked.
        { "hit shader (requip aura)",  OS::HitFx::kInstantiateHitShader },
        { "hit art (requip aura)",     OS::HitFx::kInstantiateHitArt },
    };

    std::string HexBytes(std::uintptr_t a_addr, std::size_t a_count) {
        const auto [textLo, textHi] = TextRange();
        std::string out;
        for (std::size_t i = 0; i < a_count; ++i) {
            const auto at = a_addr + i;
            if (at < textLo || at >= textHi) {
                break;  // only .text is guaranteed readable here
            }
            out += fmt::format("{:02X} ", *reinterpret_cast<const std::uint8_t*>(at));
        }
        return out.empty() ? "??" : out;
    }

    void ReportEntry(const Entry& a_entry) {
        const auto id = a_entry.id.id();
        if (!OS::VersionCheck::IdOk(id)) {
            spdlog::error("  {:<28} id {} absent from this build's Address Library.",
                          a_entry.name, id);
            return;
        }
        const auto addr = a_entry.id.address();
        const auto off  = a_entry.id.offset();
        const auto [textLo, textHi] = TextRange();
        if (addr >= textLo && addr < textHi) {
            spdlog::info("  {:<28} id {:<6} rva 0x{:06X}  [{}]", a_entry.name, id, off,
                         HexBytes(addr, 8));
        } else {
            // The visitor vtable lives in .rdata, so this is normal for it and
            // suspicious for everything else.
            spdlog::info("  {:<28} id {:<6} rva 0x{:06X}  (not .text)", a_entry.name, id, off);
        }
    }

    Located Resolve(const char* a_label, const REL::RelocationID& a_caller,
                    const REL::RelocationID& a_callee, std::ptrdiff_t a_hint,
                    const REL::RelocationID* a_anchor = nullptr, int a_ordinal = -1) {
        if (!OS::VersionCheck::IdOk(a_caller) || !OS::VersionCheck::IdOk(a_callee) ||
            (a_anchor && !OS::VersionCheck::IdOk(*a_anchor))) {
            spdlog::error("  {}: an id is missing from this build; site not located.", a_label);
            return {};
        }
        const auto found = LocateCall(a_caller.address(), a_callee.address(), a_hint,
                                      a_anchor ? a_anchor->address() : 0, a_ordinal);
        if (found.offset != 0) {
            spdlog::info("  {}: +0x{:X} ({}).", a_label, found.offset, found.how);
        } else {
            spdlog::error("  {}: not found inside the containing function.", a_label);
        }
        return found;
    }
}

namespace OS::VersionCheck {
    bool IdOk(std::uint64_t a_id) {
        return a_id != 0 && IdSet().contains(a_id);
    }

    bool IdOk(const REL::RelocationID& a_id) {
        return IdOk(a_id.id());
    }

    bool           CriticalOk() { return g_criticalOk; }
    std::ptrdiff_t WornPassCallOffset() { return g_wornPass; }
    std::ptrdiff_t WornMaskCallOffset() { return g_wornMask; }
    std::ptrdiff_t InputBlockCallOffset() { return g_inputBlock; }
    std::ptrdiff_t WeaponPlayerCallOffset() { return g_weaponPlayer; }
    std::ptrdiff_t WeaponNpcCallOffset() { return g_weaponNpc; }
    std::ptrdiff_t QuiverCallOffset() { return g_quiver; }

    void Run() {
        if (g_ran) {
            return;
        }
        g_ran = true;

        const auto  ver    = REL::Module::get().version();
        const char* family = REL::Module::IsAE() ? "AE" : REL::Module::IsSE() ? "SE" : "VR";
        const int   format = ver >= REL::Version(1, 7, 99, 0) ? 5 : REL::Module::IsAE() ? 2 : 1;
        spdlog::info("--- address self-check, runtime {} ({}) ---", ver.string(), family);
        spdlog::info("  CommonLibSSE-NG {} (alandtse, branch ng); Address Library v5 flag set.",
                     FR_COMMONLIB_VERSION);
        spdlog::info("  reading Address Library (format {})...", format);
        spdlog::info("  Address Library: {} ids.", IdSet().size());
        spdlog::info("  hand-measured hints: {}.",
                     HintIsHandMeasured() ? "trusted on this runtime"
                                          : "NOT trusted on this runtime, every site must name its callee");

        for (const auto& entry : kTable) {
            ReportEntry(entry);
        }

        // The anchor is what separates the worn pass from the checker pass on
        // AE. Passing it on SE too costs nothing and keeps one code path.
        g_wornPass = Resolve("worn pass", Ids::WornPassParent, Ids::WornPassVisit, WornPassHint(),
                             &Ids::WornVisitorVtbl).offset;
        g_wornMask = Resolve("worn-mask shim", Ids::WornMaskParent, Ids::GetWornMask,
                             WornMaskHint()).offset;
        g_inputBlock = Resolve("input block", Ids::InputDispatch, Ids::InputDispatchInner,
                               InputBlockHint()).offset;
        g_weaponPlayer = Resolve("weapon equip (player)", Ids::WeaponEquipParent,
                                 Ids::WeaponEquipCallee, WeaponPlayerHint(), nullptr, 0).offset;
        g_weaponNpc    = Resolve("weapon equip (NPC)", Ids::WeaponEquipParent,
                                 Ids::WeaponEquipCallee, WeaponNpcHint(), nullptr, 1).offset;
        g_quiver       = Resolve("quiver equip", Ids::QuiverParent, Ids::WeaponEquipCallee,
                                 QuiverHint()).offset;

        g_criticalOk = g_wornPass != 0 && g_wornMask != 0;
        spdlog::info("--- self-check {} ---", g_criticalOk ? "PASSED" : "FAILED");
    }
}
