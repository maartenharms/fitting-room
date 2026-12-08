#pragma once

#include "Outfit.h"  // ShapeInfo, Outfit, DyeChannel, DyeSkipReason

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace OS {
    enum class HeadGroup : std::uint8_t {
        kNone = 0,
        // The hair: its own colour first, then every non-strand shape the hair
        // contributes. One tile for everything about the hair.
        kHair,
        // Horns, ears, and anything else authored at a head-part type the engine
        // never named. One tile however many slots the load order invented.
        kExtras,
    };

    // One swatch on a tile
    struct DyeStripe {
        // What this stripe paints, which is not always its tile's target.
        DyeTarget     target{ DyeTarget::kArmour };
        // kHeadPart stripes only: the slot and the part whose shape this is.
        std::uint32_t headSlot{ 0 };
        StyleRefKey   headPart;
        // The channel is scoped to the stripe's own key, not to the tile
        DyeChannelId  channel{ DyeChannelId::kPrimary };
        std::string   label;
        DyeChannel    colour;                          // .set false = no dye
        bool          dyeable{ false };
        DyeSkipReason reason{ DyeSkipReason::kNone };  // why not, when !dyeable
        bool          reflective{ false };
    };

    // One tile: a slot's, a weapon class-and-hand's, or hair's
    struct DyeTile {
        DyeTarget              target{ DyeTarget::kArmour };
        std::uint32_t          bit{ 0 };                       // kArmour only
        WeaponClass            weaponClass{ WeaponClass::Sword };  // kWeapon only
        WeaponHand             weaponHand{ WeaponHand::Both };     // kWeapon only
        HeadGroup              headGroup{ HeadGroup::kNone };
        bool                   handSplit{ false };
        std::size_t            shapeCount{ 0 };  // Every shape, body included
        std::vector<DyeStripe> stripes;
    };

    // Pure: no engine types and no ImGui, so this compiles into a test
    // executable and the include rules are provable without a rendering context.
    namespace DyeGrid {
        // Every slot worth a tile, in slot bit order
        [[nodiscard]] std::vector<DyeTile> Build(const std::vector<ShapeInfo>& a_shapes,
                                                 const Outfit&                 a_staged,
                                                 bool a_advancedEye = false);

        [[nodiscard]] inline std::array<bool, kDyeChannelCount> ReflectiveMask(
            const DyeTile& a_tile) {
            std::array<bool, kDyeChannelCount> mask{};
            for (const auto& st : a_tile.stripes) {
                const auto c = static_cast<std::size_t>(st.channel);
                if (c < mask.size()) {
                    mask[c] = st.reflective;
                }
            }
            return mask;
        }
    }  // namespace DyeGrid
}  // namespace OS
