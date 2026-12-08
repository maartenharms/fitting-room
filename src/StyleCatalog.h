#pragma once

#include "Outfit.h"
#include "PreviewGrid.h"  // TextureSwapEntry (pure)

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace OS {
    enum class FitReason : std::uint8_t {
        kFits = 0,   // a race-valid armature with a mesh for the target's sex exists
        kNoRace,     // no armature is valid for the target's race (UBE etc.)
        kNoSex,      // a race-valid armature exists but none has a mesh for the
                     // target's sex (gender-exclusive armor on the wrong gender)
        kCrashed,    // previewing this style crashed the game on a prior launch
    };

    struct StyleItem {
        RE::TESBoundObject* form{ nullptr };  // always set: the ARMO, WEAP or AMMO
        StyleRefKey         key;
        std::string         name;
        std::string         source;      // plugin filename
        std::uint32_t       slotMask{ 0 };
        std::uint32_t       primaryBit{ 0 };  // the one slot row it lists under (SlotMask.h)
        std::uint8_t        armorType{ 0 };   // 0 light, 1 heavy, 2 clothing
        bool                fitsBody{ true };  // false = won't render (see fitReason)
        FitReason           fitReason{ FitReason::kFits };
        bool                isRecent{ false };  // source plugin newly added this launch
        std::string         edid;  // best-effort; empty on runtimes without EDID retention

        std::vector<RE::FormID> variantIds;

        std::optional<WeaponClass> weaponClass;

        // The resolved model paths, cached off the render thread so a preview build never walks the form graph
        std::vector<std::string> modelPaths;

        // The paths' texture swaps, parallel to modelPaths when present and empty when no path carries any, which is
        // what keeps a swap-less disk key byte-identical (the pinned rule)
        std::vector<std::vector<PreviewGrid::TextureSwapEntry>> swaps;

        [[nodiscard]] bool HasPreviewScene() const { return !modelPaths.empty(); }

        [[nodiscard]] bool IsWeapon() const { return weaponClass.has_value(); }

        // The ARMO for an armor item, nullptr for a weapon one. Derived from
        // form rather than stored alongside it, so the two cannot disagree.
        [[nodiscard]] RE::TESObjectARMO* Armo() const {
            return IsWeapon() ? nullptr : static_cast<RE::TESObjectARMO*>(form);
        }
    };

    // Is this AMMO a bolt?
    [[nodiscard]] bool IsBoltAmmo(RE::TESAmmo* a_ammo);

    // The styleable class of a live WEAP/AMMO, or nullopt for a form that has none (a torch, a shield, hand-to-hand)
    [[nodiscard]] std::optional<WeaponClass> ClassOfWeaponForm(RE::TESForm* a_form);

    class StyleCatalog {
    public:
        static StyleCatalog& GetSingleton();

        // Scan every loaded ARMO. Call at kDataLoaded.
        void Build();

        // Re-evaluate fitsBody against the PLAYER's current race+sex
        void RefreshFit();

        // Re-evaluate fitsBody/fitReason against an arbitrary target's race+sex (e.g. a follower selected in the
        // editor's "Editing:" selector)
        void RefreshFitFor(RE::TESRace* a_race, int a_sexIdx);

        // RefreshFit() only if the PLAYER's race or sex changed since the last evaluation (RaceMenu swaps mid-save) and
        // the fit cache's current subject is the player
        void EnsureFitCurrent();

        // The shared render predicate: an armature that fits a_race and provides a mesh for a_sexIdx
        // (RE::SEXES::kMale/kFemale)
        [[nodiscard]] static FitReason EvaluateFitFor(RE::TESObjectARMO* a_armo,
                                                       RE::TESRace* a_race, int a_sexIdx);

        static void CollectArmourPaths(
            RE::TESObjectARMO* a_armo, RE::TESRace* a_race, int a_sexIdx,
            std::vector<std::string>& a_out,
            std::vector<std::vector<PreviewGrid::TextureSwapEntry>>& a_swaps);

        // Player-facing convenience: EvaluateFitFor(a_armo, player's race, player's sex)
        [[nodiscard]] static FitReason EvaluateFit(RE::TESObjectARMO* a_armo);
        [[nodiscard]] static bool      FitsPlayer(RE::TESObjectARMO* a_armo) {
            return EvaluateFit(a_armo) == FitReason::kFits;
        }

        // Human-readable reason for the flag tooltip, e.g
        [[nodiscard]] const char*        FitRaceName() const;
        [[nodiscard]] static std::string FitReasonText(FitReason a_reason);

        // Sex index (RE::SEXES::kMale/kFemale) for an arbitrary base NPC record, same "GetSex()==kFemale, else male"
        // convention as the player's own derivation
        [[nodiscard]] static int SexIdxOf(RE::TESNPC* a_npc);

        [[nodiscard]] std::vector<const StyleItem*> Query(
            std::uint32_t a_bit, std::string_view a_search, bool a_collectedOnly, int a_armorType,
            bool a_favoritesOnly, std::optional<WeaponClass> a_weaponClass = std::nullopt) const;

        // Bitmask of primary slots that have at least one item matching the search - drives the slot-list highlight
        // while searching
        [[nodiscard]] std::uint32_t MatchMask(std::string_view a_search, bool a_collectedOnly,
                                              int a_armorType, bool a_favoritesOnly,
                                              bool a_hideUnfit) const;

        // Bitmask of weapon classes, by WeaponClass, with at least one item to pick, as MatchMask is for the slots
        [[nodiscard]] std::uint32_t WeaponMatchMask(bool a_collectedOnly) const;

        [[nodiscard]] std::size_t Size() const { return items_.size(); }

        // Has the player owned any record of the look a_formID belongs to? a_formID may be the representative or any
        // collapsed variant
        [[nodiscard]] bool IsLookCollected(RE::FormID a_formID) const;

        // All indexed items - read on the main thread (auto-preset generation
        // runs there, same discipline as Query). Do not hold across a Build().
        [[nodiscard]] const std::vector<StyleItem>& Items() const { return items_; }

    private:
        StyleCatalog() = default;
        std::vector<StyleItem> items_;

        // Every form the catalog knows - representatives and the variants collapsed into them - mapped to its look's
        // index in items_
        std::unordered_map<RE::FormID, std::size_t> lookIndex_;

        // The fit cache's current subject: whose race+sex fitsBody/fitReason were last evaluated against
        RE::TESRace* fitRace_{ nullptr };
        int          fitSexIdx_{ RE::SEXES::kMale };
        bool         fitSubjectIsPlayer_{ true };
    };

    [[nodiscard]] bool LookIsNew(const StyleItem& a_item);

    // Mark every record of this look that the player actually owns
    void AcknowledgeLook(const StyleItem& a_item);
}  // namespace OS
