#include "DyeGrid.h"

#include "HeadPartSlotPlan.h"  // IsCustomType: which slot numbers a mod invented

#include <array>
#include <utility>

namespace OS::DyeGrid {
    std::vector<DyeTile> Build(const std::vector<ShapeInfo>& a_shapes,
                               const Outfit& a_staged, bool a_advancedEye) {
        std::vector<DyeTile> out;

        const auto owners = DyeCloneOwnersFromShapes(a_shapes);

        {
            DyeTile hair;
            hair.target    = DyeTarget::kHair;
            hair.headGroup = HeadGroup::kHair;
            DyeStripe only;
            only.target  = DyeTarget::kHair;
            only.channel = static_cast<DyeChannelId>(0);
            only.dyeable = true;
            only.colour.set = a_staged.hairTint.set;
            only.colour.r   = a_staged.hairTint.r;
            only.colour.g   = a_staged.hairTint.g;
            only.colour.b   = a_staged.hairTint.b;
            hair.stripes.push_back(std::move(only));
            out.push_back(std::move(hair));
        }
        const std::size_t hairTileAt = out.size() - 1;

        {
            DyeTile eyes;
            eyes.target = DyeTarget::kEyes;
            DyeStripe iris;
            iris.target     = DyeTarget::kEyes;
            iris.channel    = static_cast<DyeChannelId>(0);
            iris.dyeable    = true;
            iris.colour.set = a_staged.eyeTint.set;
            iris.colour.r   = a_staged.eyeTint.r;
            iris.colour.g   = a_staged.eyeTint.g;
            iris.colour.b   = a_staged.eyeTint.b;
            eyes.stripes.push_back(std::move(iris));
            DyeStripe sclera;
            sclera.target     = DyeTarget::kEyes;
            sclera.channel    = static_cast<DyeChannelId>(1);
            const bool secondPaints =
                a_advancedEye && a_staged.eyeTint2.set && a_staged.eyeTint.set;
            sclera.dyeable          = !secondPaints;
            sclera.reason = secondPaints ? DyeSkipReason::kEyeSecondColour
                                         : DyeSkipReason::kNone;
            sclera.colour.set = a_staged.scleraTint.set;
            sclera.colour.r   = a_staged.scleraTint.r;
            sclera.colour.g   = a_staged.scleraTint.g;
            sclera.colour.b   = a_staged.scleraTint.b;
            eyes.stripes.push_back(std::move(sclera));
            if (a_advancedEye) {
                DyeStripe second;
                second.target  = DyeTarget::kEyes;
                second.channel = static_cast<DyeChannelId>(2);
                second.dyeable    = a_staged.eyeTint.set;
                second.reason     = a_staged.eyeTint.set ? DyeSkipReason::kNone
                                                         : DyeSkipReason::kEyeNeedsIris;
                second.colour.set = a_staged.eyeTint2.set;
                second.colour.r   = a_staged.eyeTint2.r;
                second.colour.g   = a_staged.eyeTint2.g;
                second.colour.b   = a_staged.eyeTint2.b;
                eyes.stripes.push_back(std::move(second));
            }
            out.push_back(std::move(eyes));
        }

        {
            DyeTile extras;
            extras.target    = DyeTarget::kHeadPart;
            extras.headGroup = HeadGroup::kExtras;

            for (const auto& sh : a_shapes) {
                if (sh.target != DyeTarget::kHeadPart) {
                    continue;
                }
                if (!DyeShapeEarnsAStripe(sh.reason)) {
                    continue;
                }
                if (sh.reason == DyeSkipReason::kHairOwnColour) {
                    continue;
                }
                DyeStripe row;
                row.target   = DyeTarget::kHeadPart;
                row.headSlot = sh.headSlot;
                row.headPart = sh.headPart;
                row.channel  = ChannelForShapeIndex(sh.index);
                row.label    = sh.name;
                row.dyeable  = sh.dyeable;
                row.reason   = sh.reason;
                row.reflective = sh.reflective;
                row.colour   = a_staged.HeadPartDyeFor(sh.headSlot, sh.headPart)
                                 .channels[static_cast<std::size_t>(row.channel)];
                auto& tile = HeadPartSlotPlan::IsCustomType(sh.headSlot)
                                 ? extras
                                 : out[hairTileAt];
                tile.stripes.push_back(std::move(row));
            }

            if (!extras.stripes.empty()) {
                out.push_back(std::move(extras));
            }
        }

        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            if (owners[bit] != bit) {
                continue;  // a clone of a lower bit's garment; it has that tile
            }
            std::array<DyeStripe, kDyeChannelCount> rows;
            for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                rows[c].target  = DyeTarget::kArmour;
                rows[c].channel = static_cast<DyeChannelId>(c);
            }
            std::array<bool, kDyeChannelCount> anyGarment{};

