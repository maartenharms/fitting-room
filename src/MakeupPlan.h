#pragma once

#include "OverlayPlan.h"       // Rgb, PackTint, AlphaByte, ClampAlpha, DisplayName
#include "OverlayTransform.h"  // A layer's art can be offset, and it bakes

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Makeup is the head's tint mask layers, and it is a different system from the [Ovl] overlay nodes OverlayPlan
// describes
namespace OS::MakeupPlan {
    enum class Type : std::uint32_t {
        kFreckles = 0,
        kLips,
        kCheeks,
        kEyeliner,
        kUpperEyeSocket,
        kLowerEyeSocket,
        kSkinTone,
        kWarPaint,
        kFrownLines,
        kLowerCheeks,
        kNose,
        kChin,
        kNeck,
        kForehead,
        kDirt,

        kTotal
    };

    inline constexpr std::size_t kTypeCount = static_cast<std::size_t>(Type::kTotal);

    struct TypeInfo {
        Type        type;
        const char* id;        // stable, for logs and saved state
        const char* labelKey;  // translation key
    };

    inline constexpr std::array<TypeInfo, kTypeCount> kTypes{ {
        { Type::kFreckles, "freckles", "$MFR_Mk_Freckles" },
        { Type::kLips, "lips", "$MFR_Mk_Lips" },
        { Type::kCheeks, "cheeks", "$MFR_Mk_Cheeks" },
        { Type::kEyeliner, "eyeliner", "$MFR_Mk_Eyeliner" },
        { Type::kUpperEyeSocket, "uppereye", "$MFR_Mk_UpperEye" },
        { Type::kLowerEyeSocket, "lowereye", "$MFR_Mk_LowerEye" },
        { Type::kSkinTone, "skintone", "$MFR_Mk_SkinTone" },
        { Type::kWarPaint, "warpaint", "$MFR_Mk_WarPaint" },
        { Type::kFrownLines, "frownlines", "$MFR_Mk_FrownLines" },
        { Type::kLowerCheeks, "lowercheeks", "$MFR_Mk_LowerCheeks" },
        { Type::kNose, "nose", "$MFR_Mk_Nose" },
        { Type::kChin, "chin", "$MFR_Mk_Chin" },
        { Type::kNeck, "neck", "$MFR_Mk_Neck" },
        { Type::kForehead, "forehead", "$MFR_Mk_Forehead" },
        { Type::kDirt, "dirt", "$MFR_Mk_Dirt" },
    } };

    [[nodiscard]] inline constexpr bool KnownType(std::uint32_t a_type) {
        return a_type < kTypeCount;
    }

    [[nodiscard]] inline const char* LabelKeyFor(std::uint32_t a_type) {
        return KnownType(a_type) ? kTypes[a_type].labelKey : "$MFR_Mk_Other";
    }

    [[nodiscard]] inline const char* IdFor(std::uint32_t a_type) {
        return KnownType(a_type) ? kTypes[a_type].id : "other";
    }

    // ---- what kind of slot a type is, which is not a naming exercise --------
    enum class Category : std::uint8_t {
        kFace,      // one slot, race texture, colour only
        kWarPaint,  // the makeup packs' own library
        kDirt,      // its own small library
        kOther
    };

    // Type 0 is a slot with no TINP at all, and it is decorative
    [[nodiscard]] inline constexpr Category CategoryOf(std::uint32_t a_type) {
        switch (static_cast<Type>(a_type)) {
        case Type::kWarPaint:
            return Category::kWarPaint;
        case Type::kDirt:
            return Category::kDirt;
        case Type::kLips:
        case Type::kCheeks:
        case Type::kEyeliner:
        case Type::kUpperEyeSocket:
        case Type::kLowerEyeSocket:
        case Type::kSkinTone:
        case Type::kFrownLines:
        case Type::kLowerCheeks:
        case Type::kNose:
        case Type::kChin:
        case Type::kNeck:
        case Type::kForehead:
            return Category::kFace;
        default:
            return Category::kOther;
        }
    }

