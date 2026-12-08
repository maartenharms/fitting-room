#pragma once

#include "BodyPreset.h"  // PushUpMode, which is a body shape and not an outfit one
#include "OutfitTabs.h"
#include "SlotMask.h"
#include "WeaponSlots.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace OS {
    // Saved outfits per player or follower library
    inline constexpr std::size_t kMaxOutfits = 20;
    inline constexpr std::uint32_t kBitCount = 32;
    static_assert(kBitCount <= 32, "masks are uint32_t");

    // A style piece, stored load-order-independently. Resolved to a
    // TESObjectARMO* only inside StyleRef.cpp (engine code).
    struct StyleRefKey {
        std::string   modName;
        std::uint32_t localFormID{ 0 };

        [[nodiscard]] bool Empty() const { return modName.empty() && localFormID == 0; }
        friend bool operator==(const StyleRefKey&, const StyleRefKey&) = default;
    };

    struct SlotEntry {
        enum class Kind : std::uint8_t { kPassthrough = 0, kStyle = 1, kHide = 2 };
        Kind        kind{ Kind::kPassthrough };
        StyleRefKey style;
    };

    // One outfit's choice for one head-part slot the load order invented
    struct CustomHeadPartRef {
        std::uint32_t slot{ 0 };
        StyleRefKey   key;

        friend bool operator==(const CustomHeadPartRef&,
                               const CustomHeadPartRef&) = default;
    };

    // A corrupt or truncated record can claim any count, so the decoder bounds it before trusting it, as
    // kMaxNpcAssignments does
    inline constexpr std::uint32_t kMaxCustomHeadParts = 128;

    enum class ORefitMode : std::uint8_t {
        kDefault     = 0,
        kForceOn     = 1,
        kForceOff    = 2,
        kFollowOBody = 3,
    };

    struct HairTint {
        bool         set{ false };  // false = leave the character's own colour alone
        std::uint8_t r{ 0 };
        std::uint8_t g{ 0 };
        std::uint8_t b{ 0 };

        friend bool operator==(const HairTint&, const HairTint&) = default;
    };

    // ESO's iridescent dyes are the only ones that touch the material: a metallic sheen and a second colour distinct
    // from the base
    struct DyeMaterial {
        // Two presence bits, because the feature has two controls and a player can set a gloss without choosing a sheen
        bool         sheenSet{ false };
        std::uint8_t sheenR{ 0 };
        std::uint8_t sheenG{ 0 };
        std::uint8_t sheenB{ 0 };
        bool         glossSet{ false };
        std::uint8_t gloss{ 128 };  // kDyeNeutral: 128 is unchanged

        [[nodiscard]] constexpr bool Any() const { return sheenSet || glossSet; }
        friend bool operator==(const DyeMaterial&, const DyeMaterial&) = default;
    };

    // One ESO-style dye channel
    struct DyeChannel {
        bool         set{ false };  // false = leave this channel alone entirely
        std::uint8_t r{ 0 };
        std::uint8_t g{ 0 };
        std::uint8_t b{ 0 };
        // How much of this colour lands: 255 as chosen, 0 the neutral; DyeStrength.h owns the blend
        std::uint8_t strength{ 255 };
        // The second stop, and which ramp to run it through
        std::uint8_t mode{ 0 };  // OS::DyeRamp::Mode, stored as a byte
        bool         secondSet{ false };
        std::uint8_t r2{ 0 };
        std::uint8_t g2{ 0 };
        std::uint8_t b2{ 0 };
        // Metallic flake: how strongly the reflection breaks into glinting speckles. 0 is none
        std::uint8_t flake{ 0 };
        // How this colour is mixed with the cloth under it, an OS::DyeBlend::Choice stored as a byte. 0 defers to the
        // install's [Dye] sDyeBlend, so the default changes nothing
        std::uint8_t blend{ 0 };
        // What the DYE said, copied at swatch click
        DyeMaterial  palette{};
        // What the PLAYER set. Honoured only while bDyeFinishOverride is on,
        // and never cleared when it is off.
        DyeMaterial  player{};
        std::uint8_t cut{ 128 };
        friend bool operator==(const DyeChannel&, const DyeChannel&) = default;
    };

    // Whether two channels differ in what a player would call the colour
    [[nodiscard]] inline constexpr bool SameDyeColour(const DyeChannel& a, const DyeChannel& b) {
        return a.set == b.set && a.r == b.r && a.g == b.g && a.b == b.b;
    }

    // What a channel becomes when a palette dye is clicked onto it
    [[nodiscard]] inline constexpr DyeChannel ApplyPaletteDye(const DyeChannel& a_staged,
                                                             const DyeChannel& a_dye) {
        DyeChannel out{};
        // The player's, preserved.
        out.strength = a_staged.strength;
        out.player   = a_staged.player;
        out.cut = a_dye.cut != 128 ? a_dye.cut : a_staged.cut;
        // The dye's, in full.
        out.set       = true;
        out.r         = a_dye.r;
        out.g         = a_dye.g;
        out.b         = a_dye.b;
        out.mode      = a_dye.mode;
        out.secondSet = a_dye.secondSet;
        out.r2        = a_dye.r2;
        out.g2        = a_dye.g2;
        out.b2        = a_dye.b2;
        out.flake     = a_dye.flake;
        out.blend     = a_dye.blend;
        out.palette   = a_dye.palette;
        return out;
    }

    [[nodiscard]] inline constexpr bool ChannelCarriesPaletteDye(const DyeChannel& a_channel,
                                                                 const DyeChannel& a_dye) {
        return a_channel.set && ApplyPaletteDye(a_channel, a_dye) == a_channel;
    }

    [[nodiscard]] inline constexpr DyeChannel WithSecondStop(DyeChannel a_ch, std::uint8_t a_r,
                                                             std::uint8_t a_g, std::uint8_t a_b) {
        a_ch.secondSet = true;
        a_ch.r2        = a_r;
        a_ch.g2        = a_g;
        a_ch.b2        = a_b;
        return a_ch;
    }

    // Off means no colour is remembered: the bytes zero with the flag, one
    // meaning for one state.
    [[nodiscard]] inline constexpr DyeChannel WithoutSecondStop(DyeChannel a_ch) {
        a_ch.secondSet = false;
        a_ch.r2        = 0;
        a_ch.g2        = 0;
        a_ch.b2        = 0;
        return a_ch;
    }

    [[nodiscard]] inline constexpr DyeChannel WithDyeGloss(DyeChannel a_ch, std::uint8_t a_gloss) {
        a_ch.palette.glossSet = true;
        a_ch.palette.gloss    = a_gloss;
        return a_ch;
    }

    [[nodiscard]] inline constexpr DyeChannel WithoutDyeGloss(DyeChannel a_ch) {
        a_ch.palette.glossSet = false;
        a_ch.palette.gloss    = 128;
        return a_ch;
    }

    [[nodiscard]] inline constexpr DyeChannel WithDyeSheen(DyeChannel a_ch, std::uint8_t a_r,
                                                           std::uint8_t a_g, std::uint8_t a_b) {
        a_ch.palette.sheenSet = true;
        a_ch.palette.sheenR   = a_r;
        a_ch.palette.sheenG   = a_g;
        a_ch.palette.sheenB   = a_b;
        return a_ch;
    }

    [[nodiscard]] inline constexpr DyeChannel WithoutDyeSheen(DyeChannel a_ch) {
        a_ch.palette.sheenSet = false;
        a_ch.palette.sheenR   = 0;
        a_ch.palette.sheenG   = 0;
        a_ch.palette.sheenB   = 0;
        return a_ch;
    }

    [[nodiscard]] inline constexpr DyeChannel WithDyeMode(DyeChannel a_ch, std::uint8_t a_mode) {
        a_ch.mode = a_mode;
        return a_ch;
    }

    [[nodiscard]] inline constexpr DyeChannel WithDyeFlake(DyeChannel a_ch, std::uint8_t a_flake) {
        a_ch.flake = a_flake;
        return a_ch;
    }

    // Where metal starts on the piece, the envmask modes' one slider.
    [[nodiscard]] inline constexpr DyeChannel WithDyeCut(DyeChannel a_ch, std::uint8_t a_cut) {
        a_ch.cut = a_cut;
        return a_ch;
    }

    // The byte is an OS::DyeBlend::Choice and its zero defers, so this is also how a player puts a dye back on the
    // install's setting
    [[nodiscard]] inline constexpr DyeChannel WithDyeBlend(DyeChannel a_ch, std::uint8_t a_blend) {
        a_ch.blend = a_blend;
        return a_ch;
    }

    // A channel is an INDEX
    enum class DyeChannelId : std::uint8_t {
        kPrimary   = 0,
        kSecondary = 1,
        kAccent    = 2,
    };

    inline constexpr std::size_t kDyeChannelCount = 16;

    // The channels of one armour slot
    struct SlotDye {
        std::array<DyeChannel, kDyeChannelCount> channels{};

        [[nodiscard]] bool Any() const {
            for (const auto& c : channels) {
                if (c.set) {
                    return true;
                }
            }
            return false;
        }
    };

    // One stored armour colour, keyed by the slot and by the garment whose shapes it paints
    struct ArmourDyeEntry {
        std::uint32_t bit{ 0 };
        StyleRefKey   garment;
        SlotDye       dye{};
    };

    // A player trying colours on many pieces in one outfit accumulates one entry per garment, which is the feature
    inline constexpr std::size_t kMaxArmourDyes = 256;

    // One stored weapon colour, keyed by class and hand
    struct WeaponDyeEntry {
        WeaponClass cls{ WeaponClass::Sword };
        WeaponHand  hand{ WeaponHand::Both };
        SlotDye     dye{};
    };

    // One stored head part colour, keyed by the slot and by the part whose geometry it paints
    struct HeadPartDyeEntry {
        std::uint32_t slot{ 0 };
        StyleRefKey   part;
        SlotDye       dye{};
    };

    // Tier 1's binding: shapes are enumerated in scenegraph traversal order, fixed by the NIF block order and so stable
    // for a given mesh
    [[nodiscard]] inline constexpr DyeChannelId ChannelForShapeIndex(std::size_t a_index) {
        // One shape one channel, except that the LAST channel absorbs every shape from its own index on, so a mesh
        // busier than the channel count stays fully covered instead of having its tail silently undyeable
        return static_cast<DyeChannelId>(a_index < kDyeChannelCount - 1
                                             ? a_index
                                             : kDyeChannelCount - 1);
    }

    // How many channels have a shape behind them on a mesh of a_shapeCount shapes
    [[nodiscard]] inline constexpr std::size_t LiveChannelCount(std::size_t a_shapeCount) {
        return a_shapeCount < kDyeChannelCount ? a_shapeCount : kDyeChannelCount;
    }

    // Lay a list of colours onto a slot in piece order
    [[nodiscard]] inline SlotDye MapColoursToSlot(
        std::span<const DyeChannel> a_colours, std::size_t a_shapeCount) {
        SlotDye    out;
        const auto live = LiveChannelCount(a_shapeCount);
        for (std::size_t i = 0; i < live && i < a_colours.size(); ++i) {
            out.channels[i] = a_colours[i];
        }
        return out;
    }

    [[nodiscard]] inline SlotDye MapColoursToSlotSkipping(
        std::span<const DyeChannel> a_colours, std::size_t a_shapeCount,
        std::span<const bool> a_reflective, bool a_railOn) {
        SlotDye    out;
        const auto live = LiveChannelCount(a_shapeCount);
        for (std::size_t i = 0; i < live && i < a_colours.size(); ++i) {
            if (a_railOn && i < a_reflective.size() && a_reflective[i]) {
                continue;
            }
            out.channels[i] = a_colours[i];
        }
        return out;
    }

    // The byte that changes nothing
    inline constexpr std::uint8_t kDyeNeutral = 128;

    // The material that actually renders on this channel
    [[nodiscard]] inline constexpr DyeMaterial EffectiveMaterial(
        const DyeChannel& a_channel, bool a_overrideAllowed) {
        DyeMaterial out = a_channel.palette;
        if (a_overrideAllowed) {
            if (a_channel.player.sheenSet) {
                out.sheenSet = true;
                out.sheenR   = a_channel.player.sheenR;
                out.sheenG   = a_channel.player.sheenG;
                out.sheenB   = a_channel.player.sheenB;
            }
            if (a_channel.player.glossSet) {
                out.glossSet = true;
                out.gloss    = a_channel.player.gloss;
            }
        }
        return out;
    }

    enum class DyeSkipReason : std::uint8_t {
        kNone = 0,          // dyeable, no reason to give
        kHair,              // kHairTint: the tint is a vertex-colour mask
        kCharacterColour,   // kFaceGen / kFaceGenRGBTint: carries the skin tone
        kEyes,              // kEye
        kGlow,              // kGlowMap: dyeing spreads the glow past its mask
        kUnsupported,       // the parallax family
        kReflectiveOff,     // kEnvironmentMap while bDyeReflective is off
        // Biped 9 is not the shield's alone: the engine stages the off-hand weapon, and a torch, in the race's shield
        // slot
        kOffHandWeapon,
        kTorch,
        kDecal,
        kEyeSecondColour,
        // An ordering constraint, shown on the stripe
        kEyeNeedsIris,
        // A pointer at another control, not a refusal, because kHair's sentence is true and useless on a head part
        kHairOwnColour,
    };

    // Biped 9 is the shield's bit, and the engine also stages an off-hand weapon and a torch there
    [[nodiscard]] inline constexpr bool ForeignOccupantEarnsATile(DyeSkipReason a_reason) {
        return a_reason != DyeSkipReason::kOffHandWeapon;
    }

    // Whether a shape earns a labelled, dyeable channel on its tile
    [[nodiscard]] inline constexpr bool DyeShapeEarnsAStripe(DyeSkipReason a_reason) {
        return a_reason != DyeSkipReason::kCharacterColour &&
               a_reason != DyeSkipReason::kDecal;
    }

    // What a dyeable thing is, which decides how it is keyed
    enum class DyeTarget : std::uint8_t {
        kArmour,  // keyed by slotBit
        kWeapon,  // keyed by weaponClass + weaponHand
        kHair,
        // Keyed by nothing either, on kHair's terms: one tile, one RGB in Outfit::eyeTint, no slot bit and no weapon
        // pair
        kEyes,
        // A head part's geometry: a horn, an ear, or a shape a modded hair carries that is not a strand
        kHeadPart,
    };

    // One shape of a worn mesh, as the editor needs to label it
    struct ShapeInfo {
        // First, not appended, which breaks every positional caller on purpose
        DyeTarget     target{ DyeTarget::kArmour };
        WeaponClass   weaponClass{ WeaponClass::Sword };  // kWeapon only
        WeaponHand    weaponHand{ WeaponHand::Both };     // kWeapon only
        std::uint32_t slotBit{ 0 };                       // kArmour only
        // kHeadPart only: the head-part slot, and the part the geometry was built from
        std::uint32_t headSlot{ 0 };
        StyleRefKey   headPart;
        // Traversal order, scoped to the key rather than the actor: within the
        // slot for armour and within the part for a head part.
        std::size_t   index{ 0 };  // feeds ChannelForShapeIndex
        std::string   name;        // the BSGeometry's own name, e.g. "Cloak"
        bool          dyeable{ false };  // false = its material feature is skipped
        DyeSkipReason reason{ DyeSkipReason::kNone };  // why not, when !dyeable
        // kEnvironmentMap, whether or not bDyeReflective currently lets it dye
        bool          reflective{ false };
        // The engine model this slot's geometry was cloned from, as an opaque number
        std::uintptr_t sourceId{ 0 };
    };

    // Which slot bit owns each slot's dye, once clones are folded together.
    // Indexed by bit; a bit that owns itself is its own entry.
    using DyeCloneOwners = std::array<std::uint32_t, kBitCount>;

    [[nodiscard]] inline DyeCloneOwners DyeCloneOwnersFrom(
        std::span<const std::uintptr_t> a_sourceIds) {
        DyeCloneOwners out{};
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            out[bit] = bit;
        }
        const auto n = a_sourceIds.size() < kBitCount ? a_sourceIds.size() : kBitCount;
        for (std::uint32_t bit = 0; bit < n; ++bit) {
            if (a_sourceIds[bit] == 0) {
                continue;  // unidentified: claims nothing and joins nothing
            }
            for (std::uint32_t lower = 0; lower < bit; ++lower) {
                if (a_sourceIds[lower] == a_sourceIds[bit]) {
                    out[bit] = out[lower];
                    break;
                }
            }
        }
        return out;
    }

    [[nodiscard]] inline DyeCloneOwners DyeCloneOwnersFromShapes(
        std::span<const ShapeInfo> a_shapes) {
        std::array<std::uintptr_t, kBitCount> sources{};
        for (const auto& s : a_shapes) {
            if (s.target != DyeTarget::kArmour) {
                continue;
            }
            if (s.slotBit < kBitCount && sources[s.slotBit] == 0) {
                sources[s.slotBit] = s.sourceId;
            }
        }
        return DyeCloneOwnersFrom(sources);
    }

    // Geometry the engine builds for a worn armour is named "<name> (<formID>)[<i>]/<name> (<formID>) [<weight>%]"
    [[nodiscard]] inline std::size_t EngineShapeFormIDs(std::string_view a_name,
                                                        std::uint32_t*   a_out,
                                                        std::size_t      a_max) {
        std::size_t found = 0;
        for (std::size_t i = 0; i < a_name.size() && found < a_max; ++i) {
            if (a_name[i] != '(') {
                continue;
            }
            std::size_t   j      = i + 1;
            std::uint32_t v      = 0;
            std::size_t   digits = 0;
            while (j < a_name.size() && digits < 8) {
                const char c = a_name[j];
                std::uint32_t d = 0;
                if (c >= '0' && c <= '9') {
                    d = static_cast<std::uint32_t>(c - '0');
                } else if (c >= 'A' && c <= 'F') {
                    d = static_cast<std::uint32_t>(c - 'A' + 10);
                } else if (c >= 'a' && c <= 'f') {
                    d = static_cast<std::uint32_t>(c - 'a' + 10);
                } else {
                    break;
                }
                v = (v << 4) | d;
                ++digits;
                ++j;
            }
            // Exactly eight digits and a closing paren, strictly: every letter in "abc" and "dead" is a hex digit, so a
            // looser rule would turn a parenthesised word in a nif-authored name into a form ID
            if (digits == 8 && j < a_name.size() && a_name[j] == ')') {
                a_out[found++] = v;
                i              = j;
            }
        }
        return found;
    }

    // The translation key for a reason, or null when there is nothing to say
    [[nodiscard]] inline constexpr const char* DyeSkipKey(DyeSkipReason a_reason) {
        switch (a_reason) {
            case DyeSkipReason::kHair:            return "$MFR_DyeSkip_Hair";
            case DyeSkipReason::kCharacterColour: return "$MFR_DyeSkip_Character";
            case DyeSkipReason::kEyes:            return "$MFR_DyeSkip_Eyes";
            case DyeSkipReason::kGlow:            return "$MFR_DyeSkip_Glow";
            case DyeSkipReason::kUnsupported:     return "$MFR_DyeSkip_Unsupported";
            case DyeSkipReason::kTorch:           return "$MFR_DyeSkip_Torch";
            case DyeSkipReason::kEyeSecondColour: return "$MFR_DyeSkip_EyeScleraBusy";
            case DyeSkipReason::kEyeNeedsIris:    return "$MFR_DyeSkip_EyeNeedsIris";
            case DyeSkipReason::kHairOwnColour:   return "$MFR_DyeSkip_HairOwnColour";
            case DyeSkipReason::kOffHandWeapon:
            // Nothing to say, on purpose
            case DyeSkipReason::kDecal:
            case DyeSkipReason::kReflectiveOff:
            case DyeSkipReason::kNone:            break;
        }
        return nullptr;
    }

    class Outfit {
    public:
        static constexpr std::uint32_t kBitCount = OS::kBitCount;

        std::string name;
        bool        favorite{ false };

        // Body dimension (OBody NG integration): a third dimension beside armour bits and weapon classes, but one
        // setting for the whole outfit rather than per slot
        std::string obodyPreset;                    // installed OBody name
        // Stable Fitting Room custom-preset identity
        std::string customBodyPresetId;
        ORefitMode  orefit{ ORefitMode::kDefault };
        PushUpMode  pushUp{ PushUpMode::kNone };
        HairMode    hair{ HairMode::kAuto };
        HairTint    hairTint{};
        // Per-outfit eye colour, same shape as hairTint: one RGB with a presence bit, cleared meaning leave her own
        // eyes alone
        HairTint    eyeTint{};
        // Per-outfit sclera colour, the other half of the eye pair: the iris mask splits an eye texture into the disc
        // and the white around it; eyeTint colours the disc and this the white
        HairTint    scleraTint{};
        // The eye's second colour
        HairTint    eyeTint2{};
        std::uint8_t eyeBlend{ 0 };
        // Per-outfit hair STYLE: the BGSHeadPart to wear, empty for "leave their own alone"
        StyleRefKey hairStyle{};
        // Per-outfit eye and brow type, on hairStyle's terms: a BGSHeadPart reference, empty meaning leave their own
        // alone, and not a slot entry
        StyleRefKey eyes{};
        StyleRefKey brows{};
        StyleRefKey facialHair{};
        // Head-part slots this load order invented: horns, cat ears, and anything else authored at a head-part type the
        // engine never named
        std::vector<CustomHeadPartRef> customHeadParts;

        // What this outfit names for a slot, or an empty key for "leave it alone"
        [[nodiscard]] StyleRefKey CustomHeadPart(std::uint32_t a_slot) const {
            for (const auto& part : customHeadParts) {
                if (part.slot == a_slot) {
                    return part.key;
                }
            }
            return {};
        }

        // Name a part for a slot, or clear it with an empty key
        void SetCustomHeadPart(std::uint32_t a_slot, StyleRefKey a_key) {
            for (auto it = customHeadParts.begin(); it != customHeadParts.end(); ++it) {
                if (it->slot == a_slot) {
                    if (a_key.Empty()) {
                        customHeadParts.erase(it);
                    } else {
                        it->key = std::move(a_key);
                    }
                    return;
                }
            }
            if (!a_key.Empty()) {
                customHeadParts.push_back(CustomHeadPartRef{ a_slot, std::move(a_key) });
            }
        }

        void SetStyle(std::uint32_t a_bit, StyleRefKey a_key) {
            if (a_bit >= kBitCount) return;
            entries_[a_bit] = { SlotEntry::Kind::kStyle, std::move(a_key) };
        }
        void SetHide(std::uint32_t a_bit) {
            if (a_bit >= kBitCount) return;
            // A hidden entry may retain the style it covers
            StyleRefKey covered;
            if (entries_[a_bit].kind == SlotEntry::Kind::kStyle ||
                entries_[a_bit].kind == SlotEntry::Kind::kHide) {
                covered = entries_[a_bit].style;
            }
            entries_[a_bit] = { SlotEntry::Kind::kHide, std::move(covered) };
        }
        // Persistence decoder seam: the armor wire format has always carried mod/form fields for Hide entries
        void SetHiddenWithRestore(std::uint32_t a_bit, StyleRefKey a_key) {
            if (a_bit >= kBitCount) return;
            entries_[a_bit] = { SlotEntry::Kind::kHide, std::move(a_key) };
        }
        void SetPassthrough(std::uint32_t a_bit) {
            if (a_bit >= kBitCount) return;
            entries_[a_bit] = {};
        }

        void SetDye(std::uint32_t a_bit, DyeChannelId a_channel, DyeChannel a_value) {
            if (a_bit >= kBitCount) return;
            if (static_cast<std::size_t>(a_channel) >= kDyeChannelCount) return;
            SlotDye staged = DyeFor(a_bit);
            staged.channels[static_cast<std::size_t>(a_channel)] = a_value;
            SetArmourDye(a_bit, entries_[a_bit].style, staged);
        }

        // Drop every colour stored against the garment currently in one slot, which is what "Reset piece" means
        void ClearDye(std::uint32_t a_bit) {
            if (a_bit >= kBitCount) return;
            const auto& key = entries_[a_bit].style;
            for (auto it = armourDyes_.begin(); it != armourDyes_.end(); ++it) {
                if (it->bit == a_bit && it->garment == key) {
                    armourDyes_.erase(it);
                    return;
                }
            }
        }

        // Decoder and paint seam: write a whole SlotDye against an explicit (slot, garment) key
        void SetArmourDye(std::uint32_t a_bit, const StyleRefKey& a_garment,
                          const SlotDye& a_dye) {
            if (a_bit >= kBitCount) return;
            for (auto it = armourDyes_.begin(); it != armourDyes_.end(); ++it) {
                if (it->bit == a_bit && it->garment == a_garment) {
                    if (a_dye.Any()) {
                        it->dye = a_dye;
                    } else {
                        armourDyes_.erase(it);
                    }
                    return;
                }
            }
            if (!a_dye.Any() || armourDyes_.size() >= kMaxArmourDyes) {
                return;
            }
            const auto at = std::lower_bound(
                armourDyes_.begin(), armourDyes_.end(), a_bit,
                [](const ArmourDyeEntry& a_e, std::uint32_t a_b) { return a_e.bit < a_b; });
            auto pos = at;
            while (pos != armourDyes_.end() && pos->bit == a_bit &&
                   (pos->garment.modName < a_garment.modName ||
                    (pos->garment.modName == a_garment.modName &&
                     pos->garment.localFormID < a_garment.localFormID))) {
                ++pos;
            }
            armourDyes_.insert(pos, ArmourDyeEntry{ a_bit, a_garment, a_dye });
        }

        [[nodiscard]] const SlotDye& DyeFor(std::uint32_t a_bit) const {
            static const SlotDye kNone{};
            if (a_bit >= kBitCount) {
                return kNone;
            }
            const auto& key = entries_[a_bit].style;
            for (const auto& e : armourDyes_) {
                if (e.bit == a_bit && e.garment == key) {
                    return e.dye;
                }
            }
            return kNone;
        }

        // Every stored armour colour, key included, in canonical order
        template <class F>
        void ForEachArmourDye(F&& a_fn) const {
            for (const auto& e : armourDyes_) {
                a_fn(e.bit, e.garment, e.dye);
            }
        }

        [[nodiscard]] std::size_t ArmourDyeCount() const { return armourDyes_.size(); }

        [[nodiscard]] bool AnyDye() const {
            for (const auto& e : armourDyes_) {
                if (e.dye.Any()) {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] const SlotEntry& EntryFor(std::uint32_t a_bit) const {
            static const SlotEntry kNone{};
            return a_bit < kBitCount ? entries_[a_bit] : kNone;
        }

        [[nodiscard]] std::uint32_t StyleMask() const { return MaskOf(SlotEntry::Kind::kStyle); }
        [[nodiscard]] std::uint32_t HideMask() const { return MaskOf(SlotEntry::Kind::kHide); }

        template <class F>
        void ForEachStyle(F&& a_fn) const {
            for (std::uint32_t b = 0; b < kBitCount; ++b) {
                if (entries_[b].kind == SlotEntry::Kind::kStyle) {
                    a_fn(b, entries_[b].style);
                }
            }
        }

        // Weapon dimension (weapon + quiver transmog, stage 1)
        void SetWeaponStyle(WeaponClass a_class, StyleRefKey a_key,
                            WeaponHand a_hand = WeaponHand::Both) {
            WeaponEntryStorage(a_class, a_hand) =
                SlotEntry{ SlotEntry::Kind::kStyle, std::move(a_key) };
        }
        void SetWeaponHide(WeaponClass a_class,
                           WeaponHand a_hand = WeaponHand::Both) {
            WeaponEntryStorage(a_class, a_hand) =
                SlotEntry{ SlotEntry::Kind::kHide, {} };
        }
        // For Both, passthrough clears the legacy class value
        void SetWeaponPassthrough(WeaponClass a_class,
                                  WeaponHand a_hand = WeaponHand::Both) {
            WeaponEntryStorage(a_class, a_hand) = SlotEntry{};
        }

        void SetWeaponStyleForSelection(
            WeaponClass a_class, StyleRefKey a_key, WeaponHand a_hand) {
            ClearOverridesForBothSelection(a_class, a_hand);
            SetWeaponStyle(a_class, std::move(a_key), a_hand);
        }
        void SetWeaponPassthroughForSelection(
            WeaponClass a_class, WeaponHand a_hand) {
            ClearOverridesForBothSelection(a_class, a_hand);
            SetWeaponPassthrough(a_class, a_hand);
        }

        void ClearWeaponHandOverride(WeaponClass a_class, WeaponHand a_hand) {
            if (a_hand == WeaponHand::Right) {
                rightWeaponEntries_[Idx(a_class)].reset();
            } else if (a_hand == WeaponHand::Left) {
                leftWeaponEntries_[Idx(a_class)].reset();
            }
        }

        // Stored value. For Right/Left with no override this returns
        // passthrough; use WeaponOverrideFor to distinguish inheritance.
        [[nodiscard]] const SlotEntry& WeaponEntryFor(
            WeaponClass a_class, WeaponHand a_hand = WeaponHand::Both) const {
            if (a_hand == WeaponHand::Right) {
                const auto& value = rightWeaponEntries_[Idx(a_class)];
                return value ? *value : kPassthroughWeapon_;
            }
            if (a_hand == WeaponHand::Left) {
                const auto& value = leftWeaponEntries_[Idx(a_class)];
                return value ? *value : kPassthroughWeapon_;
            }
            return weaponEntries_[Idx(a_class)];
        }

        [[nodiscard]] const std::optional<SlotEntry>& WeaponOverrideFor(
            WeaponClass a_class, WeaponHand a_hand) const {
            static const std::optional<SlotEntry> kNoOverride;
            if (a_hand == WeaponHand::Right) {
                return rightWeaponEntries_[Idx(a_class)];
            }
            if (a_hand == WeaponHand::Left) {
                return leftWeaponEntries_[Idx(a_class)];
            }
            return kNoOverride;
        }

        [[nodiscard]] const SlotEntry& ResolvedWeaponEntryFor(
            WeaponClass a_class, WeaponHand a_hand) const {
            if (SupportsHandOverrides(a_class) && a_hand != WeaponHand::Both) {
                const auto& over = WeaponOverrideFor(a_class, a_hand);
                if (over) {
                    return *over;
                }
            }
            return WeaponEntryFor(a_class);
        }

        void SetWeaponDye(WeaponClass a_class, DyeChannelId a_channel,
                          DyeChannel a_value, WeaponHand a_hand = WeaponHand::Both) {
            WeaponDyeStorage(a_class, a_hand)
                .channels[static_cast<std::size_t>(a_channel)] = a_value;
            PruneEmptyBothDye(a_class, a_hand);
        }

        // Drop every colour stored against one class and hand, for ClearDye's reason
        void ClearWeaponDye(WeaponClass a_class, WeaponHand a_hand = WeaponHand::Both) {
            if (a_hand == WeaponHand::Both) {
                EraseWeaponDye(a_class, a_hand);
                return;
            }
            WeaponDyeStorage(a_class, a_hand) = {};
        }

        // Drop the override itself, so the hand goes back to inheriting Both
        void ClearWeaponDyeHandOverride(WeaponClass a_class, WeaponHand a_hand) {
            if (a_hand != WeaponHand::Both) {
                EraseWeaponDye(a_class, a_hand);
            }
        }

        // Stored value. For Right/Left with no override this returns an empty
        // SlotDye; use WeaponDyeOverrideFor to distinguish inheritance.
        [[nodiscard]] const SlotDye& WeaponDyeFor(
            WeaponClass a_class, WeaponHand a_hand = WeaponHand::Both) const {
            const auto* found = FindWeaponDye(a_class, a_hand);
            return found ? *found : kNoWeaponDye_;
        }

        // nullptr means "inherits Both"
        [[nodiscard]] const SlotDye* WeaponDyeOverrideFor(
            WeaponClass a_class, WeaponHand a_hand) const {
            return a_hand == WeaponHand::Both ? nullptr
                                              : FindWeaponDye(a_class, a_hand);
        }

        // What actually paints on that hand
        [[nodiscard]] const SlotDye& ResolvedWeaponDyeFor(
            WeaponClass a_class, WeaponHand a_hand) const {
            if (SupportsHandOverrides(a_class) && a_hand != WeaponHand::Both) {
                if (const auto* over = WeaponDyeOverrideFor(a_class, a_hand)) {
                    return *over;
                }
            }
            return WeaponDyeFor(a_class);
        }

        [[nodiscard]] bool AnyWeaponDye() const {
            for (const auto& e : weaponDyes_) {
                if (e.dye.Any()) {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] const SlotDye& HeadPartDyeFor(std::uint32_t a_slot,
                                                    const StyleRefKey& a_part) const {
            if (const auto* found = FindHeadPartDye(a_slot, a_part)) {
                return *found;
            }
            return kNoHeadPartDye_;
        }

        void SetHeadPartDye(std::uint32_t a_slot, const StyleRefKey& a_part,
                            DyeChannelId a_channel, DyeChannel a_value) {
            // An empty part ref names nothing and must not be stored
            if (a_part.Empty()) {
                return;
            }
            auto& dye = HeadPartDyeStorage(a_slot, a_part);
            dye.channels[static_cast<std::size_t>(a_channel)] = a_value;
            if (!dye.Any()) {
                EraseHeadPartDye(a_slot, a_part);
            }
        }

        // Drop every colour stored against one part
        void ClearHeadPartDye(std::uint32_t a_slot, const StyleRefKey& a_part) {
            EraseHeadPartDye(a_slot, a_part);
        }

        // Everything a player would call the dyes, taken whole from another outfit: slot channels, weapon colours,
        // head-part colours and the eye tints
        void CopyDyeStateFrom(const Outfit& a_from) {
            // The armour colours are re-keyed onto this outfit's own garments, not copied
            armourDyes_.clear();
            for (std::uint32_t b = 0; b < kBitCount; ++b) {
                const auto& dye = a_from.DyeFor(b);
                if (dye.Any()) {
                    SetArmourDye(b, entries_[b].style, dye);
                }
            }
            weaponDyes_   = a_from.weaponDyes_;
            headPartDyes_ = a_from.headPartDyes_;
            eyeTint       = a_from.eyeTint;
            scleraTint    = a_from.scleraTint;
            eyeTint2      = a_from.eyeTint2;
            eyeBlend      = a_from.eyeBlend;
        }

        [[nodiscard]] bool AnyDyeState() const {
            if (AnyDye() || AnyHeadPartDye() || !weaponDyes_.empty()) {
                return true;
            }
            return eyeTint.set || scleraTint.set || eyeTint2.set;
        }

        [[nodiscard]] bool AnyHeadPartDye() const {
            for (const auto& e : headPartDyes_) {
                if (e.dye.Any()) {
                    return true;
                }
            }
            return false;
        }

        // Every stored head-part dye in canonical order: slot ascending, then plugin name, then local form id
        template <class F>
        void ForEachHeadPartDye(F&& a_fn) const {
            std::vector<const HeadPartDyeEntry*> sorted;
            sorted.reserve(headPartDyes_.size());
            for (const auto& e : headPartDyes_) {
                sorted.push_back(&e);
            }
            std::sort(sorted.begin(), sorted.end(),
                      [](const HeadPartDyeEntry* a_l, const HeadPartDyeEntry* a_r) {
                          if (a_l->slot != a_r->slot) {
                              return a_l->slot < a_r->slot;
                          }
                          if (a_l->part.modName != a_r->part.modName) {
                              return a_l->part.modName < a_r->part.modName;
                          }
                          return a_l->part.localFormID < a_r->part.localFormID;
                      });
            for (const auto* e : sorted) {
                a_fn(e->slot, e->part, e->dye);
            }
        }

        [[nodiscard]] std::size_t HeadPartDyeCount() const { return headPartDyes_.size(); }

        // Every stored weapon dye in canonical order: class ascending, then hand ascending, never insertion order
        template <class F>
        void ForEachWeaponDye(F&& a_fn) const {
            for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
                const auto cls = static_cast<WeaponClass>(i);
                for (std::size_t h = 0; h < kWeaponHandCount; ++h) {
                    const auto hand = static_cast<WeaponHand>(h);
                    if (const auto* found = FindWeaponDye(cls, hand)) {
                        a_fn(cls, hand, *found);
                    }
                }
            }
        }

        template <class F>
        void ForEachWeaponStyle(F&& a_fn) const {
            for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
                if (weaponEntries_[i].kind == SlotEntry::Kind::kStyle) {
                    a_fn(static_cast<WeaponClass>(i), weaponEntries_[i].style);
                }
                if (rightWeaponEntries_[i] &&
                    rightWeaponEntries_[i]->kind == SlotEntry::Kind::kStyle) {
                    a_fn(static_cast<WeaponClass>(i), rightWeaponEntries_[i]->style);
                }
                if (leftWeaponEntries_[i] &&
                    leftWeaponEntries_[i]->kind == SlotEntry::Kind::kStyle) {
                    a_fn(static_cast<WeaponClass>(i), leftWeaponEntries_[i]->style);
                }
            }
        }

    private:
        [[nodiscard]] std::uint32_t MaskOf(SlotEntry::Kind a_kind) const {
            std::uint32_t m = 0;
            for (std::uint32_t b = 0; b < kBitCount; ++b) {
                if (entries_[b].kind == a_kind) {
                    m |= (1u << b);
                }
            }
            return m;
        }

        static constexpr std::size_t Idx(WeaponClass a_class) {
            return static_cast<std::size_t>(a_class);
        }

        void ClearOverridesForBothSelection(
            WeaponClass a_class, WeaponHand a_hand) {
            if (a_hand == WeaponHand::Both) {
                rightWeaponEntries_[Idx(a_class)].reset();
                leftWeaponEntries_[Idx(a_class)].reset();
            }
        }

        SlotEntry& WeaponEntryStorage(WeaponClass a_class, WeaponHand a_hand) {
            if (a_hand == WeaponHand::Right) {
                auto& value = rightWeaponEntries_[Idx(a_class)];
                if (!value) value.emplace();
                return *value;
            }
            if (a_hand == WeaponHand::Left) {
                auto& value = leftWeaponEntries_[Idx(a_class)];
                if (!value) value.emplace();
                return *value;
            }
            return weaponEntries_[Idx(a_class)];
        }

        [[nodiscard]] const SlotDye* FindWeaponDye(WeaponClass a_class,
                                                   WeaponHand a_hand) const {
            for (const auto& e : weaponDyes_) {
                if (e.cls == a_class && e.hand == a_hand) {
                    return &e.dye;
                }
            }
            return nullptr;
        }

        SlotDye& WeaponDyeStorage(WeaponClass a_class, WeaponHand a_hand) {
            for (auto& e : weaponDyes_) {
                if (e.cls == a_class && e.hand == a_hand) {
                    return e.dye;
                }
            }
            weaponDyes_.push_back(WeaponDyeEntry{ a_class, a_hand, {} });
            return weaponDyes_.back().dye;
        }

        void EraseWeaponDye(WeaponClass a_class, WeaponHand a_hand) {
            for (std::size_t i = 0; i < weaponDyes_.size(); ++i) {
                if (weaponDyes_[i].cls == a_class && weaponDyes_[i].hand == a_hand) {
                    weaponDyes_.erase(weaponDyes_.begin() +
                                      static_cast<std::ptrdiff_t>(i));
                    return;
                }
            }
        }

        [[nodiscard]] const SlotDye* FindHeadPartDye(std::uint32_t a_slot,
                                                     const StyleRefKey& a_part) const {
            for (const auto& e : headPartDyes_) {
                if (e.slot == a_slot && e.part == a_part) {
                    return &e.dye;
                }
            }
            return nullptr;
        }

        SlotDye& HeadPartDyeStorage(std::uint32_t a_slot, const StyleRefKey& a_part) {
            for (auto& e : headPartDyes_) {
                if (e.slot == a_slot && e.part == a_part) {
                    return e.dye;
                }
            }
            headPartDyes_.push_back(HeadPartDyeEntry{ a_slot, a_part, {} });
            return headPartDyes_.back().dye;
        }

        void EraseHeadPartDye(std::uint32_t a_slot, const StyleRefKey& a_part) {
            for (std::size_t i = 0; i < headPartDyes_.size(); ++i) {
                if (headPartDyes_[i].slot == a_slot && headPartDyes_[i].part == a_part) {
                    headPartDyes_.erase(headPartDyes_.begin() +
                                        static_cast<std::ptrdiff_t>(i));
                    return;
                }
            }
        }

        // Keeps membership meaning "explicitly stored"
        void PruneEmptyBothDye(WeaponClass a_class, WeaponHand a_hand) {
            if (a_hand == WeaponHand::Both &&
                !WeaponDyeFor(a_class, WeaponHand::Both).Any()) {
                EraseWeaponDye(a_class, a_hand);
            }
        }

        std::array<SlotEntry, kBitCount>         entries_{};
        // Sparse and keyed by garment, which stops a restyle handing the old piece's colour to the new one
        std::vector<ArmourDyeEntry>              armourDyes_{};
        std::array<SlotEntry, kWeaponClassCount> weaponEntries_{};
        std::array<std::optional<SlotEntry>, kWeaponClassCount> rightWeaponEntries_{};
        std::array<std::optional<SlotEntry>, kWeaponClassCount> leftWeaponEntries_{};
        std::vector<WeaponDyeEntry>                             weaponDyes_{};
        // Sparse, and unlike the weapon one it could not be anything else: the slot numbers are chosen by whichever mod
        // claimed them, so there is no index space to lay an array over
        std::vector<HeadPartDyeEntry>                           headPartDyes_{};
        inline static const SlotEntry kPassthroughWeapon_{};
        inline static const SlotDye   kNoWeaponDye_{};
        inline static const SlotDye   kNoHeadPartDye_{};
    };

    // What the render override must do this pass
    struct DisplaySet {
        std::uint32_t styleMask{ 0 };
        std::uint32_t hideMask{ 0 };
        std::uint32_t hiddenBodySkinMask{ 0 };    // re-apply race skin ARMA here
        std::uint32_t hiddenAttachmentMask{ 0 };  // cull objects[slot].partClone here
        // No hiddenHeadPartMask: the worn-mask shim recomputes the mask from what is actually rendered
        HairMode      hair{ HairMode::kAuto };  // applied as one override on the worn mask
    };

    [[nodiscard]] inline DisplaySet ComputeDisplaySet(const Outfit& a_outfit,
                                                      std::uint32_t a_blocklist) {
        DisplaySet d;
        d.styleMask = a_outfit.StyleMask() & ~(a_blocklist | kNeverStyleMask);
        d.hideMask  = a_outfit.HideMask() & ~(a_blocklist | kNeverHideMask);

        d.hiddenBodySkinMask   = d.hideMask & kBodySkinMask;
        d.hiddenAttachmentMask = d.hideMask & ~kBodySkinMask;
        d.hair = a_outfit.hair;
        return d;
    }

    // Fold the body page's transient "show me this body bare" over a computed DisplaySet. nullopt means the view is
    // off, or this is not the actor being edited, and the DisplaySet is returned unchanged
    [[nodiscard]] inline DisplaySet BareBodyDisplay(
        DisplaySet a_display, std::optional<std::uint32_t> a_hideable) {
        if (!a_hideable) {
            return a_display;
        }
        // The styles go first and unconditionally: they are ours, need no
        // measurement, and on a bare character are the entire outfit.
        a_display.styleMask = 0;
        a_display.hideMask |= *a_hideable;
        a_display.hiddenBodySkinMask   = a_display.hideMask & kBodySkinMask;
        a_display.hiddenAttachmentMask = a_display.hideMask & ~kBodySkinMask;
        return a_display;
    }

    // Does the outfit's BODY dimension differ?
    [[nodiscard]] inline bool BodyDiffers(const Outfit& a_base, const Outfit& a_staged) {
        return a_base.obodyPreset != a_staged.obodyPreset ||
               a_base.customBodyPresetId != a_staged.customBodyPresetId ||
               a_base.orefit != a_staged.orefit ||
               a_base.pushUp != a_staged.pushUp;
    }

    // Does the outfit's hair override differ?
    [[nodiscard]] inline bool HairDiffers(const Outfit& a_base, const Outfit& a_staged) {
        return a_base.hair != a_staged.hair;
    }

    // Does the outfit's hair style differ?
    [[nodiscard]] inline bool HairStyleDiffers(const Outfit& a_base, const Outfit& a_staged) {
        return a_base.hairStyle != a_staged.hairStyle;
    }

    // Do the outfit's eye, brow or facial hair types differ?
    [[nodiscard]] inline bool HeadPartsDiffer(const Outfit& a_base, const Outfit& a_staged) {
        // The invented slots ride this predicate rather than getting their own
        return a_base.eyes != a_staged.eyes || a_base.brows != a_staged.brows ||
               a_base.facialHair != a_staged.facialHair ||
               a_base.customHeadParts != a_staged.customHeadParts;
    }

    // Does the outfit's hair colour differ?
    [[nodiscard]] inline bool HairTintDiffers(const Outfit& a_base, const Outfit& a_staged) {
        const auto& x = a_base.hairTint;
        const auto& y = a_staged.hairTint;
        if (x.set != y.set) {
            return true;
        }
        if (!x.set) {
            return false;  // both disabled: the channels underneath are dead data
        }
        return x.r != y.r || x.g != y.g || x.b != y.b;
    }

    // Does the outfit's eye colour differ?
    [[nodiscard]] inline bool EyeTintDiffers(const Outfit& a_base, const Outfit& a_staged) {
        const auto same = [](const HairTint& x, const HairTint& y) {
            if (x.set != y.set) {
                return false;
            }
            if (!x.set) {
                return true;
            }
            return x.r == y.r && x.g == y.g && x.b == y.b;
        };
        if (!same(a_base.eyeTint, a_staged.eyeTint) ||
            !same(a_base.scleraTint, a_staged.scleraTint) ||
            !same(a_base.eyeTint2, a_staged.eyeTint2)) {
            return true;
        }
        const bool paints = a_base.eyeTint.set || a_staged.eyeTint.set ||
                            a_base.scleraTint.set || a_staged.scleraTint.set ||
                            a_base.eyeTint2.set || a_staged.eyeTint2.set;
        return paints && a_base.eyeBlend != a_staged.eyeBlend;
    }

    // Do two channel arrays differ?
    [[nodiscard]] inline bool DyeChannelsDiffer(
        const std::array<DyeChannel, kDyeChannelCount>& a_x,
        const std::array<DyeChannel, kDyeChannelCount>& a_y) {
        for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
            if (a_x[c].set != a_y[c].set) {
                return true;
            }
            if (a_x[c].set && !(a_x[c] == a_y[c])) {
                return true;
            }
        }
        return false;
    }

    // Does any head-part colour differ between two outfits?
    [[nodiscard]] inline bool HeadPartDyeDiffers(const Outfit& a_base,
                                                 const Outfit& a_staged) {
        bool differs = false;
        const auto compare = [&differs](const Outfit& a_from, const Outfit& a_against) {
            a_from.ForEachHeadPartDye([&](std::uint32_t a_slot, const StyleRefKey& a_part,
                                         const SlotDye& a_dye) {
                if (DyeChannelsDiffer(a_dye.channels,
                                      a_against.HeadPartDyeFor(a_slot, a_part).channels)) {
                    differs = true;
                }
            });
        };
        compare(a_base, a_staged);
        compare(a_staged, a_base);
        return differs;
    }

    // Does either outfit's dye differ?
    [[nodiscard]] inline bool DyeDiffers(const Outfit& a_base, const Outfit& a_staged) {
        for (std::uint32_t bit = 0; bit < Outfit::kBitCount; ++bit) {
            if (DyeChannelsDiffer(a_base.DyeFor(bit).channels,
                                  a_staged.DyeFor(bit).channels)) {
                return true;
            }
        }
        if (HeadPartDyeDiffers(a_base, a_staged)) {
            return true;
        }
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto cls = static_cast<WeaponClass>(i);
            for (std::size_t h = 0; h < kWeaponHandCount; ++h) {
                const auto hand = static_cast<WeaponHand>(h);
                if (DyeChannelsDiffer(a_base.WeaponDyeFor(cls, hand).channels,
                                      a_staged.WeaponDyeFor(cls, hand).channels)) {
                    return true;
                }
            }
        }
        return false;
    }

    // How many dye channels committing a_staged over a_base actually paints: the producer behind the "channelsDyed"
    // deed, which gates 36 of 318 colours
    [[nodiscard]] inline std::uint32_t ChangedDyeChannelCount(
        const Outfit& a_base, const Outfit& a_staged) {
        std::uint32_t n = 0;
        for (std::uint32_t bit = 0; bit < Outfit::kBitCount; ++bit) {
            const auto& x = a_base.DyeFor(bit).channels;
            const auto& y = a_staged.DyeFor(bit).channels;
            for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                if (y[c].set && !SameDyeColour(x[c], y[c])) {
                    ++n;
                }
            }
        }
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto cls = static_cast<WeaponClass>(i);
            for (std::size_t h = 0; h < kWeaponHandCount; ++h) {
                const auto hand = static_cast<WeaponHand>(h);
                if (hand != WeaponHand::Both && !SupportsHandOverrides(cls)) {
                    continue;
                }
                const auto& x = a_base.WeaponDyeFor(cls, hand).channels;
                const auto& y = a_staged.WeaponDyeFor(cls, hand).channels;
                for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                    if (y[c].set && !SameDyeColour(x[c], y[c])) {
                        ++n;
                    }
                }
            }
        }
        a_staged.ForEachHeadPartDye([&](std::uint32_t a_slot, const StyleRefKey& a_part,
                                        const SlotDye& a_dye) {
            const auto& was = a_base.HeadPartDyeFor(a_slot, a_part).channels;
            for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                if (a_dye.channels[c].set && !SameDyeColour(was[c], a_dye.channels[c])) {
                    ++n;
                }
            }
        });
        return n;
    }

    // True when the outfit says anything at all about the body.
    [[nodiscard]] inline bool AnyBodyEntry(const Outfit& a_outfit) {
        return !a_outfit.obodyPreset.empty() ||
               !a_outfit.customBodyPresetId.empty() ||
               a_outfit.orefit != ORefitMode::kDefault ||
               a_outfit.pushUp != PushUpMode::kNone;
    }

    // Resolve the stored ORefit setting against the torso the player actually sees
    [[nodiscard]] inline ORefitMode ResolveAutoORefit(
        ORefitMode a_configured, std::uint32_t a_styleMask,
        std::uint32_t a_hideMask, std::uint32_t a_realWornMask,
        bool a_globalORefitEnabled = true, bool a_requireWornForStyles = false) {
        if (a_configured == ORefitMode::kFollowOBody) {
            return ORefitMode::kDefault;
        }
        if (a_configured != ORefitMode::kDefault) {
            return a_configured;
        }
        const auto changed = (a_styleMask | a_hideMask) & kORefitTorsoMask;
        if (changed == 0 || !a_globalORefitEnabled) {
            return ORefitMode::kDefault;
        }
        // The styled bits only count while something real is under them.
        const auto stylesShow =
            (!a_requireWornForStyles || (a_realWornMask & a_styleMask) != 0)
                ? a_styleMask
                : 0u;
        const auto visible = (stylesShow |
                              (a_realWornMask & ~(a_styleMask | a_hideMask))) &
                             kORefitTorsoMask;
        return visible != 0 ? ORefitMode::kForceOn : ORefitMode::kForceOff;
    }

    // True when the outfit styles or hides ANY weapon class - hiding counts
    [[nodiscard]] inline bool AnyWeaponEntry(const Outfit& a_outfit) {
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto wc = static_cast<WeaponClass>(i);
            if (a_outfit.WeaponEntryFor(wc).kind != SlotEntry::Kind::kPassthrough ||
                a_outfit.WeaponOverrideFor(wc, WeaponHand::Right).has_value() ||
                a_outfit.WeaponOverrideFor(wc, WeaponHand::Left).has_value()) {
                return true;
            }
        }
        return false;
    }

    // Build the player's transient mannequin look while editing a follower
    [[nodiscard]] inline Outfit MakeMannequinPreview(
        const Outfit& a_follower, std::uint32_t a_blocklist) {
        Outfit out = a_follower;
        const std::uint32_t cannotHide = kNeverHideMask | a_blocklist;
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            if (((cannotHide >> bit) & 1u) == 0 &&
                out.EntryFor(bit).kind == SlotEntry::Kind::kPassthrough) {
                out.SetHide(bit);
            }
        }
        return out;
    }

    // Build the render-only source for the player mannequin while editing a follower
    [[nodiscard]] inline Outfit ComposeMannequinSource(
        bool a_actualGear, const Outfit& a_equipped, const Outfit& a_staged) {
        if (a_actualGear) {
            return a_equipped;
        }
        Outfit out = a_equipped;
        out.name   = a_staged.name;
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            const auto& entry = a_staged.EntryFor(bit);
            if (entry.kind == SlotEntry::Kind::kStyle) {
                out.SetStyle(bit, entry.style);
            } else if (entry.kind == SlotEntry::Kind::kHide) {
                out.SetHide(bit);
            }
        }
        for (std::size_t i = 0; i < kWeaponClassCount; ++i) {
            const auto cls   = static_cast<WeaponClass>(i);
            const auto& entry = a_staged.WeaponEntryFor(cls);
            if (entry.kind != SlotEntry::Kind::kPassthrough) {
                out.ClearWeaponHandOverride(cls, WeaponHand::Right);
                out.ClearWeaponHandOverride(cls, WeaponHand::Left);
            }
            if (entry.kind == SlotEntry::Kind::kStyle) {
                out.SetWeaponStyle(cls, entry.style);
            } else if (entry.kind == SlotEntry::Kind::kHide) {
                out.SetWeaponHide(cls);
            }
            for (const auto hand : { WeaponHand::Right, WeaponHand::Left }) {
                if (const auto& over = a_staged.WeaponOverrideFor(cls, hand);
                    over) {
                    if (over->kind == SlotEntry::Kind::kStyle) {
                        out.SetWeaponStyle(cls, over->style, hand);
                    } else if (over->kind == SlotEntry::Kind::kHide) {
                        out.SetWeaponHide(cls, hand);
                    } else {
                        out.SetWeaponPassthrough(cls, hand);
                    }
                }
            }
        }
        // Body settings belong to the staged follower outfit
        out.obodyPreset       = a_staged.obodyPreset;
        out.customBodyPresetId = a_staged.customBodyPresetId;
        out.orefit             = a_staged.orefit;
        return out;
    }

    // True when the two slot entries render differently (drives the Apply
    // cost: a slot that returns to its baseline value costs nothing).
    [[nodiscard]] inline bool SlotDiffers(const SlotEntry& a, const SlotEntry& b) {
        return a.kind != b.kind ||
               (a.kind == SlotEntry::Kind::kStyle && !(a.style == b.style));
    }

    // How many slots the staged outfit changes vs. the committed baseline - armor bits then weapon classes, same
    // SlotDiffers predicate for both
    [[nodiscard]] inline std::uint32_t ChangedSlotCount(const Outfit& a_base,
                                                        const Outfit& a_staged) {
        std::uint32_t n = 0;
        for (std::uint32_t b = 0; b < kBitCount; ++b) {
            if (SlotDiffers(a_base.EntryFor(b), a_staged.EntryFor(b))) {
                ++n;
            }
        }
        for (std::size_t c = 0; c < kWeaponClassCount; ++c) {
            const auto wc = static_cast<WeaponClass>(c);
            if (SlotDiffers(a_base.WeaponEntryFor(wc), a_staged.WeaponEntryFor(wc))) {
                ++n;
            }
            for (const auto hand : { WeaponHand::Right, WeaponHand::Left }) {
                const auto& before = a_base.WeaponOverrideFor(wc, hand);
                const auto& after  = a_staged.WeaponOverrideFor(wc, hand);
                if (before.has_value() != after.has_value() ||
                    (before && after && SlotDiffers(*before, *after))) {
                    ++n;
                }
            }
        }
        return n;
    }

    [[nodiscard]] inline std::uint32_t BillableSlotCount(const Outfit& a_base,
                                                         const Outfit& a_staged) {
        const auto billable = [](const SlotEntry& a_before, const SlotEntry& a_after) {
            return SlotDiffers(a_before, a_after) &&
                   a_after.kind != SlotEntry::Kind::kPassthrough;
        };
        std::uint32_t n = 0;
        for (std::uint32_t b = 0; b < kBitCount; ++b) {
            n += billable(a_base.EntryFor(b), a_staged.EntryFor(b)) ? 1u : 0u;
        }
        for (std::size_t c = 0; c < kWeaponClassCount; ++c) {
            const auto wc = static_cast<WeaponClass>(c);
            n += billable(a_base.WeaponEntryFor(wc), a_staged.WeaponEntryFor(wc)) ? 1u : 0u;
            for (const auto hand : { WeaponHand::Right, WeaponHand::Left }) {
                const auto& before = a_base.WeaponOverrideFor(wc, hand);
                const auto& after  = a_staged.WeaponOverrideFor(wc, hand);
                if (!after.has_value()) {
                    continue;
                }
                if (!before.has_value() || SlotDiffers(*before, *after)) {
                    n += after->kind != SlotEntry::Kind::kPassthrough ? 1u : 0u;
                }
            }
        }
        return n;
    }

    // How many appearance dimensions differ: the ones that stage with zero changed slots
    [[nodiscard]] inline std::uint32_t ChangedLookCount(const Outfit& a_base,
                                                        const Outfit& a_staged) {
        // "Leave it alone" for each dimension: the value that means the character wears their own
        const bool bodyBare = a_staged.obodyPreset.empty() &&
                              a_staged.customBodyPresetId.empty() &&
                              a_staged.orefit == ORefitMode::kDefault;
        std::uint32_t n = 0;
        n += (BodyDiffers(a_base, a_staged) && !bodyBare) ? 1u : 0u;
        n += (HairDiffers(a_base, a_staged) && a_staged.hair != HairMode::kAuto) ? 1u : 0u;
        n += (HairStyleDiffers(a_base, a_staged) && !a_staged.hairStyle.Empty()) ? 1u : 0u;
        n += (HairTintDiffers(a_base, a_staged) && a_staged.hairTint.set) ? 1u : 0u;
        // The eye colours are billed like the hair colour: a look when the staged side names one, free when the edit
        // puts her own colour back
        const auto tintDiffers = [](const HairTint& x, const HairTint& y) {
            if (x.set != y.set) {
                return true;
            }
            return x.set && (x.r != y.r || x.g != y.g || x.b != y.b);
        };
        n += (tintDiffers(a_base.eyeTint, a_staged.eyeTint) && a_staged.eyeTint.set) ? 1u
                                                                                     : 0u;
        n += (tintDiffers(a_base.scleraTint, a_staged.scleraTint) &&
              a_staged.scleraTint.set)
                 ? 1u
                 : 0u;
        n += (tintDiffers(a_base.eyeTint2, a_staged.eyeTint2) && a_staged.eyeTint2.set)
                 ? 1u
                 : 0u;
        n += (a_base.eyes != a_staged.eyes && !a_staged.eyes.Empty()) ? 1u : 0u;
        n += (a_base.brows != a_staged.brows && !a_staged.brows.Empty()) ? 1u : 0u;
        n += (a_base.facialHair != a_staged.facialHair && !a_staged.facialHair.Empty())
                 ? 1u
                 : 0u;
        return n;
    }

    // The price of pending edits, not merely a structural difference between two outfit values
    [[nodiscard]] inline std::uint64_t PendingCost(bool          a_hasPendingEdits,
                                                   bool          a_charging,
                                                   std::uint32_t a_changedSlots,
                                                   std::uint32_t a_costPerSlot,
                                                   std::uint32_t a_changedDyes,
                                                   std::uint32_t a_costPerDye,
                                                   std::uint32_t a_changedLooks,
                                                   std::uint32_t a_costPerLook) {
        if (!a_hasPendingEdits || !a_charging) {
            return 0;
        }
        return std::uint64_t(a_changedSlots) * a_costPerSlot +
               std::uint64_t(a_changedDyes) * a_costPerDye +
               std::uint64_t(a_changedLooks) * a_costPerLook;
    }

    // Empty one slot: its entry and the colours stored against it, as one mutation
    inline void ClearSlot(Outfit& a_outfit, std::uint32_t a_bit) {
        a_outfit.SetPassthrough(a_bit);
        a_outfit.ClearDye(a_bit);
    }

    // What a slot's clone group actually paints: the owner's own colours, with any channel the owner never set filled
    // from the other bits in the group, lowest first
    [[nodiscard]] inline SlotDye ResolvedSlotDye(const Outfit&         a_outfit,
                                                 const DyeCloneOwners& a_owners,
                                                 std::uint32_t         a_bit) {
        if (a_bit >= kBitCount) {
            return {};
        }
        const auto owner = a_owners[a_bit];
        SlotDye    out   = a_outfit.DyeFor(owner);
        for (std::uint32_t b = owner + 1; b < kBitCount; ++b) {
            if (a_owners[b] != owner) {
                continue;
            }
            const auto& donor = a_outfit.DyeFor(b);
            for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                if (!out.channels[c].set && donor.channels[c].set) {
                    out.channels[c] = donor.channels[c];
                }
            }
        }
        return out;
    }

    // Fold every clone group's colours onto its owner and empty the rest
    inline bool CollapseCloneDyes(Outfit& a_outfit, const DyeCloneOwners& a_owners) {
        bool changed = false;
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            const auto owner = a_owners[bit];
            if (owner == bit || !a_outfit.DyeFor(bit).Any()) {
                continue;
            }
            const auto merged = ResolvedSlotDye(a_outfit, a_owners, bit);
            for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                a_outfit.SetDye(owner, static_cast<DyeChannelId>(c), merged.channels[c]);
            }
            a_outfit.ClearDye(bit);
            changed = true;
        }
        return changed;
    }

    // Reversible hide toggle for the editor's per-slot Hide/Show button
    inline void ToggleHideSlot(Outfit& a_staged, std::uint32_t a_bit) {
        if (a_bit >= kBitCount) {
            return;
        }
        if (a_staged.EntryFor(a_bit).kind == SlotEntry::Kind::kHide) {
            const StyleRefKey covered = a_staged.EntryFor(a_bit).style;
            if (!covered.Empty()) {
                a_staged.SetStyle(a_bit, covered);
            } else {
                a_staged.SetPassthrough(a_bit);
            }
        } else {
            a_staged.SetHide(a_bit);
        }
    }

    // The editor's bulk Hide All / Show All, over an explicit mask of the slots the row list is willing to touch (its
    // own table, less the never-hide slots and the INI blocklist)
    inline bool AllSlotsHidden(const Outfit& a_staged, std::uint32_t a_bits) {
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            if (!((a_bits >> bit) & 1u)) {
                continue;
            }
            if (a_staged.EntryFor(bit).kind != SlotEntry::Kind::kHide) {
                return false;
            }
        }
        return true;
    }

    inline void HideSlots(Outfit& a_staged, std::uint32_t a_bits) {
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            if ((a_bits >> bit) & 1u) {
                a_staged.SetHide(bit);  // keeps the style it covers
            }
        }
    }

    // Only hidden slots move
    inline void ShowSlots(Outfit& a_staged, std::uint32_t a_bits) {
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            if (((a_bits >> bit) & 1u) &&
                a_staged.EntryFor(bit).kind == SlotEntry::Kind::kHide) {
                ToggleHideSlot(a_staged, bit);  // hands the covered style back
            }
        }
    }

    // Bounded undo/redo timeline for the editor's staged outfit: a linear list of snapshots with a cursor
    class EditHistory {
    public:
        static constexpr std::size_t kCap = 20;  // bounded so a long session can't grow unbounded

        void Reset(const Outfit& a_initial) {
            states_.assign(1, a_initial);
            cursor_ = 0;
        }

        // a_amend replaces the newest step rather than adding one, for the
        // rest of a drag whose first change already added it
        void Record(const Outfit& a_next, bool a_amend = false) {
            if (states_.empty()) {  // never Reset: treat this as the seed
                states_.push_back(a_next);
                cursor_ = 0;
                return;
            }
            if (!SlotsDiffer(states_[cursor_], a_next)) {
                return;  // idempotent edit (e.g. re-picking the selected style)
            }
            if (a_amend && cursor_ > 0 && cursor_ + 1 == states_.size()) {
                states_[cursor_] = a_next;
                return;
            }
            states_.resize(cursor_ + 1);  // a new edit drops any redo tail
            states_.push_back(a_next);
            cursor_ = states_.size() - 1;
            if (states_.size() > kCap) {
                const std::size_t drop = states_.size() - kCap;
                states_.erase(states_.begin(),
                              states_.begin() + static_cast<std::ptrdiff_t>(drop));
                cursor_ -= drop;
            }
        }

        [[nodiscard]] bool CanUndo() const { return cursor_ > 0; }
        [[nodiscard]] bool CanRedo() const { return cursor_ + 1 < states_.size(); }

        const Outfit& Undo() {
            if (CanUndo()) {
                --cursor_;
            }
            return Current();
        }
        const Outfit& Redo() {
            if (CanRedo()) {
                ++cursor_;
            }
            return Current();
        }

        [[nodiscard]] const Outfit& Current() const {
            static const Outfit kEmpty;
            return states_.empty() ? kEmpty : states_[cursor_];
        }
        [[nodiscard]] std::size_t Size() const { return states_.size(); }

    private:
        // Two outfits differ as edits iff any slot (armour bit or weapon class) renders differently, structurally the
        // predicate ChangedSlotCount uses, so history and Apply cost agree
        static bool SlotsDiffer(const Outfit& a, const Outfit& b) {
            return ChangedSlotCount(a, b) != 0 || BodyDiffers(a, b) ||
                   HairDiffers(a, b) || HairTintDiffers(a, b) ||
                   HairStyleDiffers(a, b) || DyeDiffers(a, b) ||
                   HeadPartsDiffer(a, b) || EyeTintDiffers(a, b);
        }

        std::vector<Outfit> states_;
        std::size_t         cursor_{ 0 };
    };

    class OutfitLibrary {
    public:
        [[nodiscard]] std::size_t Count() const { return outfits_.size(); }
        [[nodiscard]] int         ActiveIndex() const { return active_; }

        // Invalidated by Create()/Remove(); do not hold across calls.
        [[nodiscard]] Outfit*       At(std::size_t i) { return i < outfits_.size() ? &outfits_[i] : nullptr; }
        [[nodiscard]] const Outfit* At(std::size_t i) const { return i < outfits_.size() ? &outfits_[i] : nullptr; }

        [[nodiscard]] const Outfit* Active() const {
            return active_ >= 0 ? At(static_cast<std::size_t>(active_)) : nullptr;
        }

        // Returns the new index, or -1 if the saved-outfit cap is reached.
        int Create(std::string a_name) {
            if (outfits_.size() >= kMaxOutfits) {
                return -1;
            }
            Outfit o;
            o.name = std::move(a_name);
            outfits_.push_back(std::move(o));
            return static_cast<int>(outfits_.size()) - 1;
        }

        void Rename(std::size_t i, std::string a_name) {
            if (auto* o = At(i)) {
                o->name = std::move(a_name);
            }
        }

        void Remove(std::size_t i) {
            if (i >= outfits_.size()) {
                return;
            }
            outfits_.erase(outfits_.begin() + static_cast<std::ptrdiff_t>(i));
            if (active_ == static_cast<int>(i)) {
                active_ = -1;
            } else if (active_ > static_cast<int>(i)) {
                --active_;
            }
        }

        // Remove one saved outfit and keep the library on the nearest remaining saved outfit when the removed entry was
        // active
        int RemoveAndSelectNeighbor(std::size_t i) {
            if (i >= outfits_.size()) {
                return active_;
            }
            const bool removedActive = active_ == static_cast<int>(i);
            Remove(i);
            if (removedActive && !outfits_.empty()) {
                Activate(std::min(i, outfits_.size() - 1));
            }
            return active_;
        }

        void Activate(std::size_t i) {
            if (i < outfits_.size()) {
                active_ = static_cast<int>(i);
            }
        }
        void Deactivate() { active_ = -1; }

        // Quick-switch treats immutable Equipped gear as logical tab zero, then every saved outfit in library order
        int CycleIncludingEquipped(bool a_next) {
            const int next =
                OutfitTabs::Cycle(active_, static_cast<int>(outfits_.size()), a_next);
            if (next < 0) {
                Deactivate();
            } else {
                Activate(static_cast<std::size_t>(next));
            }
            return active_;
        }

        // Move the outfit at a_from so it sits at index a_to; the active
        // outfit follows its entry.
        void Move(std::size_t a_from, std::size_t a_to) {
            if (a_from >= outfits_.size() || a_to >= outfits_.size() || a_from == a_to) {
                return;
            }
            auto moved = std::move(outfits_[a_from]);
            outfits_.erase(outfits_.begin() + static_cast<std::ptrdiff_t>(a_from));
            outfits_.insert(outfits_.begin() + static_cast<std::ptrdiff_t>(a_to),
                            std::move(moved));
            const int from = static_cast<int>(a_from), to = static_cast<int>(a_to);
            if (active_ == from) {
                active_ = to;
            } else if (from < to && active_ > from && active_ <= to) {
                --active_;
            } else if (to < from && active_ >= to && active_ < from) {
                ++active_;
            }
        }
        void Clear() {
            outfits_.clear();
            active_ = -1;
        }

        [[nodiscard]] std::vector<Outfit>&       All() { return outfits_; }
        [[nodiscard]] const std::vector<Outfit>& All() const { return outfits_; }

    private:
        std::vector<Outfit> outfits_;
        int                 active_{ -1 };
    };
}  // namespace OS
