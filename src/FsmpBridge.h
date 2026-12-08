#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace RE {
    class BSFaceGenNiNode;
    class BSGeometry;
    class NiNode;
}

namespace OS::FsmpBridge {
    enum class Coop : std::uint8_t { kNone = 0, kSkinSingleEntry, kSkinAllEntry };

    // A known hdtsmp64.dll build, identified the way MS's FsmpDrive does it: PE TimeDateStamp + SizeOfImage
    struct Build {
        std::uint32_t timeDateStamp;
        std::uint32_t sizeOfImage;
        Coop          coop;
        const char*   name;
    };

    inline constexpr Build kBuilds[] = {
        { 0x6813A7EDu, 0x837000u, Coop::kSkinSingleEntry,
          "HDT-SMP Slot 32 Fix 1.6 (AE, 2.5 line)" },
        { 0x6986353Bu, 0x95F000u, Coop::kSkinSingleEntry,
          "HDT-SMP Flex for AE 1.6.1170 (2.5 line)" },
        // The 2.5.0 SE build; the spike read this line's source directly
        { 0x665702B5u, 0x843000u, Coop::kSkinSingleEntry,
          "Faster HDT-SMP 2.5.0 (SE, Nexus 57339)" },
        { 0x6A4A9ECCu, 0x40F000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.0.1 (AE, AVX-512)" },
        // Its three CPU siblings, read and rowed here
        { 0x6A4A9FDBu, 0x412000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.0.1 (AE, SSE2)" },
        { 0x6A4A9FD9u, 0x414000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.0.1 (AE, AVX)" },
        { 0x6A4A9FE0u, 0x412000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.0.1 (AE, AVX2)" },
        { 0x6A8F44A7u, 0x41A000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.1.1 (AE, SSE2)" },
        { 0x6A8F44A9u, 0x41B000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.1.1 (AE, AVX)" },
        { 0x6A8F44CAu, 0x419000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.1.1 (AE, AVX2)" },
        { 0x6A8F449Eu, 0x417000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.1.1 (AE, AVX-512)" },
        // 4.2.0beta2: tools/fsmp_head_hook_check.py passed on all four
        { 0x6B17A5CBu, 0x436000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.2.0beta2 (AE, SSE2)" },
        { 0x6B17A474u, 0x438000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.2.0beta2 (AE, AVX)" },
        { 0x6B17A451u, 0x437000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.2.0beta2 (AE, AVX2)" },
        { 0x6B17A43Bu, 0x434000u, Coop::kSkinAllEntry,
          "Faster HDT-SMP 4.2.0beta2 (AE, AVX-512)" },
    };

    // The engine entry whose detour a flavour depends on
    struct Entry {
        int seId;
        int aeId;

        [[nodiscard]] constexpr bool operator==(const Entry&) const = default;
    };

    [[nodiscard]] constexpr Entry EntryFor(Coop a_coop) {
        switch (a_coop) {
            case Coop::kSkinSingleEntry:
                return { 26406, 26987 };  // BSFaceGenNiNode::SkinSingleGeometry
            case Coop::kSkinAllEntry:
                return { 26405, 26986 };  // BSFaceGenNiNode::SkinAllGeometry
            default:
                return { 0, 0 };
        }
    }

    // The BSFaceGenNiNode vtable, for the slot half of the proof.
    [[nodiscard]] constexpr Entry FaceVtableIds() { return { 252410, 200333 }; }

    // FixSkinInstances is vfunc 0x3E
    inline constexpr std::size_t kFixSkinInstancesVIdx = 0x3E;

    // Whether a flavour may only arm once the detour has been observed at runtime rather than inferred from a
    // fingerprint
    [[nodiscard]] constexpr bool RequiresOwnershipProof(Coop a_coop) {
        return a_coop == Coop::kSkinAllEntry;
    }

    // Pure table lookup, offline-testable.
    [[nodiscard]] inline const Build* MatchBuild(std::uint32_t a_stamp,
                                                 std::uint32_t a_size) {
        for (const auto& b : kBuilds) {
            if (b.timeDateStamp == a_stamp && b.sizeOfImage == a_size) {
                return &b;
            }
        }
        return nullptr;
    }

    [[nodiscard]] constexpr Coop CoopOf(const Build* a_build) {
        return a_build ? a_build->coop : Coop::kNone;
    }

    // A third mod that sits between the engine entry and FSMP, and that somebody has DISASSEMBLED
    struct ForeignLink {
        const char*   module;           // as OwningModule reports it
        std::uint32_t timeDateStamp;    // PE identity, same keying as Build
        std::uint32_t sizeOfImage;      // SizeOfImage, not the file size
        std::uint32_t detourRva;        // where the chain must land, exactly
        std::uint32_t continuationRva;  // the global the detour forwards through
        Coop          coop;             // the entry this row was read against
        const char*   name;
        const char*   readOn;           // when the disassembly was done
    };

    inline constexpr ForeignLink kForeignLinks[] = {
        { "MuFacialExpressionExtended.dll", 0x69BE80D5u, 0x109000u, 0x63F30u,
          0xFA2C0u, Coop::kSkinAllEntry,
          "Mu Facial Expression Extended (Detours, forwards unconditionally)",
          "2026-08-21" },
    };

    // ASCII case-insensitive compare, for module file names
    [[nodiscard]] constexpr bool SameModuleName(std::string_view a, std::string_view b) {
        if (a.size() != b.size()) {
            return false;
        }
        for (std::size_t i = 0; i < a.size(); ++i) {
            char x = a[i];
            char y = b[i];
            if (x >= 'A' && x <= 'Z') {
                x = static_cast<char>(x - 'A' + 'a');
            }
            if (y >= 'A' && y <= 'Z') {
                y = static_cast<char>(y - 'A' + 'a');
            }
            if (x != y) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] inline const ForeignLink* MatchForeign(std::string_view a_module,
                                                         std::uint32_t    a_stamp,
                                                         std::uint32_t    a_size,
                                                         std::uint32_t    a_rva,
                                                         Coop             a_coop) {
        for (const auto& f : kForeignLinks) {
            if (f.timeDateStamp == a_stamp && f.sizeOfImage == a_size &&
                f.detourRva == a_rva && f.coop == a_coop &&
                SameModuleName(f.module, a_module)) {
                return &f;
            }
        }
        return nullptr;
    }

    // kDataLoaded: resolve hdtsmp64.dll, fingerprint it, arm or stay dormant.
    void Init();

    // Observe the detour and arm the 4.0 route if it is really there
    bool ProveRoute();

    [[nodiscard]] bool IsAvailable();

    // Which route armed, or kNone.
    [[nodiscard]] Coop Route();

    void CooperativeSkin(RE::BSFaceGenNiNode* a_head, RE::NiNode* a_skeleton,
                         std::span<const std::string> a_fmdGeomNames);

    // The teardown reclaim, 2.5 route only
    void NudgeSingle(RE::BSFaceGenNiNode* a_head, RE::NiNode* a_skeleton,
                     RE::BSGeometry* a_geometry);
}