    // A face slot has no texture picker, and this is the rule the whole split exists to carry
    [[nodiscard]] inline constexpr bool AllowsTexture(Category a_category) {
        return a_category != Category::kFace;
    }

    [[nodiscard]] inline constexpr bool AllowsClear(Category a_category) {
        return a_category != Category::kFace;
    }

    inline constexpr std::size_t kCategoryCount = 4;

    [[nodiscard]] inline constexpr std::size_t CategoryIndex(Category a_category) {
        return static_cast<std::size_t>(a_category);
    }

    struct CategoryInfo {
        Category    category;
        const char* id;
        const char* labelKey;
    };

    inline constexpr std::array<CategoryInfo, kCategoryCount> kCategories{ {
        { Category::kFace, "face", "$MFR_Mk_Face" },
        { Category::kWarPaint, "warpaint", "$MFR_Mk_WarPaintSection" },
        { Category::kDirt, "dirt", "$MFR_Mk_DirtSection" },
        { Category::kOther, "other", "$MFR_Mk_OtherSection" },
    } };

    [[nodiscard]] inline const char* CategoryLabelKey(Category a_category) {
        return kCategories[CategoryIndex(a_category)].labelKey;
    }

    [[nodiscard]] inline const char* CategoryId(Category a_category) {
        return kCategories[CategoryIndex(a_category)].id;
    }

    // ---- what one layer holds -----------------------------------------------
    struct LayerState {
        bool             hasTexture{ false };
        std::string      texture;
        OverlayPlan::Rgb tint{};
        // 0 to 1. The engine's float alpha, and the top byte of its colour over
        // 255. Zero is a layer that is off rather than a layer that is black.
        float            strength{ 0.0f };
        // ---- where the art sits ---------------------------------------------
        OverlayTransform::Transform transform;

        friend bool operator==(const LayerState&, const LayerState&) = default;
    };

    // What a layer's mask should hold for a state: the source, or the bake of it
    [[nodiscard]] inline std::string WirePath(const LayerState& a_state) {
        if (!a_state.hasTexture || a_state.texture.empty()) {
            return {};
        }
        if (OverlayTransform::IsIdentity(a_state.transform)) {
            return a_state.texture;
        }
        return OverlayTransform::BakedPath(a_state.texture, a_state.transform);
    }

    // One slot on the page, in the order the engine's list holds them.
    struct Layer {
        std::uint32_t index{ 0 };  // position in the player's tint list
        std::uint32_t type{ 0 };

        friend bool operator==(const Layer&, const Layer&) = default;
    };

    // A layer is off when its strength is zero, not when it has no texture
    [[nodiscard]] inline bool Occupied(const LayerState& a_state) {
        return a_state.strength > 0.0f;
    }

    inline constexpr std::string_view kLiveFaceBakeName = "Player face tint";

    [[nodiscard]] inline constexpr bool IsLiveFaceBake(std::string_view a_name) {
        return a_name == kLiveFaceBakeName;
    }

    // ---- when the watch looks, and how often ---------------------------------
    inline constexpr int kFaceLookSpacingMs    = 500;
    inline constexpr int kFaceWriteFirstLookMs = 500;
    inline constexpr int kFaceBuildFirstLookMs = 500;
    inline constexpr int kFaceLookCount        = 12;

    // How long a cycle armed at a_firstMs stays alive
    [[nodiscard]] inline constexpr int FaceWatchWindowMs(int a_firstMs) {
        return a_firstMs + kFaceLookSpacingMs * (kFaceLookCount - 1);
    }

    // How long the watch stays quiet after we apply a face on purpose
    inline constexpr int kFaceWatchQuietAfterApplyMs = 10000;

