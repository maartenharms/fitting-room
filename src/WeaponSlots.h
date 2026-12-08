#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace OS {
    enum class WeaponClass : std::uint8_t {
        Sword,
        Dagger,
        WarAxe,
        Mace,
        Greatsword,
        BattleaxeWarhammer,
        Bow,
        Crossbow,
        Staff,
        Arrows,
        Bolts,
        kTotal,
    };

    inline constexpr std::size_t kWeaponClassCount = static_cast<std::size_t>(WeaponClass::kTotal);

    // kBoth is the legacy per-class value and remains the fallback for every outfit written before per-hand overrides
    // existed
    enum class WeaponHand : std::uint8_t {
        Both = 0,
        Right = 1,
        Left = 2,
        kTotal,
    };

    inline constexpr std::size_t kWeaponHandCount =
        static_cast<std::size_t>(WeaponHand::kTotal);

    // Keeps the per-hand editor affordance within the narrow slots panel: the row's existing X owns both meanings
    // instead of adding a side button beside the hand stepper
    enum class WeaponHandClearAction : std::uint8_t {
        UseRealWeapon,
        InheritBoth,
    };

    [[nodiscard]] constexpr WeaponHandClearAction ClearWeaponHandActionFor(
        WeaponHand a_hand, bool a_hasExplicitOverride) {
        return a_hand != WeaponHand::Both && a_hasExplicitOverride
                   ? WeaponHandClearAction::InheritBoth
                   : WeaponHandClearAction::UseRealWeapon;
    }

    [[nodiscard]] constexpr bool SupportsHandOverrides(WeaponClass a_class) {
        switch (a_class) {
            case WeaponClass::Sword:
            case WeaponClass::Dagger:
            case WeaponClass::WarAxe:
            case WeaponClass::Mace:
            case WeaponClass::Staff:
                return true;
            case WeaponClass::Greatsword:
            case WeaponClass::BattleaxeWarhammer:
            case WeaponClass::Bow:
            case WeaponClass::Crossbow:
            case WeaponClass::Arrows:
            case WeaponClass::Bolts:
            case WeaponClass::kTotal:
                return false;
        }
        return false;
    }

    [[nodiscard]] constexpr const char* HandJsonName(WeaponHand a_hand) {
        switch (a_hand) {
            case WeaponHand::Both: return "both";
            case WeaponHand::Right: return "right";
            case WeaponHand::Left: return "left";
            case WeaponHand::kTotal: break;
        }
        return "";
    }

    [[nodiscard]] constexpr std::optional<WeaponHand> HandFromJsonName(
        std::string_view a_name) {
        if (a_name.empty() || a_name == "both") {
            return WeaponHand::Both;
        }
        if (a_name == "right") {
            return WeaponHand::Right;
        }
        if (a_name == "left") {
            return WeaponHand::Left;
        }
        return std::nullopt;
    }

    // Engine WEAPON_TYPE (animType) -> styleable class. animType 0
    // (hand-to-hand) and anything >= 10 are not a class this mod styles.
    [[nodiscard]] constexpr std::optional<WeaponClass> ClassFromAnimType(std::uint8_t a_animType) {
        switch (a_animType) {
            case 1: return WeaponClass::Sword;
            case 2: return WeaponClass::Dagger;
            case 3: return WeaponClass::WarAxe;
            case 4: return WeaponClass::Mace;
            case 5: return WeaponClass::Greatsword;
            case 6: return WeaponClass::BattleaxeWarhammer;
            case 7: return WeaponClass::Bow;
            case 8: return WeaponClass::Staff;
            case 9: return WeaponClass::Crossbow;
            default: return std::nullopt;
        }
    }

    // AMMO has no animType; it splits on TESAmmo's kNonBolt flag instead.
    [[nodiscard]] constexpr WeaponClass ClassForAmmo(bool a_isBolt) {
        return a_isBolt ? WeaponClass::Bolts : WeaponClass::Arrows;
    }

    // The BipedAnim slot (32..41) that class's 3D materializes into
    [[nodiscard]] constexpr std::uint32_t BipedSlotForClass(WeaponClass a_class) {
        // No default: an appended class that misses a mapping here is a
        // compiler warning (C4062/-Wswitch), not a silent 0.
        switch (a_class) {
            case WeaponClass::Sword: return 33;
            case WeaponClass::Dagger: return 34;
            case WeaponClass::WarAxe: return 35;
            case WeaponClass::Mace: return 36;
            case WeaponClass::Greatsword: return 37;
            case WeaponClass::BattleaxeWarhammer: return 37;
            case WeaponClass::Bow: return 38;
            case WeaponClass::Staff: return 39;
            case WeaponClass::Crossbow: return 40;
            case WeaponClass::Arrows: return 41;
            case WeaponClass::Bolts: return 41;
            case WeaponClass::kTotal: break;  // sentinel, never a real class
        }
        return 0;  // kTotal (or an out-of-range byte forced into the enum)
    }

    // Actor::AttachWeapon stages the main-hand weapon in its class slot (33..40), but stages the off-hand weapon in the
    // actor race's configured shield/editor slot (normally 9)
    [[nodiscard]] constexpr bool IsOffHandWeaponBipedSlot(
        std::uint32_t a_bipedSlot) {
        return a_bipedSlot < 32;
    }

    [[nodiscard]] constexpr bool IsMainHandWeaponBipedSlot(
        std::uint32_t a_bipedSlot) {
        return a_bipedSlot >= 32 && a_bipedSlot <= 40;
    }

    // The loader's biped slot is a reliable hand signal, including when the
    // exact same WEAP form occupies both hands.
    [[nodiscard]] constexpr WeaponHand HandForBipedSlot(
        WeaponClass a_class, std::uint32_t a_bipedSlot) {
        if (!SupportsHandOverrides(a_class)) {
            return WeaponHand::Both;
        }
        return IsOffHandWeaponBipedSlot(a_bipedSlot)
                   ? WeaponHand::Left
                   : WeaponHand::Right;
    }

    // Actor::AttachWeapon has asymmetric hand behavior
    enum class DrawnWeaponRepair : std::uint8_t {
        None,
        ReparentRight,
        ReparentLeftClone,
    };

    [[nodiscard]] constexpr DrawnWeaponRepair DrawnWeaponRepairFor(
        bool a_drawn, bool a_leftHand) {
        if (!a_drawn) {
            return DrawnWeaponRepair::None;
        }
        return a_leftHand ? DrawnWeaponRepair::ReparentLeftClone
                          : DrawnWeaponRepair::ReparentRight;
    }

    // Shield is Skyrim's left-hand attachment node
    [[nodiscard]] constexpr bool OffHandCloneNeedsHandReparent(
        bool a_preserveDrawn, std::string_view a_parentNodeName) {
        return a_preserveDrawn && a_parentNodeName != "SHIELD";
    }

    [[nodiscard]] constexpr bool PreserveDrawnWeaponPlacement(
        bool a_actorStateDrawn, std::string_view a_parentNodeName) {
        return a_actorStateDrawn || a_parentNodeName == "WEAPON" ||
               a_parentNodeName == "SHIELD";
    }

    [[nodiscard]] constexpr bool IsWeaponOrQuiverBipedSlot(
        std::uint32_t a_bipedSlot) {
        return a_bipedSlot <= 41;
    }

    [[nodiscard]] constexpr bool IsUnambiguousVisualWeaponSlot(
        std::uint32_t a_bipedSlot) {
        return a_bipedSlot >= 33 && a_bipedSlot <= 40;
    }

    // Where to look for the node a weapon of a given hand hangs on
    struct WeaponNodeSearch {
        bool tryClassSlot{ false };  // BipedSlotForClass, the main hand or quiver
        bool tryOffHand{ false };    // scan the shield/editor domain below 32
    };

    [[nodiscard]] constexpr WeaponNodeSearch WeaponNodeSearchFor(WeaponHand a_hand) {
        switch (a_hand) {
            case WeaponHand::Left:
                return { false, true };
            case WeaponHand::Right:
                return { true, false };
            default:
                return { true, true };
        }
    }

    // Does this biped slot hold the weapon in the named hand?
    [[nodiscard]] constexpr bool WeaponBipedSlotOwnedBy(std::uint32_t a_bipedSlot,
                                                        WeaponHand a_hand) {
        switch (a_hand) {
            case WeaponHand::Left:
                return IsOffHandWeaponBipedSlot(a_bipedSlot);
            case WeaponHand::Right:
                return IsMainHandWeaponBipedSlot(a_bipedSlot);
            default:
                return IsOffHandWeaponBipedSlot(a_bipedSlot) ||
                       IsMainHandWeaponBipedSlot(a_bipedSlot);
        }
    }

    [[nodiscard]] constexpr const char* ClassJsonName(WeaponClass a_class) {
        // No default: an appended class that misses a name here is a compiler
        // warning (C4062/-Wswitch), not a silent "".
        switch (a_class) {
            case WeaponClass::Sword: return "sword";
            case WeaponClass::Dagger: return "dagger";
            case WeaponClass::WarAxe: return "waraxe";
            case WeaponClass::Mace: return "mace";
            case WeaponClass::Greatsword: return "greatsword";
            case WeaponClass::BattleaxeWarhammer: return "battleaxe";
            case WeaponClass::Bow: return "bow";
            case WeaponClass::Crossbow: return "crossbow";
            case WeaponClass::Staff: return "staff";
            case WeaponClass::Arrows: return "arrows";
            case WeaponClass::Bolts: return "bolts";
            case WeaponClass::kTotal: break;  // sentinel, never a real class
        }
        return "";  // kTotal (or an out-of-range byte forced into the enum)
    }

    // Case-sensitive reverse lookup of ClassJsonName; unknown strings (a stale/foreign "weapons" entry) come back as
    // nullopt so callers can ignore the entry rather than guess
    [[nodiscard]] constexpr std::optional<WeaponClass> ClassFromJsonName(std::string_view a_name) {
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto c = static_cast<WeaponClass>(i);
            if (a_name == ClassJsonName(c)) {
                return c;
            }
        }
        return std::nullopt;
    }

    // Editor slot-row translation key (FLICK), e.g. "$MFR_WSlot_Sword".
    [[nodiscard]] constexpr const char* ClassLabelKey(WeaponClass a_class) {
        // No default: an appended class that misses a key here is a compiler
        // warning (C4062/-Wswitch), not a silent "".
        switch (a_class) {
            case WeaponClass::Sword: return "$MFR_WSlot_Sword";
            case WeaponClass::Dagger: return "$MFR_WSlot_Dagger";
            case WeaponClass::WarAxe: return "$MFR_WSlot_WarAxe";
            case WeaponClass::Mace: return "$MFR_WSlot_Mace";
            case WeaponClass::Greatsword: return "$MFR_WSlot_Greatsword";
            case WeaponClass::BattleaxeWarhammer: return "$MFR_WSlot_BattleaxeWarhammer";
            case WeaponClass::Bow: return "$MFR_WSlot_Bow";
            case WeaponClass::Crossbow: return "$MFR_WSlot_Crossbow";
            case WeaponClass::Staff: return "$MFR_WSlot_Staff";
            case WeaponClass::Arrows: return "$MFR_WSlot_Arrows";
            case WeaponClass::Bolts: return "$MFR_WSlot_Bolts";
            case WeaponClass::kTotal: break;  // sentinel, never a real class
        }
        return "";  // kTotal (or an out-of-range byte forced into the enum)
    }
}  // namespace OS
