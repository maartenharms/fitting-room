#pragma once

#include <bit>
#include <cstdint>
#include <span>

namespace OS {
    // CommonLib's BipedObjectSlot is a bitmask: kHead(1<<0) is editor slot 30. bit = editorSlot - 30
    constexpr std::uint32_t BitForEditorSlot(std::uint32_t a_editorSlot) {
        return a_editorSlot - 30u;
    }
    // Precondition: a_editorSlot in [30, 61] (else the 1u shift is UB).
    constexpr std::uint32_t MaskForEditorSlot(std::uint32_t a_editorSlot) {
        return 1u << BitForEditorSlot(a_editorSlot);
    }

    inline constexpr std::uint32_t kBitHead    = BitForEditorSlot(30);
    inline constexpr std::uint32_t kBitHair    = BitForEditorSlot(31);  // helmet
    inline constexpr std::uint32_t kBitBody    = BitForEditorSlot(32);
    inline constexpr std::uint32_t kBitHands   = BitForEditorSlot(33);
    inline constexpr std::uint32_t kBitAmulet  = BitForEditorSlot(35);
    inline constexpr std::uint32_t kBitRing    = BitForEditorSlot(36);
    inline constexpr std::uint32_t kBitFeet    = BitForEditorSlot(37);
    inline constexpr std::uint32_t kBitShield  = BitForEditorSlot(39);
    inline constexpr std::uint32_t kBitCirclet = BitForEditorSlot(42);
    inline constexpr std::uint32_t kBitCloak   = BitForEditorSlot(46);

    [[nodiscard]] constexpr std::uint32_t PrimaryBitFor(std::uint32_t a_slotMask) {
        if (a_slotMask == 0) {
            return 0;
        }
        if ((a_slotMask & (1u << kBitBody)) != 0) {
            return kBitBody;
        }
        return static_cast<std::uint32_t>(std::countr_zero(a_slotMask));
    }

    // The engine's two gore slots: 50 holds the severed head a corpse is given and 51 is the flag that puts it there
    inline constexpr std::uint32_t kBitDecapHead   = BitForEditorSlot(50);
    inline constexpr std::uint32_t kBitDecapitate  = BitForEditorSlot(51);

    inline constexpr std::uint32_t kBitGenitals    = BitForEditorSlot(52);

    // The three slots OBody uses to decide whether an actor is clothed for
    // ORefit: body, primary chest, and secondary chest.
    inline constexpr std::uint32_t kORefitTorsoMask =
        MaskForEditorSlot(32) | MaskForEditorSlot(46) | MaskForEditorSlot(56);

    // Every slot a piece of headgear can sit on: head, hair, circlet and ears, the four a helmet ARMO routinely
    // declares
    inline constexpr std::uint32_t kHeadgearSlotMask =
        MaskForEditorSlot(30) | MaskForEditorSlot(31) | MaskForEditorSlot(42) |
        MaskForEditorSlot(43);

    // Whether importing a preset should hide what the character is really wearing on one slot
    constexpr bool ImportHidesWornSlot(std::uint32_t a_bit, bool a_worn,
                                       bool a_presetNamesIt) {
        (void)a_bit;
        return a_worn && !a_presetNamesIt;
    }

    // Body armor meshes CONTAIN the body: hiding these means re-applying the
    // race skin's per-slot ARMA, not culling a node.
    inline constexpr std::uint32_t kBodySkinMask =
        MaskForEditorSlot(32) | MaskForEditorSlot(33) | MaskForEditorSlot(37);

    // The player first-person biped renders torso/arms, hands/forearms and a shield
    inline constexpr std::uint32_t kFirstPersonArmorMask =
        MaskForEditorSlot(32) | MaskForEditorSlot(33) |
        MaskForEditorSlot(34) | MaskForEditorSlot(39);

    enum class HairMode : std::uint8_t { kAuto = 0, kShow = 1, kHide = 2 };

    // The only two worn-mask bits engine function 24220 reads
    inline constexpr std::uint32_t kHeadPartMask =
        MaskForEditorSlot(30) | MaskForEditorSlot(31);

    constexpr std::uint32_t DropGhostHeadPartBits(std::uint32_t a_mask,
                                                  std::uint32_t a_ghostMask) {
        return a_mask & ~(a_ghostMask & kHeadPartMask);
    }
    // real=0x108E (head-family gear including the ghost on 31), ghost on 31
    // only: the hair bit falls and everything else stands.
    static_assert(DropGhostHeadPartBits(0x0000108Eu, MaskForEditorSlot(31)) ==
                  0x0000108Cu);
    // A ghost outside the head family (feet, 37) must change nothing.
    static_assert(DropGhostHeadPartBits(0x0000108Eu, MaskForEditorSlot(37)) ==
                  0x0000108Eu);
    // No ghosts, no change.
    static_assert(DropGhostHeadPartBits(0x0000108Eu, 0u) == 0x0000108Eu);