    [[nodiscard]] inline constexpr bool IsChargenExport(std::string_view a_name) {
        constexpr std::string_view needle = "chargen\\exported\\";
        const auto                 fold   = [](char a_c) constexpr {
            if (a_c >= 'A' && a_c <= 'Z') {
                return static_cast<char>(a_c - 'A' + 'a');
            }
            return a_c == '/' ? '\\' : a_c;
        };
        if (a_name.size() < needle.size()) {
            return false;
        }
        for (std::size_t at = 0; at + needle.size() <= a_name.size(); ++at) {
            std::size_t i = 0;
            for (; i < needle.size(); ++i) {
                if (fold(a_name[at + i]) != needle[i]) {
                    break;
                }
            }
            if (i == needle.size()) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] inline constexpr bool NamesTheSameExport(std::string_view a_bound,
                                                          std::string_view a_held) {
        if (a_bound.empty() || a_held.empty() || a_bound.size() != a_held.size()) {
            return false;
        }
        const auto fold = [](char a_c) constexpr {
            if (a_c >= 'A' && a_c <= 'Z') {
                return static_cast<char>(a_c - 'A' + 'a');
            }
            return a_c == '/' ? '\\' : a_c;
        };
        for (std::size_t i = 0; i < a_bound.size(); ++i) {
            if (fold(a_bound[i]) != fold(a_held[i])) {
                return false;
            }
        }
        return true;
    }

    enum class FaceTintVerdict {
        kNoHead,         // no facegen head in the scene: nothing to judge
        kOurs,           // the live bake is bound; the face shows what we painted
        kCompositeGone,  // a head with an unnamed tint: a rebuild threw it away
        kPresetFace,     // an exported face, bound because somebody chose it
        kDisplaced,      // somebody else's named texture is bound over ours
    };

    [[nodiscard]] inline constexpr FaceTintVerdict JudgeFaceTint(
        bool a_haveHead, std::string_view a_name) {
        if (!a_haveHead) {
            return FaceTintVerdict::kNoHead;
        }
        if (a_name.empty()) {
            return FaceTintVerdict::kCompositeGone;
        }
        if (IsLiveFaceBake(a_name)) {
            return FaceTintVerdict::kOurs;
        }
        return IsChargenExport(a_name) ? FaceTintVerdict::kPresetFace
                                       : FaceTintVerdict::kDisplaced;
    }

    // ---- what backs the head's tint texture ---------------------------------
    enum class TintBacking {
        kNone,     // no renderer data at all: nothing bound yet
        kPrivate,  // a texture of its own, copied out of the render target
        kAlias,    // a view onto the render target itself: anybody's job paints it
    };

    [[nodiscard]] inline constexpr TintBacking JudgeTintBacking(bool a_hasRecord,
                                                                 bool a_hasTexture) {
        if (!a_hasRecord) {
            return TintBacking::kNone;
        }
        return a_hasTexture ? TintBacking::kPrivate : TintBacking::kAlias;
    }

    [[nodiscard]] inline constexpr const char* TintBackingLabel(TintBacking a_backing) {
        switch (a_backing) {
        case TintBacking::kPrivate:
            return "private";
        case TintBacking::kAlias:
            return "ALIAS of the tint render target";
        default:
            return "no backing";
        }
    }

    [[nodiscard]] inline constexpr std::uint32_t PackColour(const OverlayPlan::Rgb& a_tint,
                                                            float a_strength) {
        return OverlayPlan::PackTint(a_tint.r, a_tint.g, a_tint.b,
                                     OverlayPlan::AlphaByte(a_strength));
    }

    // The strength comes out of the top byte here and not out of the float, and only because this is the preset path,
    // where there is no float to read: a .jslot carries one packed integer per layer
    [[nodiscard]] inline constexpr float StrengthFromPacked(std::uint32_t a_packed) {
        return static_cast<float>((a_packed >> 24) & 0xFFu) / 255.0f;
    }

    [[nodiscard]] inline constexpr OverlayPlan::Rgb TintFromPacked(std::uint32_t a_packed) {
        return OverlayPlan::UnpackTint(a_packed);
    }

    [[nodiscard]] inline constexpr float ClampStrength(float a_strength) {
        return OverlayPlan::ClampAlpha(a_strength);
    }

    [[nodiscard]] inline constexpr std::uint32_t PackEngineColour(const OverlayPlan::Rgb& a_tint,
                                                                  float a_strength) {
        return (static_cast<std::uint32_t>(OverlayPlan::AlphaByte(a_strength)) << 24) |
               (static_cast<std::uint32_t>(a_tint.b) << 16) |
               (static_cast<std::uint32_t>(a_tint.g) << 8) |
               static_cast<std::uint32_t>(a_tint.r);
    }

    [[nodiscard]] inline constexpr OverlayPlan::Rgb EngineTintFrom(std::uint32_t a_packed) {
        return OverlayPlan::Rgb{ static_cast<std::uint8_t>(a_packed & 0xFFu),
                                 static_cast<std::uint8_t>((a_packed >> 8) & 0xFFu),
                                 static_cast<std::uint8_t>((a_packed >> 16) & 0xFFu) };
    }

    [[nodiscard]] inline constexpr float EngineStrengthFrom(std::uint32_t a_packed) {
        return static_cast<float>((a_packed >> 24) & 0xFFu) / 255.0f;
    }

    // The two forms, converted
    [[nodiscard]] inline constexpr std::uint32_t PresetToEngine(std::uint32_t a_preset) {
        return PackEngineColour(TintFromPacked(a_preset), StrengthFromPacked(a_preset));
    }

    [[nodiscard]] inline constexpr std::uint32_t EngineToPreset(std::uint32_t a_engine) {
        return PackColour(EngineTintFrom(a_engine), EngineStrengthFrom(a_engine));
    }

    // ---- names ---------------------------------------------------------------

    // The name a card and a row show for a layer's art
    [[nodiscard]] inline std::string DisplayName(std::string_view a_path) {
        return OverlayPlan::DisplayName(a_path);
    }

    // ---- the snapshot --------------------------------------------------------
    using Snapshot = std::vector<LayerState>;

    [[nodiscard]] inline std::vector<std::size_t> Differences(const Snapshot& a_from,
                                                              const Snapshot& a_to) {
        std::vector<std::size_t> out;
        const std::size_t        count = a_from.size() < a_to.size() ? a_to.size() : a_from.size();
        for (std::size_t i = 0; i < count; ++i) {
            const bool haveFrom = i < a_from.size();
            const bool haveTo   = i < a_to.size();
            if (!haveFrom || !haveTo || !(a_from[i] == a_to[i])) {
                out.push_back(i);
            }
        }
        return out;
    }

    [[nodiscard]] inline std::size_t UsedIn(const Snapshot& a_state) {
        std::size_t used = 0;
        for (const auto& layer : a_state) {
            if (Occupied(layer)) {
                ++used;
            }
        }
        return used;
    }

    // Worn layers of one kind
    [[nodiscard]] inline std::size_t UsedIn(const Snapshot&           a_state,
                                            const std::vector<Layer>& a_layers,
                                            Category                  a_category) {
        std::size_t used = 0;
        for (std::size_t i = 0; i < a_state.size(); ++i) {
            if (!Occupied(a_state[i])) {
                continue;
            }
            const auto type = i < a_layers.size() ? a_layers[i].type : 0u;
            if (CategoryOf(type) == a_category) {
                ++used;
            }
        }
        return used;
    }

    inline constexpr std::size_t kNoSlot = static_cast<std::size_t>(-1);

    [[nodiscard]] inline bool SameTexturePath(std::string_view a_lhs, std::string_view a_rhs) {
        if (a_lhs.size() != a_rhs.size()) {
            return false;
        }
        for (std::size_t i = 0; i < a_lhs.size(); ++i) {
            char x = a_lhs[i];
            char y = a_rhs[i];
            if (x == '/') x = '\\';
            if (y == '/') y = '\\';
            if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
            if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
            if (x != y) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] inline bool IsSkinToneTexture(std::string_view a_path) {
        constexpr std::string_view name = "skintone.dds";
        if (a_path.size() < name.size()) {
            return false;
        }
        const auto tail = a_path.substr(a_path.size() - name.size());
        for (std::size_t i = 0; i < name.size(); ++i) {
            char c = tail[i];
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
            if (c != name[i]) {
                return false;
            }
        }
        // A bare "skintone.dds" or one behind a separator; "myskintone.dds"
        // is somebody else's art.
        const std::size_t at = a_path.size() - name.size();
        return at == 0 || a_path[at - 1] == '\\' || a_path[at - 1] == '/';
    }

    [[nodiscard]] inline std::size_t MatchSlot(std::uint32_t             a_capturedIndex,
                                               std::uint32_t             a_capturedType,
                                               const LayerState&         a_captured,
                                               const std::vector<Layer>& a_layers,
                                               const Snapshot&           a_live,
                                               const std::vector<bool>&  a_claimed) {
        const std::size_t n = a_layers.size() < a_live.size() ? a_layers.size()
                                                              : a_live.size();
        const auto        open = [&](std::size_t i) {
            return i < a_claimed.size() ? !a_claimed[i] : true;
        };
        const bool hasTexture = a_captured.hasTexture && !a_captured.texture.empty();
        if (hasTexture) {
            for (std::size_t i = 0; i < n; ++i) {
                if (open(i) && a_layers[i].type == a_capturedType &&
                    SameTexturePath(a_live[i].texture, a_captured.texture)) {
                    return i;
                }
            }
        }
        // The texture alone, because the type label moves and the path does not
        if (hasTexture) {
            for (std::size_t i = 0; i < n; ++i) {
                if (open(i) && SameTexturePath(a_live[i].texture, a_captured.texture)) {
                    return i;
                }
            }
        }
        {
            std::size_t hit  = kNoSlot;
            std::size_t hits = 0;
            for (std::size_t i = 0; i < n; ++i) {
                if (a_layers[i].type == a_capturedType) {
                    hit = i;
                    ++hits;
                }
            }
            if (hits == 1 && open(hit)) {
                return hit;
            }
        }
        if (hasTexture) {
            for (std::size_t i = 0; i < n; ++i) {
                if (open(i) && a_layers[i].type == a_capturedType && !Occupied(a_live[i])) {
                    return i;
                }
            }
            // No index fallback for a payload. Every same-type slot is worn by
            // something this capture does not own.
            return kNoSlot;
        }
        if (a_capturedIndex < n && a_layers[a_capturedIndex].type == a_capturedType &&
            open(a_capturedIndex)) {
            return a_capturedIndex;
        }
        return kNoSlot;
    }

    // ---- the face-carried write ----------------------------------------------
    enum class Slots {
        kRespectWorn,  // a look apply: payloads land on matching or free slots only
        kReplaceWorn,  // a restore: a layer may go back to its own worn index
    };

    [[nodiscard]] inline bool BanksALoss(std::size_t a_restoreSkipped,
                                         std::size_t a_recordWorn,
                                         std::size_t a_liveWorn) {
        return a_restoreSkipped > 0 && a_liveWorn < a_recordWorn;
    }

    struct FaceCarriedPlan {
        Snapshot                 target;        // what to write, parallel to the live list
        std::vector<std::size_t> indices;       // the slots the write names
        std::size_t              written{ 0 };  // captured layers that landed
        std::size_t              cleared{ 0 };  // stale paint taken out
        std::size_t              skipped{ 0 };  // captured layers with no slot to land in
        std::size_t              kept{ 0 };     // skin tone entries left to the preset
    };

    template <class Entry>
    [[nodiscard]] inline FaceCarriedPlan PlanFaceCarried(
        const std::vector<Entry>& a_captured, const std::vector<Layer>& a_layers,
        const Snapshot& a_live, Slots a_slots = Slots::kRespectWorn) {
        FaceCarriedPlan plan;
        plan.target = a_live;
        std::vector<bool> claimed(plan.target.size(), false);

        std::vector<std::size_t> restored;
        if (a_slots == Slots::kReplaceWorn) {
            restored.assign(a_captured.size(), kNoSlot);
            std::vector<bool> taken(a_live.size(), false);
            const std::size_t n =
                a_layers.size() < a_live.size() ? a_layers.size() : a_live.size();
            const auto wanted = [&](std::size_t e) {
                return a_captured[e].type != static_cast<std::uint32_t>(Type::kSkinTone) &&
                       Occupied(a_captured[e].state) && restored[e] == kNoSlot;
            };
            const auto take = [&](std::size_t e, std::size_t i) {
                restored[e] = i;
                taken[i]    = true;
            };
            for (std::size_t e = 0; e < a_captured.size(); ++e) {
                const auto& c = a_captured[e];
                if (!wanted(e) || !c.state.hasTexture || c.state.texture.empty()) {
                    continue;
                }
                for (std::size_t i = 0; i < n; ++i) {
                    if (!taken[i] && SameTexturePath(a_live[i].texture, c.state.texture)) {
                        take(e, i);
                        break;
                    }
                }
            }
            for (std::size_t e = 0; e < a_captured.size(); ++e) {
                const auto& c = a_captured[e];
                if (wanted(e) && c.index < n && !taken[c.index] &&
                    a_layers[c.index].type == c.type) {
                    take(e, c.index);
                }
            }
            for (const bool wornToo : { false, true }) {
                for (std::size_t e = 0; e < a_captured.size(); ++e) {
                    const auto& c = a_captured[e];
                    if (!wanted(e) || !c.state.hasTexture || c.state.texture.empty()) {
                        continue;  // a colour-only layer has no claim on a stranger's art
                    }
                    for (std::size_t i = 0; i < n; ++i) {
                        if (!taken[i] && a_layers[i].type == c.type &&
                            (wornToo || !Occupied(a_live[i]))) {
                            take(e, i);
                            break;
                        }
                    }
                }
            }
        }

        for (std::size_t e = 0; e < a_captured.size(); ++e) {
            const auto& entry = a_captured[e];
            if (entry.type == static_cast<std::uint32_t>(Type::kSkinTone)) {
                ++plan.kept;
                continue;
            }
            if (!Occupied(entry.state)) {
                continue;  // a layer the capture holds at zero adds nothing
            }
            const std::size_t i =
                a_slots == Slots::kReplaceWorn
                    ? restored[e]
                    : MatchSlot(entry.index, entry.type, entry.state, a_layers,
                                plan.target, claimed);
            if (i == kNoSlot) {
                ++plan.skipped;
                continue;
            }
            auto next = entry.state;
            if (!next.hasTexture) {
                next.hasTexture = plan.target[i].hasTexture;
                next.texture    = plan.target[i].texture;
            }
            claimed[i]     = true;
            plan.target[i] = std::move(next);
            plan.indices.push_back(i);
            ++plan.written;
        }
        const std::size_t n = a_layers.size() < plan.target.size()
                                  ? a_layers.size()
                                  : plan.target.size();
        for (std::size_t i = 0; i < n; ++i) {
            if (a_layers[i].type ==
                    static_cast<std::uint32_t>(Type::kSkinTone) ||
                claimed[i]) {
                continue;
            }
            if (IsSkinToneTexture(plan.target[i].texture)) {
                continue;
            }
            if (!plan.target[i].hasTexture && plan.target[i].strength <= 0.0f) {
                continue;  // already empty, so nothing to say or write
            }
            plan.target[i] = LayerState{};
            plan.indices.push_back(i);
            ++plan.cleared;
        }
        return plan;
    }

    // ---- the character's saved tint layers, the third copy -------------------
    struct SavedLayer {
        std::uint16_t    tintIndex{ 0 };
        OverlayPlan::Rgb tint{};
        float            strength{ 0.0f };
    };

    // What the engine stores for a layer's strength and reads back as a signed byte times 0.01: an integer percentage
    [[nodiscard]] inline constexpr std::uint16_t InterpolationOf(float a_strength) {
        const float clamped = ClampStrength(a_strength);
        const int   percent = static_cast<int>(clamped * 100.0f + 0.5f);
        return static_cast<std::uint16_t>(percent < 0 ? 0 : (percent > 100 ? 100 : percent));
    }

    inline constexpr int kNoTintIndex = -1;

    [[nodiscard]] inline std::vector<SavedLayer> PlanSavedLayers(
        const Snapshot& a_live, const std::vector<int>& a_tintIndices) {
        std::vector<SavedLayer> out;
        const std::size_t n = a_live.size() < a_tintIndices.size() ? a_live.size()
                                                                    : a_tintIndices.size();
        out.reserve(n);
        for (std::size_t i = 0; i < n; ++i) {
            if (a_tintIndices[i] < 0 || a_tintIndices[i] > 0xFFFF) {
                continue;
            }
            SavedLayer layer;
            layer.tintIndex = static_cast<std::uint16_t>(a_tintIndices[i]);
            layer.tint      = a_live[i].tint;
            layer.strength  = ClampStrength(a_live[i].strength);
            out.push_back(layer);
        }
        return out;
    }

    // ---- the worn-set watch's vocabulary ------------
    struct WornSlot {
        std::uint32_t index{ 0 };
        std::uint8_t  alpha{ 0 };    // the strength byte; a worn slot is above zero
        std::string   texture;       // the mask's art, so a swap at one strength is a change
        bool          tone{ false }; // the skin tone slot, which the copy match ignores
    };

    struct WornSet {
        std::vector<WornSlot> slots;      // worn slots only, in list order
        std::uint32_t         size{ 0 };  // the list's length; when it moves, it was rebuilt
    };

    enum class WornChange { kNone, kSingle, kWholesale };

    // How many slots differ between two readings: came, went, or changed
    // strength or art. The tone counts here, because a tone drag is one slot.
    [[nodiscard]] inline std::size_t WornSlotsChanged(const WornSet& a_before,
                                                      const WornSet& a_after) {
        std::size_t changed = 0;
        for (const auto& b : a_before.slots) {
            const WornSlot* match = nullptr;
            for (const auto& a : a_after.slots) {
                if (a.index == b.index) {
                    match = &a;
                    break;
                }
            }
            if (!match || match->alpha != b.alpha ||
                !SameTexturePath(match->texture, b.texture)) {
                ++changed;
            }
        }
        for (const auto& a : a_after.slots) {
            bool found = false;
            for (const auto& b : a_before.slots) {
                if (b.index == a.index) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                ++changed;
            }
        }
        return changed;
    }

    // A change of length is a rebuild and wholesale on its own.
    [[nodiscard]] inline WornChange ClassifyWornChange(const WornSet& a_before,
                                                       const WornSet& a_after) {
        if (a_before.size != a_after.size) {
            return WornChange::kWholesale;
        }
        const auto changed = WornSlotsChanged(a_before, a_after);
        if (changed == 0) {
            return WornChange::kNone;
        }
        return changed == 1 ? WornChange::kSingle : WornChange::kWholesale;
    }

    [[nodiscard]] inline bool SameWornSet(const WornSet& a_lhs, const WornSet& a_rhs) {
        const auto counted = [](const WornSet& a_set) {
            std::size_t n = 0;
            for (const auto& s : a_set.slots) {
                if (!s.tone && s.alpha != 0) {
                    ++n;
                }
            }
            return n;
        };
        if (counted(a_lhs) != counted(a_rhs)) {
            return false;
        }
        for (const auto& l : a_lhs.slots) {
            if (l.tone || l.alpha == 0) {
                continue;
            }
            bool hit = false;
            for (const auto& r : a_rhs.slots) {
                if (!r.tone && r.index == l.index && r.alpha == l.alpha) {
                    hit = true;
                    break;
                }
            }
            if (!hit) {
                return false;
            }
        }
        return true;
    }

    // Whether a character editor visit left the face wearing different makeup than it came in with
    [[nodiscard]] inline bool VisitChangedMakeup(const WornSet& a_open,
                                                 const WornSet& a_close) {
        const auto keys = [](const WornSet& a_set) {
            std::vector<std::string> out;
            for (const auto& s : a_set.slots) {
                if (s.tone || s.alpha == 0) {
                    continue;
                }
                std::string art;
                art.reserve(s.texture.size());
                for (const char c : s.texture) {
                    art.push_back(c == '/' ? '\\'
                                           : static_cast<char>(std::tolower(
                                                 static_cast<unsigned char>(c))));
                }
                constexpr std::string_view kRoot = "textures\\";
                if (art.rfind(kRoot, 0) == 0) {
                    art.erase(0, kRoot.size());
                }
                out.push_back(art + "@" + std::to_string(s.alpha));
            }
            std::sort(out.begin(), out.end());
            return out;
        };
        return keys(a_open) != keys(a_close);
    }

    enum class EditorVerdict {
        kNothing,           // no change to judge
        kInit,              // the editor's own init, inside its first seconds: put the record back
        kUsersSlot,
        kReplay,            // many slots moved and they are RaceMenu's copy: put the record back
        kUsersWholesale,
        kUnknownWholesale,  // many slots moved and no copy is on record: left alone, and said
    };

    [[nodiscard]] inline constexpr EditorVerdict JudgeEditorChange(bool       a_withinInit,
                                                                   WornChange a_change,
                                                                   bool       a_copyKnown,
                                                                   bool       a_matchesCopy) {
        if (a_change == WornChange::kNone) {
            return EditorVerdict::kNothing;
        }
        if (a_withinInit) {
            return EditorVerdict::kInit;
        }
        if (a_change == WornChange::kSingle) {
            return EditorVerdict::kUsersSlot;
        }
        if (!a_copyKnown) {
            return EditorVerdict::kUnknownWholesale;
        }
        return a_matchesCopy ? EditorVerdict::kReplay : EditorVerdict::kUsersWholesale;
    }

    [[nodiscard]] inline constexpr bool RemembersAsCopy(WornChange    a_change,
                                                        std::uint32_t a_size,
                                                        bool          a_firstAfterLoad,
                                                        bool          a_afterApply) {
        return a_change == WornChange::kWholesale && a_size != 0 &&
               (a_firstAfterLoad || a_afterApply);
    }

    // ---- the list after a race switch ----------------------------------------
    [[nodiscard]] inline constexpr bool NeedsRaceRebuild(bool        a_switched,
                                                         std::size_t a_raceSlots,
                                                         std::size_t a_liveSize) {
        if (a_raceSlots == 0) {
            return false;
        }
        return a_switched || a_liveSize != a_raceSlots;
    }

    // ---- the ceiling, and it is a hard one -----------------------------------
    inline constexpr std::size_t kMaxWornLayers = 15;

    // Whether a proposed state is safe to send to the engine
    [[nodiscard]] inline bool WithinCeiling(const Snapshot& a_state) {
        return UsedIn(a_state) <= kMaxWornLayers;
    }

    // How many more may be switched on. Zero when full or over.
    [[nodiscard]] inline std::size_t RemainingLayers(const Snapshot& a_state) {
        const auto used = UsedIn(a_state);
        return used >= kMaxWornLayers ? 0 : kMaxWornLayers - used;
    }

    // Whether switching this one on is allowed
    [[nodiscard]] inline bool MayWear(const Snapshot& a_state, std::size_t a_index) {
        if (a_index < a_state.size() && Occupied(a_state[a_index])) {
            return true;  // already on, so this changes nothing about the count
        }
        return UsedIn(a_state) < kMaxWornLayers;
    }
}  // namespace OS::MakeupPlan
