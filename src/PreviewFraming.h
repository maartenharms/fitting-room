#pragma once

#include "PreviewFilter.h"  // the slot bits, so the crops read as slots

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace OS::PreviewFraming {
    inline constexpr float kFovDegrees = 34.0f;
    // How much of the frame's half-angle a corner may reach; the rest is the
    // margin that keeps a blade tip off the card's edge.
    inline constexpr float kFill = 0.86f;
    // The off-flat tilt: toward the width axis and along the length, so the
    // flat reads as a surface rather than as an elevation drawing.
    inline constexpr float kTiltWidth  = 0.35f;
    inline constexpr float kTiltLength = 0.22f;

    struct Vec3 {
        float x{ 0.0f };
        float y{ 0.0f };
        float z{ 0.0f };
    };

    [[nodiscard]] inline Vec3  Add(const Vec3& a, const Vec3& b) {
        return { a.x + b.x, a.y + b.y, a.z + b.z };
    }
    [[nodiscard]] inline Vec3  Scale(const Vec3& a, float s) {
        return { a.x * s, a.y * s, a.z * s };
    }
    [[nodiscard]] inline float Dot(const Vec3& a, const Vec3& b) {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }
    [[nodiscard]] inline Vec3  Cross(const Vec3& a, const Vec3& b) {
        return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
                 a.x * b.y - a.y * b.x };
    }
    [[nodiscard]] inline float Length(const Vec3& a) {
        return std::sqrt(Dot(a, a));
    }
    [[nodiscard]] inline Vec3 Normalize(const Vec3& a) {
        const float len = Length(a);
        if (len <= 1e-6f) {
            return { 1.0f, 0.0f, 0.0f };
        }
        return Scale(a, 1.0f / len);
    }

    [[nodiscard]] inline Vec3 Axis(int a_i) {
        switch (a_i) {
            case 0:  return { 1.0f, 0.0f, 0.0f };
            case 1:  return { 0.0f, 1.0f, 0.0f };
            default: return { 0.0f, 0.0f, 1.0f };
        }
    }

    // Extent ranking, stable on ties so equal boxes frame identically on
    // every machine: longest, second, shortest as world-axis indices.
    struct AxisOrder {
        int longest{ 0 };
        int second{ 1 };
        int shortest{ 2 };
    };

    [[nodiscard]] inline AxisOrder RankAxes(const std::array<float, 3>& a_extent) {
        std::array<int, 3> idx{ 0, 1, 2 };
        std::stable_sort(idx.begin(), idx.end(),
                         [&](int a, int b) { return a_extent[a] > a_extent[b]; });
        return { idx[0], idx[1], idx[2] };
    }

    struct Frame {
        Vec3  eyeDir;    // unit, from the scene centre TOWARD the eye
        Vec3  up;        // unit, the camera's up
        Vec3  lightDir;  // unit, the studio key rebuilt on this basis
        float distance{ 1.0f };  // eye = centre + eyeDir * distance
        float nearZ{ 0.1f };
        float farZ{ 100.0f };
    };

    // kHeadEnd is kDiagonal with the broader end at the top, for a head on a haft (an axe, a mace, a staff, a crossbow's limbs), where
    // the grip gives no clue which end is which. Righting it spins the picture, which keeps a two-handed head's face where the others
    // show it. kHeadEndTurned turns the piece over instead, which does the same for a one-handed axe or mace. kShield stands a shield
    // upright, its broader end at the top
    // kAmmo: arrows and bolts, seen from the face they're built to show (a quiver's front), with a lone shaft, a spear, head up
    enum class Pose : std::uint8_t { kDiagonal, kUpright, kEyes, kShield, kHeadEnd, kHeadEndTurned, kAmmo };

    // The eyes mesh spans both eyeballs across X, and a card of the staring pair reads as horror
    [[nodiscard]] inline std::pair<std::array<float, 3>, std::array<float, 3>> EyeHalf(
        const std::array<float, 3>& a_min, const std::array<float, 3>& a_max) {
        auto mx = a_max;
        mx[0]   = a_min[0] + (a_max[0] - a_min[0]) * 0.5f;
        return { a_min, mx };
    }

    enum class Crop : std::uint8_t {
        kWhole, kHead, kEye, kChest, kHand, kFeet, kFacialHair, kRing, kCirclet, kHair, kPart
    };

    enum class HeadScene : std::uint8_t { kNone, kHair, kFacialHair, kEyes, kPart };

    // Each window as { zLo, zHi, xCentreOffset, xHalfWidth }, in fractions of the body box: z from its bottom, x from
    // its centre
    struct View {
        float zLo, zHi, xOff, xHalf;
        // How far forward the window reaches, as a fraction of the body's depth; 1.0 is all of it
        float yHi{ 1.0f };
        // How far back it starts, likewise; 0 is the back. A window on the front of the body (an amulet) starts part way, as the
        // body's whole depth, turned a little off square, widens the picture as much as the window does
        float yLo{ 0.0f };
    };

    inline constexpr View kHeadView{ 0.799f, 1.039f, 0.00f, 0.135f };
    // Hair, a little closer than a helmet's head window: the head and the hair down past the shoulders
    inline constexpr View kHairView{ 0.856f, 1.022f, 0.00f, 0.088f };
    // The figure-anchored eye window, the last fallback
    inline constexpr View kEyeView{ 0.9280f, 0.9463f, 0.0371f, 0.0165f, 0.85f };
    // The head-anchored eye window, the fallback when the eye's own box is unusable
    inline constexpr View kEyeHeadView{ 0.5905f, 0.7055f, 0.1710f, 0.0766f, 0.90f };

    inline constexpr float kEyeHeightOfHead = 0.0673f;
    inline constexpr float kEyeFill = 0.75f;
    // One eye's centre as a share of the pair's half width
    inline constexpr float kEyeSideCentre = 0.65f;
    // x is a share of the z half and must stay under 1.0
    inline constexpr float kEyeSideHalf = 0.60f;
    // How far past the eye's own front face the camera's plane sits, in frame heights
    inline constexpr float kEyeClearance = 0.25f;
    // An "eye" taller than this share of the head is not an eye, and the window falls back to the head fraction
    inline constexpr float kEyeMaxShare = 0.35f;
    // A beard, about 1.7 times closer than the head window
    inline constexpr View kFacialHairView{ 0.799f, 0.941f, 0.00f, 0.079f };
    // An amulet's pendant and chain, from the collarbones down past the pendant, the chin left out
    inline constexpr View kChestView{ 0.758f, 0.812f, 0.00f, 0.048f, 1.0f, 0.5f };
    // Worn on the back, a shield, cloak or pack, all framed alike from behind: head to thigh, the body's width
    inline constexpr View kBackView{ 0.42f, 1.02f, 0.00f, 0.5f };
    // A ring's card turned round to the back of the hand, where a ring's face is seen as it hangs at the side, clockwise seen from above
    inline constexpr float kRingOrbitDegrees = -50.0f;
    // An amulet's card turned most of the way to face on: the cards' usual quarter turn (~22 degrees) less this, so a pendant's face
    // isn't seen edge-on-ish where it hangs
    inline constexpr float kChestOrbitDegrees = 15.0f;
    // How far past the ring a ring's card sees, in units: the hand it's on, not the other one behind it
    inline constexpr float kRingFarReach = 16.0f;
    // One hand where it hangs, for gauntlets, bracers and rings
    inline constexpr View kHandView{ 0.430f, 0.660f, 0.400f, 0.150f };
    // A ring wants the fingers, not the hand: on the hand window a band is a few pixels of metal
    inline constexpr View kRingView{ 0.450f, 0.530f, 0.400f, 0.052f };
    // Feet and calves up to the knee, closer than the whole leg, so tall boots keep their tops
    inline constexpr View kFeetView{ -0.040f, 0.290f, 0.00f, 0.185f };

    [[nodiscard]] inline View ViewFor(Crop a_crop) {
        switch (a_crop) {
            case Crop::kHead:       return kHeadView;
            case Crop::kEye:        return kEyeView;
            case Crop::kChest:      return kChestView;
            case Crop::kHand:       return kHandView;
            case Crop::kFeet:       return kFeetView;
            case Crop::kFacialHair: return kFacialHairView;
            case Crop::kRing:       return kRingView;
            case Crop::kCirclet:    return kHeadView;  // only when the circlet itself has no box
            case Crop::kHair:       return kHairView;
            case Crop::kPart:       return kHeadView;  // only without the mannequin's head
            default:                return View{ 0.0f, 1.0f, 0.0f, 0.5f };
        }
    }

    inline constexpr std::uint32_t kBodySlotBit = 1u << 2;  // biped slot 32
    inline constexpr std::uint32_t kRingSlotBit = 1u << 6;  // biped slot 36
    inline constexpr std::uint32_t kCircletSlotBit = 1u << 12;  // biped slot 42
    inline constexpr std::uint32_t kHandGroup =
        PreviewFilter::kHandsSlotBit | (1u << 4) | kRingSlotBit;  // 33, 34, 36
    inline constexpr std::uint32_t kFeetGroup =
        PreviewFilter::kFeetSlotBit | (1u << 8);  // 37, 38
    inline constexpr std::uint32_t kChestGroup = 1u << 5;  // 35, the amulet
    inline constexpr std::uint32_t kHeadGroup =
        PreviewFilter::kHeadSlotBit | (1u << 1) | (1u << 12) | (1u << 13);  // 30,31,42,43

    // Something worn only in the slots past the game's named ones (44 on), as backpacks and quivers are, may be shot from behind when
    // it sits behind the body. Anything in a named slot is worn facing forward, gauntlets and robes among them, whatever hangs back
    inline constexpr std::uint32_t kNamedSlots = (1u << 14) - 1u;  // 30 to 43

    [[nodiscard]] inline bool MayShowBack(std::uint32_t a_slotMask) {
        return a_slotMask != 0 && (a_slotMask & kNamedSlots) == 0;
    }

    // A head part carries no slot mask of its own, so it names itself.
    [[nodiscard]] inline Crop CropFor(bool a_figure, std::uint32_t a_slotMask,
                                      HeadScene a_head = HeadScene::kNone) {
        if (!a_figure) {
            return Crop::kWhole;
        }
        if (a_head == HeadScene::kEyes) {
            return Crop::kEye;
        }
        // One of the head part types past the game's own, such as lashes: anywhere on the head, so framed on itself
        if (a_head == HeadScene::kPart) {
            return Crop::kPart;
        }
        // A beard is not hair for framing: hair needs the whole skull, a beard
        // the jaw.
        if (a_head == HeadScene::kFacialHair) {
            return Crop::kFacialHair;
        }
        if (a_head == HeadScene::kHair) {
            return Crop::kHair;
        }
        // The body slot means the whole figure: a cuirass windowed to its own
        // height loses the head and legs that make it read as worn.
        if (a_slotMask == 0 || (a_slotMask & kBodySlotBit) != 0) {
            return Crop::kWhole;
        }
        // The ring leaves the hand group first, and only when it is alone, so a band gets the fingers
        if (a_slotMask == kRingSlotBit) {
            return Crop::kRing;
        }
        // A circlet alone leaves the head group the same way, so a band gets the brow rather than the head and shoulders
        if (a_slotMask == kCircletSlotBit) {
            return Crop::kCirclet;
        }
        if ((a_slotMask & ~kHandGroup) == 0) {
            return Crop::kHand;
        }
        if ((a_slotMask & ~kFeetGroup) == 0) {
            return Crop::kFeet;
        }
        if ((a_slotMask & ~kChestGroup) == 0) {
            return Crop::kChest;
        }
        if ((a_slotMask & ~kHeadGroup) == 0) {
            return Crop::kHead;
        }
        return Crop::kWhole;
    }

    // The fallback for a slot no group claims: where the item sits on the body picks the window, which is then the
    // standard one
    [[nodiscard]] inline Crop CropByHeight(float a_bodyMin, float a_bodyMax,
                                           float a_itemMin, float a_itemMax) {
        const float height = a_bodyMax - a_bodyMin;
        if (height <= 1e-4f) {
            return Crop::kWhole;
        }
        const float centre = ((a_itemMin + a_itemMax) * 0.5f - a_bodyMin) / height;
        const float span   = (a_itemMax - a_itemMin) / height;
        if (span > 0.45f) {
            return Crop::kWhole;  // it covers the figure, so it IS the figure
        }
        if (centre > 0.80f) {
            return Crop::kHead;
        }
        if (centre > 0.62f) {
            return Crop::kChest;
        }
        if (centre < 0.22f) {
            return Crop::kFeet;
        }
        return Crop::kWhole;
    }

    // The window on the body, in world units
    inline constexpr float kBodyHeight = 0.785836f;
    inline constexpr float kBodyFloor  = 0.084794f;

    // kNeckFraction: how far up a full standing figure the reference parts reach, none of them carrying a head
    inline constexpr float kNeckFraction = 0.87f;

    // a_bodyMin/Max is the BODY mesh's box: no head, no feet, and hands make no difference
    [[nodiscard]] inline std::pair<std::array<float, 3>, std::array<float, 3>> ReferenceBody(
        const std::array<float, 3>& a_bodyMin, const std::array<float, 3>& a_bodyMax) {
        auto        mn     = a_bodyMin;
        auto        mx     = a_bodyMax;
        const float height = a_bodyMax[2] - a_bodyMin[2];
        if (height > 1e-4f) {
            const float full = height / kBodyHeight;
            mn[2] = a_bodyMin[2] - full * kBodyFloor;
            mx[2] = mn[2] + full;
        }
        return { mn, mx };
    }

    struct Box {
        std::array<float, 3> min{};
        std::array<float, 3> max{};
        bool                 valid{ false };
    };

    // One window's arithmetic against one box, so a head-anchored view and a
    // figure-anchored one cannot drift apart in how they read a View.
    [[nodiscard]] inline std::pair<std::array<float, 3>, std::array<float, 3>> Fractional(
        const std::array<float, 3>& a_min, const std::array<float, 3>& a_max,
        const View& a_view) {
        const float height = a_max[2] - a_min[2];
        const float width  = a_max[0] - a_min[0];
        if (height <= 1e-4f || width <= 1e-4f) {
            return { a_min, a_max };  // a degenerate body frames itself
        }
        const View& v       = a_view;
        const float xCentre = (a_min[0] + a_max[0]) * 0.5f + width * v.xOff;
        auto        mn      = a_min;
        auto        mx      = a_max;
        mn[2] = a_min[2] + height * v.zLo;
        mx[2] = a_min[2] + height * v.zHi;
        mn[0] = xCentre - width * v.xHalf;
        mx[0] = xCentre + width * v.xHalf;
        // The front face only
        if (v.yHi < 1.0f) {
            const float depth = a_max[1] - a_min[1];
            if (depth > 1e-4f) {
                mx[1] = a_min[1] + depth * v.yHi;
            }
        }
        if (v.yLo > 0.0f) {
            const float depth = a_max[1] - a_min[1];
            if (depth > 1e-4f) {
                mn[1] = a_min[1] + depth * v.yLo;
            }
        }
        return { mn, mx };
    }

    // Is this item plausibly the eye its card says it is?
    [[nodiscard]] inline bool EyeIsFramable(const Box& a_head, const Box& a_item) {
        if (!a_item.valid) {
            return false;
        }
        const float eye = a_item.max[2] - a_item.min[2];
        if (eye <= 1e-4f || (a_item.max[0] - a_item.min[0]) <= 1e-4f) {
            return false;
        }
        if (!a_head.valid) {
            return true;  // no head to sanity-check against, and the eye is real
        }
        const float head = a_head.max[2] - a_head.min[2];
        return head <= 1e-4f || eye <= head * kEyeMaxShare;
    }

    // The eye's window: centred on the item's box, sized off the head, offset sideways onto one eye
    [[nodiscard]] inline std::pair<std::array<float, 3>, std::array<float, 3>> EyeWindow(
        const Box& a_head, const Box& a_item) {
        // How tall the eye itself is
        const float boxed = a_item.max[2] - a_item.min[2];
        const float eye   = a_head.valid
                                ? (a_head.max[2] - a_head.min[2]) * kEyeHeightOfHead
                                : boxed;
        const float height  = eye / kEyeFill;
        const float zHalf   = height * 0.5f;
        // The box's centre is the anchor, not its top: on a globe the centre is the pupil axis, on an aperture patch
        // the middle of what shows
        const float zCentre = (a_item.min[2] + a_item.max[2]) * 0.5f;
        const float midline = (a_item.min[0] + a_item.max[0]) * 0.5f;
        const float pair    = (a_item.max[0] - a_item.min[0]) * 0.5f;
        const float xCentre = midline + pair * kEyeSideCentre;
        const float xHalf   = zHalf * kEyeSideHalf;
        auto        mn      = a_item.min;
        auto        mx      = a_item.max;
        mn[2] = zCentre - zHalf;
        mx[2] = zCentre + zHalf;
        mn[0] = xCentre - xHalf;
        mx[0] = xCentre + xHalf;
        // The back of the box is the head's when there is one: it costs nothing (the camera stands off the FRONT face)
        // and it keeps the box honest about the scene's depth
        mn[1] = a_head.valid ? (std::min)(a_head.min[1], a_item.min[1]) : a_item.min[1];
        mx[1] = a_item.max[1] + height * kEyeClearance;
        return { mn, mx };
    }

    // The boxes are required, not defaulted
    // A small piece framed on its own box, padded to show what it sits on and only as deep as it, so the camera stands as close as it
    // allows and the piece sits in the middle wherever it's worn: a ring on whichever fingers or hands, a circlet on the brow
    struct ItemFit {
        float minHalf;  // of the body's height, the least shown each way from the piece's middle
        float pad;      // the piece's own half size, scaled up to take in what's round it
        float drop;     // of the window's half, how far below the piece its middle sits, so a circlet keeps the face under it. Fixed: how
                        // far below the head's top
        bool  fixed;    // one size and place whatever the piece, set by the head alone, so every card in a set matches: a crown with
                        // cheek guards or tall tips framed as a thin circlet is, its tips running out of the frame if they must
    };
    inline constexpr ItemFit kRingFit{ 0.022f, 1.4f, 0.0f, false };
    inline constexpr ItemFit kCircletFit{ 0.056f, 0.0f, 1.0f, true };
    // The face, chin to brow, as a share of the mannequin's head: the same for every part, so a set of them matches
    inline constexpr View kPartHeadView{ 0.40f, 0.92f, 0.00f, 0.42f };

    [[nodiscard]] inline std::pair<std::array<float, 3>, std::array<float, 3>> ItemWindow(
        const std::array<float, 3>& a_bodyMin, const std::array<float, 3>& a_bodyMax, const Box& a_head, const Box& a_item,
        const ItemFit& a_fit, const View& a_fallback) {
        const float height = a_bodyMax[2] - a_bodyMin[2];
        if (!a_item.valid || height <= 1e-4f) {
            return Fractional(a_bodyMin, a_bodyMax, a_fallback);
        }
        float half = height * a_fit.minHalf;
        if (!a_fit.fixed) {
            for (int i = 0; i < 3; ++i) {
                half = (std::max)(half, (a_item.max[i] - a_item.min[i]) * 0.5f * a_fit.pad);
            }
        }
        const bool           onHead = a_fit.fixed && a_head.valid;
        const Box&           across = onHead ? a_head : a_item;
        std::array<float, 3> mn{}, mx{};
        for (int i = 0; i < 3; ++i) {
            float centre = (across.min[i] + across.max[i]) * 0.5f;
            if (i == 2) {
                centre = onHead ? a_head.max[2] - half * a_fit.drop : (a_item.min[2] + a_item.max[2]) * 0.5f - half * a_fit.drop;
            }
            mn[i] = centre - half;
            mx[i] = centre + half;
        }
        return { mn, mx };
    }

    // A head part past the game's types: the face, set by the mannequin's head alone, as the parts' own boxes can't be trusted, a
    // skinned mesh's taking in its bones, and each part framed on its own made every card in the set a different shot
    [[nodiscard]] inline std::pair<std::array<float, 3>, std::array<float, 3>> PartWindow(
        const std::array<float, 3>& a_mannMin, const std::array<float, 3>& a_mannMax, const Box& a_head) {
        if (!a_head.valid) {
            return Fractional(a_mannMin, a_mannMax, kHeadView);
        }
        return Fractional(a_head.min, a_head.max, kPartHeadView);
    }

    [[nodiscard]] inline std::pair<std::array<float, 3>, std::array<float, 3>> WindowFor(
        const std::array<float, 3>& a_mannMin, const std::array<float, 3>& a_mannMax,
        Crop a_crop, const Box& a_head, const Box& a_item) {
        if (a_crop == Crop::kWhole) {
            return { a_mannMin, a_mannMax };
        }
        if (a_crop == Crop::kRing) {
            return ItemWindow(a_mannMin, a_mannMax, a_head, a_item, kRingFit, kRingView);
        }
        if (a_crop == Crop::kCirclet) {
            return ItemWindow(a_mannMin, a_mannMax, a_head, a_item, kCircletFit, kHeadView);
        }
        if (a_crop == Crop::kPart) {
            return PartWindow(a_mannMin, a_mannMax, a_head);
        }
        if (a_crop == Crop::kEye) {
            if (EyeIsFramable(a_head, a_item)) {
                return EyeWindow(a_head, a_item);
            }
            if (a_head.valid) {
                return Fractional(a_head.min, a_head.max, kEyeHeadView);
            }
        }
        return Fractional(a_mannMin, a_mannMax, ViewFor(a_crop));
    }

    // Whether a weapon's head is at the far end of its longest axis: the end whose outer fifth spreads wider across the other two,
    // as a head is broader than its haft. Empty when the ends are too alike to tell
    [[nodiscard]] inline std::optional<bool> HeadAtMax(const std::array<float, 3>& a_min, const std::array<float, 3>& a_max,
                                                       std::span<const std::array<float, 3>> a_points) {
        const std::array<float, 3> extent{ a_max[0] - a_min[0], a_max[1] - a_min[1], a_max[2] - a_min[2] };
        const auto                 order = RankAxes(extent);
        const float                band  = extent[order.longest] * 0.2f;
        struct Spread {
            float lo[2]{ 1e30f, 1e30f };
            float hi[2]{ -1e30f, -1e30f };
            void  Add(float a, float b) {
                lo[0] = std::min(lo[0], a);
                hi[0] = std::max(hi[0], a);
                lo[1] = std::min(lo[1], b);
                hi[1] = std::max(hi[1], b);
            }
            [[nodiscard]] float Size() const {
                return hi[0] < lo[0] ? 0.0f : (hi[0] - lo[0]) + (hi[1] - lo[1]);
            }
        };
        Spread low;
        Spread high;
        for (const auto& p : a_points) {
            const float along = p[order.longest];
            if (along <= a_min[order.longest] + band) {
                low.Add(p[order.second], p[order.shortest]);
            } else if (along >= a_max[order.longest] - band) {
                high.Add(p[order.second], p[order.shortest]);
            }
        }
        const float lo = low.Size();
        const float hi = high.Size();
        if (std::fabs(hi - lo) < std::max(hi, lo) * 0.1f) {
            return std::nullopt;
        }
        return hi > lo;
    }

    // How many times longer than it's wide a piece of ammo is to count as a lone shaft rather than a bundle
    inline constexpr float kSlenderShaft = 7.0f;

    // The cards' grade, as the studio rig's even light reads dull beside the piece worn in game: a little brighter, richer and deeper
    // in the shade, and weapons' darker metals brighter still
    inline constexpr float kCardExposure   = 1.12f;
    inline constexpr float kWeaponExposure = 1.25f;
    inline constexpr float kCardSaturation = 1.15f;
    inline constexpr float kCardContrast   = 1.12f;

    [[nodiscard]] inline bool IsWeaponPose(Pose a_pose) {
        return a_pose == Pose::kDiagonal || a_pose == Pose::kHeadEnd || a_pose == Pose::kHeadEndTurned || a_pose == Pose::kAmmo;
    }

    [[nodiscard]] inline Frame FrameFor(const std::array<float, 3>& a_min,
                                        const std::array<float, 3>& a_max,
                                        Pose a_pose = Pose::kDiagonal,
                                        std::optional<bool> a_headAtMax = std::nullopt,
                                        bool a_fromBehind = false,
                                        float a_orbitDegrees = 0.0f) {
        const std::array<float, 3> extent{ a_max[0] - a_min[0], a_max[1] - a_min[1],
                                           a_max[2] - a_min[2] };
        Frame out;
        bool  weapon = false;
        if (a_pose == Pose::kEyes) {
            // Straight at the face, +Z up, no yaw and no tilt: an iris chip
            out.eyeDir = { 0.0f, 1.0f, 0.0f };
            out.up     = { 0.0f, 0.0f, 1.0f };
        } else if (a_pose == Pose::kUpright) {
            // The skeleton's own frame: +Z is up, +Y is the character's facing. From behind for something worn on the back
            const float facing = a_fromBehind ? -1.0f : 1.0f;
            const float turn   = a_orbitDegrees * 3.14159265f / 180.0f;
            const float ex = 0.38f * facing, ey = 0.92f * facing;
            out.eyeDir         = Normalize({ ex * std::cos(turn) - ey * std::sin(turn), ex * std::sin(turn) + ey * std::cos(turn), 0.20f });
            const Vec3 zUp{ 0.0f, 0.0f, 1.0f };
            out.up = Normalize(Add(zUp, Scale(out.eyeDir, -Dot(zUp, out.eyeDir))));
        } else if (a_pose == Pose::kShield) {
            // Face on, upright. A long shield, a kite, stands on its point with its broader end up. A round one keeps the model's
            // own up, +Z where that lies across its face and +Y where the face lies flat, as a round face's two spans are too
            // alike to pick one by size
            const auto order   = RankAxes(extent);
            const bool long_   = extent[order.longest] > extent[order.second] * 1.12f;
            int        upIndex = order.longest;
            float      upSign  = 1.0f;
            if (long_) {
                upSign = a_headAtMax && !*a_headAtMax ? -1.0f : 1.0f;
            } else {
                upIndex = order.shortest == 2 ? 1 : 2;
            }
            const int  acrossIndex = 3 - order.shortest - upIndex;
            const Vec3 upAxis      = Scale(Axis(upIndex), upSign);
            const Vec3 thickAxis   = Axis(order.shortest);
            out.eyeDir = Normalize(Add(Scale(thickAxis, -1.0f), Add(Scale(Axis(acrossIndex), kTiltWidth), Scale(upAxis, kTiltLength))));
            out.up     = Normalize(Add(upAxis, Scale(out.eyeDir, -Dot(upAxis, out.eyeDir))));
        } else {
            weapon           = true;
            const auto order = RankAxes(extent);
            // Pointed from the model's origin, where a weapon is gripped, out to its far end, so a blade or a head is always the
            // end at the top, whichever way along its axis the mesh was built. One gripped in the middle, a bow, is turned over,
            // as the way it's built lies the other way up
            const float centreAlong = (a_min[order.longest] + a_max[order.longest]) * 0.5f;
            const bool  middleGrip  = std::fabs(centreAlong) < extent[order.longest] * 0.1f;
            bool        flip        = middleGrip || centreAlong < 0.0f;
            // A lone shaft of ammo, a spear or an arrow, slender where a quiver's bundle isn't: its broader end, the head, to the top
            const bool ammo = a_pose == Pose::kAmmo;
            if (ammo && a_headAtMax && extent[order.longest] > extent[order.second] * kSlenderShaft) {
                flip = !*a_headAtMax;
            }
            // A head goes to the top, where the ends differ enough to tell. Where that overrules the origin, the piece is turned
            // over about its width rather than spun in the picture, so its blade or face stays on the side the others show it
            bool turnOver = false;
            if ((a_pose == Pose::kHeadEnd || a_pose == Pose::kHeadEndTurned) && a_headAtMax) {
                turnOver = a_pose == Pose::kHeadEndTurned && flip == *a_headAtMax;
                flip     = !*a_headAtMax;
            }
            const Vec3 lengthAxis = Scale(Axis(order.longest), flip ? -1.0f : 1.0f);
            const Vec3 widthAxis  = Axis(order.second);
            const Vec3 thickAxis  = Scale(Axis(order.shortest), turnOver ? -1.0f : 1.0f);

            // The eye sits along the thickness (the flat's normal), tilted so the picture keeps depth. On the flat's far side, which with
            // the lean below is the picture the cards always showed, then mirrored: a blade's edge and a head's face where they belong.
            // Ammo from its near side, the face it's built to show, as a quiver's back isn't its front the way a blade's two faces match
            out.eyeDir = Normalize(Add(Scale(thickAxis, ammo ? 1.0f : -1.0f), Add(Scale(widthAxis, kTiltWidth), Scale(lengthAxis, kTiltLength))));

            // Roll the camera so the long axis runs the diagonal: project it onto the image plane, then set up 45
            // degrees off it
            const Vec3 proj =
                Add(lengthAxis, Scale(out.eyeDir, -Dot(lengthAxis, out.eyeDir)));
            const Vec3  d      = Normalize(proj);
            // Leaning the way the cards always have, now the picture's right-handed and no longer mirrored
            const float kCos45 = 0.70710678f;
            out.up = Normalize(Add(Scale(d, kCos45),
                                   Scale(Cross(out.eyeDir, d), kCos45)));
        }

        // The picture's right, right-handed as the game's world is and the camera's built
        const Vec3 forward = Scale(out.eyeDir, -1.0f);
        const Vec3 right   = Normalize(Cross(forward, out.up));

        // Stand exactly far enough back that every AABB corner fits inside kFill of the half-angle, on both frame axes
        const float fovRad  = kFovDegrees * 3.14159265f / 180.0f;
        const float tanHalf = std::tan(fovRad * 0.5f) * kFill;
        const Vec3  half{ extent[0] * 0.5f, extent[1] * 0.5f, extent[2] * 0.5f };
        float       need     = 1.0f;
        float       maxDepth = 0.0f;
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sy = -1; sy <= 1; sy += 2) {
                for (int sz = -1; sz <= 1; sz += 2) {
                    const Vec3 corner{ half.x * static_cast<float>(sx),
                                       half.y * static_cast<float>(sy),
                                       half.z * static_cast<float>(sz) };
                    const float depth = Dot(corner, out.eyeDir);
                    maxDepth = (std::max)(maxDepth, std::fabs(depth));
                    const float r = std::fabs(Dot(corner, right));
                    const float u = std::fabs(Dot(corner, out.up));
                    need = (std::max)(need, depth + r / tanHalf);
                    need = (std::max)(need, depth + u / tanHalf);
                }
            }
        }
        out.distance = need;
        out.nearZ    = (std::max)(0.1f, out.distance - maxDepth * 2.0f);
        out.farZ     = out.distance + maxDepth * 2.0f + 80.0f;

        // A weapon's key comes in lower to the face, from above and the side, so its engraving and edges catch the light the way
        // they do in the hand, where a key from beside the camera lays it flat
        out.lightDir = weapon ? Normalize(Add(Scale(out.eyeDir, 0.60f), Add(Scale(out.up, 0.55f), Scale(right, -0.58f))))
                              : Normalize(Add(Scale(out.eyeDir, 0.88f),
                                              Add(Scale(out.up, 0.30f),
                                                  Scale(right, -0.36f))));
        return out;
    }
}  // namespace OS::PreviewFraming
