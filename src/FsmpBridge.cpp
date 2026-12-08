#include "FsmpBridge.h"

#include "HookSite.h"  // JmpTargetAt, BytesAt, OwningModule

#include <Windows.h>

#include <cstring>

namespace OS::FsmpBridge {
    namespace {
        const Build*   g_build = nullptr;
        Coop           g_route = Coop::kNone;
        std::uintptr_t g_smpBase{ 0 };
        std::uint32_t  g_smpSize{ 0 };

        [[nodiscard]] std::uintptr_t EntryAddress(Coop a_coop) {
            const auto ids = EntryFor(a_coop);
            if (ids.seId == 0 || ids.aeId == 0) {
                return 0;
            }
            return REL::Relocation<std::uintptr_t>{ REL::RelocationID(ids.seId, ids.aeId) }
                .address();
        }

        [[nodiscard]] bool InsideSmp(std::uintptr_t a_addr) {
            return g_smpBase != 0 && a_addr >= g_smpBase &&
                   a_addr < g_smpBase + static_cast<std::uintptr_t>(g_smpSize);
        }

        struct PeIdentity {
            std::uint32_t stamp;
            std::uint32_t size;
        };

        [[nodiscard]] PeIdentity IdentityOf(std::uintptr_t a_base) {
            const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(a_base);
            const auto* const nt =
                reinterpret_cast<const IMAGE_NT_HEADERS64*>(a_base + dos->e_lfanew);
            return { nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage };
        }

        [[nodiscard]] std::uintptr_t WalkJumps(std::uintptr_t a_from, std::uintptr_t& a_hop1,
                                               std::uintptr_t& a_hop2) {
            a_hop1 = HookSite::JmpTargetAt(a_from);
            a_hop2 = 0;
            if (a_hop1 == 0) {
                return 0;
            }
            if (InsideSmp(a_hop1)) {
                return a_hop1;
            }
            a_hop2 = HookSite::JmpTargetAt(a_hop1);
            return a_hop2 != 0 ? a_hop2 : a_hop1;
        }

        struct ForeignStep {
            const ForeignLink* link{ nullptr };
            std::string        landedIn;
            std::uintptr_t     continuation{ 0 };
            std::uintptr_t     hop1{ 0 };
            std::uintptr_t     hop2{ 0 };
            std::uintptr_t     dest{ 0 };
        };

        [[nodiscard]] ForeignStep StepAcrossForeign(std::uintptr_t a_dest, Coop a_coop) {
            ForeignStep  s;
            const auto   owner = HookSite::OwnerOf(a_dest);
            s.landedIn = owner.name;
            if (owner.base == 0) {
                return s;
            }
            const auto id = IdentityOf(owner.base);
            s.link        = MatchForeign(owner.name, id.stamp, id.size,
                                         static_cast<std::uint32_t>(a_dest - owner.base), a_coop);
            if (!s.link) {
                return s;
            }
            if (s.link->continuationRva + sizeof(std::uintptr_t) > id.size) {
                return s;
            }
            std::memcpy(&s.continuation,
                        reinterpret_cast<const void*>(owner.base + s.link->continuationRva),
                        sizeof(s.continuation));
            if (s.continuation != 0) {
                s.dest = WalkJumps(s.continuation, s.hop1, s.hop2);
            }
            return s;
        }
    }

