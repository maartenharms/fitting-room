// Pure-logic tests for the weapon-class mappings (weapon + quiver transmog,
// stage 1). No engine, no RE:: types.
#include "WeaponPreview.h"
#include "WeaponSlots.h"

#include <cstddef>
#include <cstdio>
#include <optional>
#include <string_view>

static int g_failures = 0;
#define CHECK(expr)                                                     \
    do {                                                                \
        if (!(expr)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            ++g_failures;                                               \
        }                                                               \
    } while (0)

int main() {
    using namespace OS;
    {  // ---- rebuilding a visual-only weapon ------------------------------
        CHECK(IsUnambiguousVisualWeaponSlot(33));  // sword
        CHECK(IsUnambiguousVisualWeaponSlot(34));  // dagger
        CHECK(IsUnambiguousVisualWeaponSlot(35));  // war axe
        CHECK(IsUnambiguousVisualWeaponSlot(36));  // mace
        CHECK(IsUnambiguousVisualWeaponSlot(37));  // greatsword / battleaxe
        CHECK(IsUnambiguousVisualWeaponSlot(38));  // bow
        CHECK(IsUnambiguousVisualWeaponSlot(39));  // staff
        CHECK(IsUnambiguousVisualWeaponSlot(40));  // crossbow

        CHECK(!IsUnambiguousVisualWeaponSlot(41));
        CHECK(!IsUnambiguousVisualWeaponSlot(32));
        CHECK(!IsUnambiguousVisualWeaponSlot(9));
        CHECK(!IsUnambiguousVisualWeaponSlot(0));
    }

    {  // The part-loader's biped slot is a hand discriminator.
        CHECK(IsOffHandWeaponBipedSlot(9));   // vanilla humanoid shield/off-hand slot
        CHECK(IsOffHandWeaponBipedSlot(31));  // any race-configured editor slot
        CHECK(!IsOffHandWeaponBipedSlot(32));
        CHECK(IsMainHandWeaponBipedSlot(32));
        CHECK(IsMainHandWeaponBipedSlot(40));
        CHECK(!IsMainHandWeaponBipedSlot(9));
        CHECK(!IsMainHandWeaponBipedSlot(41));  // quiver has no hand
        CHECK(IsWeaponOrQuiverBipedSlot(0));
        CHECK(IsWeaponOrQuiverBipedSlot(41));
        CHECK(!IsWeaponOrQuiverBipedSlot(42));
    }

    {  // kWeaponClassCount matches the enum's 11 styleable classes
        CHECK(kWeaponClassCount == 11);
        CHECK(kWeaponHandCount == 3);
    }

    {  // Only one-handed classes expose overrides; biped slot selects hand.
        CHECK(SupportsHandOverrides(WeaponClass::Sword));
        CHECK(SupportsHandOverrides(WeaponClass::Dagger));
        CHECK(SupportsHandOverrides(WeaponClass::WarAxe));
        CHECK(SupportsHandOverrides(WeaponClass::Mace));
        CHECK(SupportsHandOverrides(WeaponClass::Staff));
        CHECK(!SupportsHandOverrides(WeaponClass::Bow));
        CHECK(!SupportsHandOverrides(WeaponClass::Greatsword));
        CHECK(HandForBipedSlot(WeaponClass::Sword, 33) == WeaponHand::Right);
        CHECK(HandForBipedSlot(WeaponClass::Sword, 9) == WeaponHand::Left);
        CHECK(HandForBipedSlot(WeaponClass::Bow, 38) == WeaponHand::Both);
        CHECK(std::string_view(HandJsonName(WeaponHand::Right)) == "right");
        CHECK(HandFromJsonName("") == WeaponHand::Both);
        CHECK(HandFromJsonName("left") == WeaponHand::Left);
        CHECK(!HandFromJsonName("wrong"));
    }

    {  // A forced model reattach must restore either equipped hand to its
        CHECK(DrawnWeaponRepairFor(false, false) ==
              DrawnWeaponRepair::None);
        CHECK(DrawnWeaponRepairFor(false, true) ==
              DrawnWeaponRepair::None);
        CHECK(DrawnWeaponRepairFor(true, false) ==
              DrawnWeaponRepair::ReparentRight);
        CHECK(DrawnWeaponRepairFor(true, true) ==
              DrawnWeaponRepair::ReparentLeftClone);

        CHECK(OffHandCloneNeedsHandReparent(true, "WeaponSwordLeft"));
        CHECK(OffHandCloneNeedsHandReparent(true, ""));
        CHECK(!OffHandCloneNeedsHandReparent(true, "SHIELD"));
        CHECK(!OffHandCloneNeedsHandReparent(false, "WeaponSwordLeft"));

        CHECK(PreserveDrawnWeaponPlacement(false, "WEAPON"));
        CHECK(PreserveDrawnWeaponPlacement(false, "SHIELD"));  // drawn bow
        CHECK(!PreserveDrawnWeaponPlacement(false, "WeaponSword"));
        CHECK(!PreserveDrawnWeaponPlacement(false, "WeaponSwordLeft"));
        CHECK(PreserveDrawnWeaponPlacement(true, "WeaponSword"));
    }

    {  // The compact row X: an explicit per-hand value first falls back to
       // Both; inherited/legacy rows clear to the real weapon for that scope.
        CHECK(ClearWeaponHandActionFor(WeaponHand::Both, false) ==
              WeaponHandClearAction::UseRealWeapon);
        CHECK(ClearWeaponHandActionFor(WeaponHand::Right, false) ==
              WeaponHandClearAction::UseRealWeapon);
        CHECK(ClearWeaponHandActionFor(WeaponHand::Left, true) ==
              WeaponHandClearAction::InheritBoth);
    }

    {  // ClassFromAnimType: engine WEAPON_TYPE table, animType 1..9
        CHECK(ClassFromAnimType(1) == WeaponClass::Sword);
        CHECK(ClassFromAnimType(2) == WeaponClass::Dagger);
        CHECK(ClassFromAnimType(3) == WeaponClass::WarAxe);
        CHECK(ClassFromAnimType(4) == WeaponClass::Mace);
        CHECK(ClassFromAnimType(5) == WeaponClass::Greatsword);
        CHECK(ClassFromAnimType(6) == WeaponClass::BattleaxeWarhammer);
        CHECK(ClassFromAnimType(7) == WeaponClass::Bow);
        CHECK(ClassFromAnimType(8) == WeaponClass::Staff);
        CHECK(ClassFromAnimType(9) == WeaponClass::Crossbow);
    }

    {
        CHECK(ClassFromAnimType(0) == std::nullopt);
        CHECK(ClassFromAnimType(10) == std::nullopt);
        CHECK(ClassFromAnimType(255) == std::nullopt);
    }

    {  // ClassForAmmo splits arrows/bolts on the AMMO kNonBolt flag
        CHECK(ClassForAmmo(true) == WeaponClass::Bolts);
        CHECK(ClassForAmmo(false) == WeaponClass::Arrows);
    }

    {  // ClassJsonName / ClassFromJsonName round-trip all 11 classes;
       // unknown strings return nullopt
        constexpr WeaponClass kAll[kWeaponClassCount] = {
            WeaponClass::Sword,   WeaponClass::Dagger,     WeaponClass::WarAxe,
            WeaponClass::Mace,    WeaponClass::Greatsword, WeaponClass::BattleaxeWarhammer,
            WeaponClass::Bow,     WeaponClass::Crossbow,   WeaponClass::Staff,
            WeaponClass::Arrows,  WeaponClass::Bolts,
        };
        constexpr const char* kNames[kWeaponClassCount] = {
            "sword", "dagger", "waraxe", "mace", "greatsword", "battleaxe",
            "bow",   "crossbow", "staff", "arrows", "bolts",
        };
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            CHECK(std::string_view(ClassJsonName(kAll[i])) == kNames[i]);
            const auto roundTrip = ClassFromJsonName(kNames[i]);
            CHECK(roundTrip.has_value());
            CHECK(roundTrip.has_value() && *roundTrip == kAll[i]);
        }
        CHECK(ClassFromJsonName("shield") == std::nullopt);
        CHECK(ClassFromJsonName("") == std::nullopt);
        CHECK(ClassFromJsonName("Sword") == std::nullopt);  // case-sensitive, no fuzzy match
    }

    {  // BipedSlotForClass: sword..crossbow at 33..40, greatsword/battleaxe
       // share slot 37, arrows/bolts share the quiver slot 41
        CHECK(BipedSlotForClass(WeaponClass::Sword) == 33);
        CHECK(BipedSlotForClass(WeaponClass::Dagger) == 34);
        CHECK(BipedSlotForClass(WeaponClass::WarAxe) == 35);
        CHECK(BipedSlotForClass(WeaponClass::Mace) == 36);
        CHECK(BipedSlotForClass(WeaponClass::Greatsword) == 37);
        CHECK(BipedSlotForClass(WeaponClass::BattleaxeWarhammer) == 37);
        CHECK(BipedSlotForClass(WeaponClass::Bow) == 38);
        CHECK(BipedSlotForClass(WeaponClass::Crossbow) == 40);
        CHECK(BipedSlotForClass(WeaponClass::Staff) == 39);
        CHECK(BipedSlotForClass(WeaponClass::Arrows) == 41);
        CHECK(BipedSlotForClass(WeaponClass::Bolts) == 41);
    }

    {  // BipedSlotForClass: every class lands in the weapon/quiver range 33..41
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto slot = BipedSlotForClass(static_cast<WeaponClass>(i));
            CHECK(slot >= 33 && slot <= 41);
        }
    }

    {  // ClassLabelKey: one non-empty translation key per class, no collisions
        std::string_view seen[kWeaponClassCount];
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto c = static_cast<WeaponClass>(i);
            seen[i]      = ClassLabelKey(c);
            CHECK(!seen[i].empty());
        }
        CHECK(std::string_view(ClassLabelKey(WeaponClass::Sword)) == "$MFR_WSlot_Sword");
        CHECK(std::string_view(ClassLabelKey(WeaponClass::Bolts)) == "$MFR_WSlot_Bolts");
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            for (std::size_t j = i + 1; j < kWeaponClassCount; ++j) {
                CHECK(seen[i] != seen[j]);
            }
        }
    }

    {  // Which biped slots a hand owns, for finding that hand's parent node.
        CHECK(WeaponBipedSlotOwnedBy(32, WeaponHand::Right));
        CHECK(WeaponBipedSlotOwnedBy(40, WeaponHand::Right));
        CHECK(!WeaponBipedSlotOwnedBy(31, WeaponHand::Right));

        CHECK(WeaponBipedSlotOwnedBy(31, WeaponHand::Left));
        CHECK(!WeaponBipedSlotOwnedBy(32, WeaponHand::Left));
        CHECK(!WeaponBipedSlotOwnedBy(40, WeaponHand::Left));

        // Both accepts either, which is what an outfit written before per-hand
        // overrides existed means by it.
        CHECK(WeaponBipedSlotOwnedBy(31, WeaponHand::Both));
        CHECK(WeaponBipedSlotOwnedBy(32, WeaponHand::Both));

        // The quiver is nobody's hand, on any of the three.
        CHECK(!WeaponBipedSlotOwnedBy(41, WeaponHand::Right));
        CHECK(!WeaponBipedSlotOwnedBy(41, WeaponHand::Left));
        CHECK(!WeaponBipedSlotOwnedBy(41, WeaponHand::Both));

        // And it agrees with the two predicates it is built from, across the
        // whole weapon/quiver range, so the boundary lives in one place.
        for (std::uint32_t s = 0; s <= 41; ++s) {
            CHECK(WeaponBipedSlotOwnedBy(s, WeaponHand::Left) ==
                  IsOffHandWeaponBipedSlot(s));
            CHECK(WeaponBipedSlotOwnedBy(s, WeaponHand::Right) ==
                  IsMainHandWeaponBipedSlot(s));
        }
    }

    {  // Where to look for the node a weapon hangs on, and in what order.
        CHECK(WeaponNodeSearchFor(WeaponHand::Both).tryClassSlot);
        CHECK(WeaponNodeSearchFor(WeaponHand::Both).tryOffHand);

        // A named hand looks in exactly one place, or a dual-wield pair could
        // not be told apart at all.
        CHECK(WeaponNodeSearchFor(WeaponHand::Right).tryClassSlot);
        CHECK(!WeaponNodeSearchFor(WeaponHand::Right).tryOffHand);
        CHECK(!WeaponNodeSearchFor(WeaponHand::Left).tryClassSlot);
        CHECK(WeaponNodeSearchFor(WeaponHand::Left).tryOffHand);

        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto c    = static_cast<WeaponClass>(i);
            const auto slot = BipedSlotForClass(c);
            CHECK(!IsOffHandWeaponBipedSlot(slot));
            const bool ammo = c == WeaponClass::Arrows || c == WeaponClass::Bolts;
            CHECK(ammo ? (slot == 41) : IsMainHandWeaponBipedSlot(slot));
        }
    }

    {  // WeaponPreview::ShouldShow - whether to hang a weapon the character
        namespace WP = OS::WeaponPreview;
        using D      = WP::Decline;
        const auto sword = BipedSlotForClass(WeaponClass::Sword);   // 33
        const auto quiver = BipedSlotForClass(WeaponClass::Arrows);  // 41

        // The case the feature exists for: a sword class with an empty hand.
        CHECK(WP::ShouldShow(true, true, sword, false, false) == D::kNone);

        CHECK(WP::ShouldShow(true, true, quiver, false, false) == D::kNone);

        CHECK(WP::ShouldShow(true, true, sword, true, false) == D::kSlotOccupied);

        // No actor, or no biped built yet, is not a preview.
        CHECK(WP::ShouldShow(false, true, sword, false, false) == D::kNoActor);
        // Nothing picked is not a preview either.
        CHECK(WP::ShouldShow(true, false, sword, false, false) == D::kNoStyle);

        CHECK(WP::ShouldShow(true, true, 0u, false, false) == D::kBadClass);
        CHECK(WP::ShouldShow(true, true, BipedSlotForClass(WeaponClass::kTotal),
                             false, false) == D::kBadClass);
        // Nor anywhere else outside the weapon range.
        CHECK(WP::ShouldShow(true, true, 12u, false, false) == D::kBadClass);
        CHECK(WP::ShouldShow(true, true, 31u, false, false) == D::kBadClass);
        CHECK(WP::ShouldShow(true, true, 42u, false, false) == D::kBadClass);
        CHECK(WP::ShouldShow(true, true, 32u, false, false) == D::kBadClass);

        CHECK(WP::ShouldShow(true, true, sword, false, true) == D::kAlreadyShowing);

        CHECK(WP::ShouldShow(true, true, sword, false, false) == D::kNone);

        CHECK(WP::ShouldShow(true, true, sword, true, true) == D::kSlotOccupied);

        CHECK(WP::ShouldShow(true, true, sword, true, false) == D::kSlotOccupied);

        {  // MayDisplaceWorn: the only door through which this module touches
            CHECK(WP::MayDisplaceWorn(true, true, sword));

            CHECK(!WP::MayDisplaceWorn(false, true, sword));   // not theirs
            CHECK(!WP::MayDisplaceWorn(true, false, sword));   // not a weapon
            CHECK(!WP::MayDisplaceWorn(false, false, sword));

            // The quiver is displaceable - it is a thing the player carries.
            CHECK(WP::MayDisplaceWorn(true, true, quiver));
            // Never the body, the head, or the off-hand domain.
            CHECK(!WP::MayDisplaceWorn(true, true, 32u));
            CHECK(!WP::MayDisplaceWorn(true, true, 0u));
            CHECK(!WP::MayDisplaceWorn(true, true, 9u));

            // Every real class is displaceable, quiver included: the piece to
            // hide is whatever the player is carrying, and ammo counts.
            for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
                const auto c = static_cast<WeaponClass>(i);
                CHECK(WP::MayDisplaceWorn(true, true, BipedSlotForClass(c)));
            }
        }

        {  // The drawn reading that decides where the player's own weapon goes
            CHECK(PreserveDrawnWeaponPlacement(true, "WeaponSword"));   // state wins
            CHECK(PreserveDrawnWeaponPlacement(false, "WEAPON"));       // node wins
            CHECK(PreserveDrawnWeaponPlacement(false, "SHIELD"));       // drawn bow
            CHECK(!PreserveDrawnWeaponPlacement(false, "WeaponSword")); // truly sheathed
            CHECK(!PreserveDrawnWeaponPlacement(false, ""));            // nothing attached
        }

        // Every reason has a sentence; a decline that logs "?" is a decline
        // nobody can act on.
        for (const auto d : { D::kNone, D::kNoActor, D::kNoStyle, D::kBadClass,
                              D::kIsAmmo, D::kSlotOccupied, D::kAlreadyShowing }) {
            CHECK(std::string_view(WP::Why(d)) != "?");
            CHECK(!std::string_view(WP::Why(d)).empty());
        }

        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto c    = static_cast<WeaponClass>(i);
            CHECK(WP::ShouldShow(true, true, BipedSlotForClass(c), false,
                                 false) == D::kNone);
        }
    }

    if (g_failures == 0) {
        std::printf("all WeaponSlots tests passed\n");
    }
    return g_failures;
}