    // A drawing piece on slot 30 owns the hair hide on 31, and the entry carrying its clone is not the entry the hide
    // is read from
    constexpr std::uint32_t VouchedHeadCoverage(std::uint32_t a_entryDraws) {
        const std::uint32_t group = a_entryDraws & kHeadgearSlotMask;
        return (group & MaskForEditorSlot(30)) ? (group | MaskForEditorSlot(31))
                                               : group;
    }
    // The style's clone draws on entry 30, nothing draws on 31, and the hair
    // hide stands.
    static_assert(VouchedHeadCoverage(MaskForEditorSlot(30)) ==
                  (MaskForEditorSlot(30) | MaskForEditorSlot(31)));
    // A circlet drawing on its own vouches for nothing.
    static_assert(VouchedHeadCoverage(MaskForEditorSlot(42)) == MaskForEditorSlot(42));
    // The other direction is not the mirror case.
    static_assert(VouchedHeadCoverage(MaskForEditorSlot(31)) == MaskForEditorSlot(31));
    // Nothing drawing on the head family vouches for nothing.
    static_assert(VouchedHeadCoverage(0u) == 0u);
    // And nothing outside the headgear group survives the narrowing.
    static_assert((VouchedHeadCoverage(MaskForEditorSlot(30) | MaskForEditorSlot(32)) &
                   MaskForEditorSlot(32)) == 0u);

    constexpr std::uint32_t RenderedWornMask(std::uint32_t a_real, std::uint32_t a_hidden,
                                             std::uint32_t a_styled) {
        return (a_real & ~a_hidden) | a_styled;
    }

    // What to answer the engine while Apparel Preview owns the look
    constexpr std::uint32_t PreviewStandDownMask(std::uint32_t a_real,
                                                 std::uint32_t a_hidden) {
        return RenderedWornMask(a_real, a_hidden, 0u);
    }

    template <class ArmaPtr>
    [[nodiscard]] constexpr std::uint32_t StagedCoverageOf(const ArmaPtr* a_staged,
                                                          std::uint32_t   a_slots,
                                                          const ArmaPtr*  a_own,
                                                          std::uint32_t   a_ownCount) {
        if (!a_staged || !a_own) {
            return 0;
        }
        std::uint32_t       covered = 0;
        const std::uint32_t slots   = a_slots < 32u ? a_slots : 32u;
        for (std::uint32_t b = 0; b < slots; ++b) {
            const ArmaPtr staged = a_staged[b];
            if (!staged) {
                continue;
            }
            for (std::uint32_t i = 0; i < a_ownCount; ++i) {
                if (a_own[i] == staged) {  // a null own entry never equals a staged one
                    covered |= (1u << b);
                    break;
                }
            }
        }
        return covered;
    }

    template <class ArmaPtr, class ArmoPtr>
    [[nodiscard]] inline bool SharesAnyArmature(ArmoPtr a_lhs, ArmoPtr a_rhs) {
        if (!a_lhs || !a_rhs) {
            return false;
        }
        if (a_lhs == a_rhs) {
            return true;  // the same record shares every armature with itself
        }
        for (ArmaPtr l : a_lhs->armorAddons) {
            if (!l) {
                continue;
            }
            for (ArmaPtr r : a_rhs->armorAddons) {
                if (l == r) {
                    return true;
                }
            }
        }
        return false;
    }

    // The groin is decided by what is worn, not by what is seen, and transmog is the gap between the two
    constexpr std::uint32_t GenitalDisplacementCull(std::uint32_t a_styledCoverage,
                                                   bool          a_bodyGearWorn,
                                                   bool          a_genitalObjectPresent) {
        if (a_bodyGearWorn) {
            return 0;  // TNG read a real piece and answered off it; do not argue
        }
        if (!a_genitalObjectPresent) {
            return 0;  // nothing on 52 to cull, so nothing to say
        }
        if ((a_styledCoverage & MaskForEditorSlot(32)) == 0) {
            return 0;  // no body style, so the actor looks as bare as it is
        }
        return MaskForEditorSlot(52);
    }

    constexpr std::uint32_t HeadDisplacementCull(std::uint32_t a_styledCoverage,
                                                 std::uint32_t a_wornStagedCov,
                                                 std::uint32_t a_wornDeclaredCov,
                                                 bool          a_sharesArmature) {
        // Guard 1, one direction only
        if ((a_styledCoverage & MaskForEditorSlot(30)) == 0) {
            return 0;
        }

        // Guard 2, the enchanted-variant collision
        if (a_sharesArmature) {
            return 0;
        }

        // Guard 3, the hooded robe
        if ((a_wornDeclaredCov & ~kHeadgearSlotMask) != 0) {
            return 0;
        }

        return a_wornStagedCov & kHeadgearSlotMask & ~a_styledCoverage;
    }

