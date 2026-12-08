#pragma once
#include "PCH.h"

#include <Windows.h>  // GetModuleHandleEx, to name whoever displaced a call site
#undef GetObject

#include <string>

// Finding a call site to hook, on a load order where somebody else may have hooked it first
namespace OS::HookSite {
    struct Owner {
        std::uintptr_t base;
        std::string    name;
    };

    [[nodiscard]] inline Owner OwnerOf(std::uintptr_t a_addr) {
        HMODULE mod = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCSTR>(a_addr), &mod) ||
            !mod) {
            return { 0, "<unowned, probably a trampoline>" };
        }
        const auto base = reinterpret_cast<std::uintptr_t>(mod);
        char       path[MAX_PATH]{};
        if (GetModuleFileNameA(mod, path, MAX_PATH) == 0) {
            return { base, "<unnamed module>" };
        }
        const std::string full{ path };
        const auto        slash = full.find_last_of("\\/");
        return { base, slash == std::string::npos ? full : full.substr(slash + 1) };
    }

    [[nodiscard]] inline std::string OwningModule(std::uintptr_t a_addr) {
        return OwnerOf(a_addr).name;
    }

    // The first a_count bytes at an address, for a log line that has to show its work
    [[nodiscard]] inline std::string BytesAt(std::uintptr_t a_addr, std::size_t a_count) {
        std::string out;
        for (std::size_t i = 0; i < a_count; ++i) {
            out += fmt::format("{:02X} ", *reinterpret_cast<const std::uint8_t*>(a_addr + i));
        }
        return out;
    }

    // Where the jump at a_addr lands, or 0 when the entry does not start with one this understands
    [[nodiscard]] inline std::uintptr_t JmpTargetAt(std::uintptr_t a_addr) {
        const auto* const at = reinterpret_cast<const std::uint8_t*>(a_addr);
        if (at[0] == 0xE9) {
            std::int32_t rel = 0;
            std::memcpy(&rel, at + 1, sizeof(rel));
            return a_addr + 5 + static_cast<std::intptr_t>(rel);
        }
        if (at[0] == 0xFF && at[1] == 0x25) {
            std::int32_t disp = 0;
            std::memcpy(&disp, at + 2, sizeof(disp));
            const auto     slot   = a_addr + 6 + static_cast<std::intptr_t>(disp);
            std::uintptr_t target = 0;
            std::memcpy(&target, reinterpret_cast<const void*>(slot), sizeof(target));
            return target;
        }
        return 0;
    }

    // Identify the site by what it calls, never by a byte offset
    [[nodiscard]] inline std::size_t FindLoneCallTo(std::uintptr_t a_caller,
                                                    std::uintptr_t a_callee,
                                                    const char*    a_who) {
        constexpr std::size_t kMaxScan = 0x600;
        const auto* const     bytes    = reinterpret_cast<const std::uint8_t*>(a_caller);
        std::size_t           found    = 0;
        std::size_t           hits     = 0;
        std::size_t           pad      = 0;
        for (std::size_t i = 0; i + 5 <= kMaxScan; ++i) {
            // Stop at inter-function padding so the scan cannot wander into the
            // next function and hook a call that is not ours.
            pad = bytes[i] == 0xCC ? pad + 1 : 0;
            if (pad >= 4) {
                break;
            }
            if (bytes[i] != 0xE8) {
                continue;
            }
            std::int32_t rel = 0;
            std::memcpy(&rel, bytes + i + 1, sizeof(rel));
            if (a_caller + i + 5 + static_cast<std::intptr_t>(rel) == a_callee) {
                ++hits;
                found = i;
            }
        }
        if (hits > 1) {
            spdlog::warn("{}: {} calls to the same callee in the caller at 0x{:X}, so no hook there",
                         a_who, hits, a_caller);
            return 0;
        }
        return hits == 1 ? found : 0;
    }
}  // namespace OS::HookSite