    void Init() {
        const HMODULE mod = ::GetModuleHandleW(L"hdtsmp64.dll");
        if (!mod) {
            spdlog::debug("FsmpBridge: hdtsmp64.dll not loaded; SMP styles "
                         "take the engine gates.");
            return;
        }
        const auto  base = reinterpret_cast<std::uintptr_t>(mod);
        const auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt   = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
            base + dos->e_lfanew);
        const auto stamp = nt->FileHeader.TimeDateStamp;
        const auto size  = nt->OptionalHeader.SizeOfImage;
        g_smpBase        = base;
        g_smpSize        = size;
        g_build          = MatchBuild(stamp, size);
        if (!g_build) {
            spdlog::warn(
                "FsmpBridge: unknown hdtsmp64.dll build (stamp 0x{:08X} size 0x{:X}), so it stays dormant and SMP "
                "styles take the engine gates",
                         stamp, size);
            return;
        }
        if (!RequiresOwnershipProof(g_build->coop)) {
            g_route = g_build->coop;
            spdlog::debug("FsmpBridge: recognized {}; SMP styles take FSMP's "
                         "head-part path (route: SkinSingleGeometry entry).",
                         g_build->name);
            return;
        }
        spdlog::debug("FsmpBridge: recognized {}; route pending ownership proof.",
                     g_build->name);
        ProveRoute();
    }

    bool ProveRoute() {
        if (!g_build || !RequiresOwnershipProof(g_build->coop)) {
            return g_route != Coop::kNone;
        }
        if (g_route != Coop::kNone) {
            return true;  // latched; the positive is never re-tested
        }

        const auto entry = EntryAddress(g_build->coop);
        if (entry == 0) {
            spdlog::warn("FsmpBridge: SkinAllGeometry did not resolve on this runtime, "
                         "so the 4.0 route cannot be proved. Staying dormant.");
            return false;
        }

        std::uintptr_t hop1 = 0;
        std::uintptr_t hop2 = 0;
        std::uintptr_t dest = WalkJumps(entry, hop1, hop2);

        ForeignStep foreign;
        if (dest != 0 && !InsideSmp(dest)) {
            foreign = StepAcrossForeign(dest, g_build->coop);
            if (foreign.link) {
                dest = foreign.dest;
            }
        }
        const bool owned = dest != 0 && InsideSmp(dest);

        const auto                            vtIds = FaceVtableIds();
        const REL::Relocation<std::uintptr_t> vt{
            REL::RelocationID(vtIds.seId, vtIds.aeId)
        };
        const auto     slotAddr = vt.address() + kFixSkinInstancesVIdx * sizeof(std::uintptr_t);
        std::uintptr_t slot     = 0;
        std::memcpy(&slot, reinterpret_cast<const void*>(slotAddr), sizeof(slot));
        const bool slotOk = slot == entry;

        if (owned && slotOk) {
            g_route = g_build->coop;
            if (foreign.link) {
                spdlog::debug(
                    "FsmpBridge: route armed: SkinAllGeometry entry 0x{:X} via {} (read {}) -> continuation 0x{:X} -> "
                    "0x{:X} owned by {}, vf62 slot intact",
                             entry, foreign.link->module, foreign.link->readOn,
                             foreign.continuation, dest, HookSite::OwningModule(dest));
            } else {
                spdlog::debug("FsmpBridge: route armed: SkinAllGeometry entry 0x{:X} owned by {} "
                             "(jmp -> 0x{:X}), vf62 slot intact.",
                             entry, HookSite::OwningModule(dest), dest);
            }
            return true;
        }

        std::string foreignNote;
        if (foreign.link) {
            foreignNote = fmt::format(
                " Stepped across {} (read {}); its continuation 0x{:X} walked to 0x{:X} ({}), "
                "which is not inside hdtsmp64, so FSMP is not underneath this chain.",
                foreign.link->module, foreign.link->readOn, foreign.continuation, foreign.dest,
                foreign.dest ? HookSite::OwningModule(foreign.dest) : "-");
        } else if (!foreign.landedIn.empty()) {
            foreignNote = fmt::format(
                " The chain left the engine and ended in {}, which is not a foreign link "
                "anybody has disassembled, so it is refused BY DESIGN rather than trusted. "
                "Reading that detour offline and rowing it in kForeignLinks is what changes "
                "this answer; docs/re/mfee-foreign-hook-chain.md is the worked example. Do not "
                "reorder or remove that mod on our account.",
                foreign.landedIn);
        }
        spdlog::warn(
            "FsmpBridge: the 4.0 route isn't armed, so {} stays dormant. entry 0x{:X} bytes [{}], hop1 0x{:X} ({}), "
            "hop2 0x{:X} ({}), vf62 slot 0x{:X} ({}). owned={} slotIntact={}{}",
                     g_build->name, entry, HookSite::BytesAt(entry, 8), hop1,
                     hop1 ? HookSite::OwningModule(hop1) : "-", hop2,
                     hop2 ? HookSite::OwningModule(hop2) : "-", slot,
                     slot ? HookSite::OwningModule(slot) : "-", owned, slotOk, foreignNote);
        return false;
    }

    bool IsAvailable() { return g_route != Coop::kNone; }

    Coop Route() { return g_route; }

    namespace {
        void SkinSingleEntry(RE::BSFaceGenNiNode* a_head, RE::NiNode* a_skeleton,
                             RE::BSGeometry* a_geometry) {
            if (g_route != Coop::kSkinSingleEntry) {
                static bool warned = false;
                if (!warned) {
                    warned = true;
                    spdlog::warn(
                        "FsmpBridge: dropped a SkinSingleGeometry call on the {} route, as it would stretch the "
                        "strand bones (once per session)",
                                 g_route == Coop::kSkinAllEntry ? "SkinAllGeometry" : "dormant");
                }
                return;
            }
            if (!a_head || !a_skeleton || !a_geometry) {
                return;
            }

            using SkinSingle_t = void (*)(RE::BSFaceGenNiNode*, RE::NiNode*,
                                          RE::BSGeometry*, void*);
            const auto ids = EntryFor(Coop::kSkinSingleEntry);
            static const REL::Relocation<SkinSingle_t> SkinSingleGeometry{
                REL::RelocationID(ids.seId, ids.aeId)
            };
            SkinSingleGeometry(a_head, a_skeleton, a_geometry, nullptr);
        }
    }  // namespace

    void CooperativeSkin(RE::BSFaceGenNiNode* a_head, RE::NiNode* a_skeleton,
                         std::span<const std::string> a_fmdGeomNames) {
        if (g_route == Coop::kNone) {
            static bool warned = false;
            if (!warned) {
                warned = true;
                spdlog::warn("FsmpBridge: CooperativeSkin called while dormant, so it was dropped (once per session)");
            }
            return;
        }
        if (!a_head || !a_skeleton) {
            return;
        }

        if (g_route == Coop::kSkinAllEntry) {
            a_head->FixSkinInstances(a_skeleton, false);
            return;
        }

        for (const auto& name : a_fmdGeomNames) {
            const RE::BSFixedString nm{ name.c_str() };
            auto* const             obj  = a_head->GetObjectByName(nm);
            auto* const             geom = obj ? obj->AsGeometry() : nullptr;
            if (geom) {
                SkinSingleEntry(a_head, a_skeleton, geom);
            }
        }
    }

    void NudgeSingle(RE::BSFaceGenNiNode* a_head, RE::NiNode* a_skeleton,
                     RE::BSGeometry* a_geometry) {
        SkinSingleEntry(a_head, a_skeleton, a_geometry);
    }
}  // namespace OS::FsmpBridge