    // Force the hair head part on or off, per the outfit's HairMode
    constexpr std::uint32_t ApplyHairMode(std::uint32_t a_mask, HairMode a_mode) {
        switch (a_mode) {
            case HairMode::kShow:
                return a_mask & ~MaskForEditorSlot(31);
            case HairMode::kHide:
                return a_mask | MaskForEditorSlot(31);
            default:
                return a_mask;
        }
    }

    // Styling and hiding are separate policies
    inline constexpr std::uint32_t kNeverStyleMask = 0;
    inline constexpr std::uint32_t kNeverHideMask  = MaskForEditorSlot(39);

    // Most armor styles may render without real gear in that slot
    constexpr bool StyleRequiresWornItem(std::uint32_t a_bit) {
        return a_bit == kBitShield;
    }

    // Whether a shield style may render with no real shield underneath
    constexpr bool ShieldStyleMayConjure(bool a_shieldObjectFree, bool a_previewing) {
        return a_shieldObjectFree && a_previewing;
    }

    // a_requireWornEverywhere is [General] bRequireWornForStyles: a style only dresses an actor already wearing
    // something under it
    constexpr bool CanApplyStyleBit(std::uint32_t a_bit, std::uint32_t a_realWornMask,
                                    std::uint32_t a_styleCoverage,
                                    bool a_requireWornEverywhere = false,
                                    bool a_shieldConjurable      = false,
                                    bool a_previewing            = false) {
        if (StyleRequiresWornItem(a_bit) && ((a_realWornMask >> a_bit) & 1u) == 0 &&
            !a_shieldConjurable) {
            return false;
        }
        if (!a_requireWornEverywhere || a_previewing) {
            return true;
        }
        return (a_realWornMask & a_styleCoverage) != 0;
    }

    // The Presets note as numbers: how many pieces of a staged look the pass can stage, and how many of those draw in
    // the fitting room only, because the worn rule stands down for the preview
    struct PreviewOnlyTally {
        std::uint32_t pieces{ 0 };
        std::uint32_t bare{ 0 };
    };

    constexpr PreviewOnlyTally TallyPreviewOnly(std::uint32_t                  a_styleMask,
                                                std::span<const std::uint32_t> a_coverage,
                                                std::uint32_t                  a_realWornMask,
                                                bool a_requireWornEverywhere,
                                                bool a_shieldConjurable) {
        PreviewOnlyTally tally;
        const auto       bits =
            a_coverage.size() < 32 ? static_cast<std::uint32_t>(a_coverage.size()) : 32u;
        for (std::uint32_t bit = 0; bit < bits; ++bit) {
            if (((a_styleMask >> bit) & 1u) == 0 || a_coverage[bit] == 0) {
                continue;
            }
            ++tally.pieces;
            const bool here = CanApplyStyleBit(bit, a_realWornMask, a_coverage[bit],
                                               a_requireWornEverywhere, a_shieldConjurable,
                                               /*previewing*/ true);
            // Outside, nobody is looking and nothing conjures a shield.
            const bool outside = CanApplyStyleBit(bit, a_realWornMask, a_coverage[bit],
                                                  a_requireWornEverywhere, false, false);
            if (here && !outside) {
                ++tally.bare;
            }
        }
        return tally;
    }

    // Restore only slots hidden by the pass or covered by a style that actually passed its actor-specific gate
    constexpr std::uint32_t PostPassArmorRestoreMask(
        std::uint32_t a_hideMask, std::uint32_t a_appliedStyleCoverage) {
        return a_hideMask | a_appliedStyleCoverage;
    }

    // A body-class hide must restage naked skin separately on the 1P biped
    constexpr std::uint32_t FirstPersonBodySkinHideMask(
        std::uint32_t a_hiddenBodySkinMask) {
        return a_hiddenBodySkinMask & kFirstPersonArmorMask;
    }

    // Keep objects[].item honest only for first-person-visible objects touched by the pass
    constexpr std::uint32_t FirstPersonArmorRestoreMask(
        std::uint32_t a_hideMask, std::uint32_t a_appliedStyleCoverage) {
        return PostPassArmorRestoreMask(a_hideMask, a_appliedStyleCoverage) &
               kFirstPersonArmorMask;
    }

    // Precondition for both: a_bit < 32 (else the mask shift is UB).
    constexpr bool IsBodySkinBit(std::uint32_t a_bit) { return (kBodySkinMask >> a_bit) & 1u; }
    constexpr bool IsHeadPartBit(std::uint32_t a_bit) { return (kHeadPartMask >> a_bit) & 1u; }
}  // namespace OS