            std::size_t shapeCount = 0;
            for (const auto& s : a_shapes) {
                if (s.target != DyeTarget::kArmour || s.slotBit != bit) {
                    continue;
                }
                ++shapeCount;
                const auto c = static_cast<std::size_t>(ChannelForShapeIndex(s.index));

                if (!DyeShapeEarnsAStripe(s.reason)) {
                    continue;  // counted and indexed, never labelled
                }
                anyGarment[c] = true;
                if (!s.name.empty()) {
                    if (!rows[c].label.empty()) {
                        rows[c].label += ", ";
                    }
                    rows[c].label += s.name;
                }
                rows[c].dyeable    = rows[c].dyeable || s.dyeable;
                rows[c].reflective = rows[c].reflective || s.reflective;
                if (!s.dyeable && rows[c].reason == DyeSkipReason::kNone) {
                    rows[c].reason = s.reason;
                }
            }

            DyeTile tile;
            tile.target     = DyeTarget::kArmour;
            tile.bit        = bit;
            tile.shapeCount = shapeCount;

            const auto live = LiveChannelCount(shapeCount);
            const auto slot = ResolvedSlotDye(a_staged, owners, bit);
            for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                if (c >= live || !anyGarment[c]) {
                    continue;
                }
                rows[c].colour = slot.channels[c];
                tile.stripes.push_back(std::move(rows[c]));
            }

            if (!tile.stripes.empty()) {
                out.push_back(std::move(tile));
            }
        }

        for (std::size_t ci = 0; ci < kWeaponClassCount; ++ci) {
            const auto cls = static_cast<WeaponClass>(ci);
            for (std::size_t hi = 0; hi < kWeaponHandCount; ++hi) {
                const auto hand = static_cast<WeaponHand>(hi);

                std::array<DyeStripe, kDyeChannelCount> rows;
                for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                    rows[c].target  = DyeTarget::kWeapon;
                    rows[c].channel = static_cast<DyeChannelId>(c);
                }
                std::array<bool, kDyeChannelCount> anyGarment{};

                std::size_t shapeCount = 0;
                for (const auto& s : a_shapes) {
                    if (s.target != DyeTarget::kWeapon || s.weaponClass != cls ||
                        s.weaponHand != hand) {
                        continue;
                    }
                    ++shapeCount;
                    const auto c =
                        static_cast<std::size_t>(ChannelForShapeIndex(s.index));

                    if (!DyeShapeEarnsAStripe(s.reason)) {
                        continue;  // counted and indexed, never labelled
                    }
                    anyGarment[c] = true;
                    if (!s.name.empty()) {
                        if (!rows[c].label.empty()) {
                            rows[c].label += ", ";
                        }
                        rows[c].label += s.name;
                    }
                    rows[c].dyeable    = rows[c].dyeable || s.dyeable;
                    rows[c].reflective = rows[c].reflective || s.reflective;
                    if (!s.dyeable && rows[c].reason == DyeSkipReason::kNone) {
                        rows[c].reason = s.reason;
                    }
                }

                DyeTile tile;
                tile.target      = DyeTarget::kWeapon;
                tile.weaponClass = cls;
                tile.weaponHand  = hand;
                tile.shapeCount  = shapeCount;

                const auto live = LiveChannelCount(shapeCount);
                const auto dye = a_staged.ResolvedWeaponDyeFor(cls, hand);
                for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                    if (c >= live || !anyGarment[c]) {
                        continue;
                    }
                    rows[c].colour = dye.channels[c];
                    tile.stripes.push_back(std::move(rows[c]));
                }

                if (!tile.stripes.empty()) {
                    out.push_back(std::move(tile));
                }
            }
        }

        for (auto& t : out) {
            if (t.target != DyeTarget::kWeapon) {
                continue;
            }
            std::size_t sameClass = 0;
            for (const auto& other : out) {
                if (other.target == DyeTarget::kWeapon &&
                    other.weaponClass == t.weaponClass) {
                    ++sameClass;
                }
            }
            t.handSplit = sameClass > 1;
        }

        return out;
    }
}  // namespace OS::DyeGrid
