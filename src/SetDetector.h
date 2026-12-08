#pragma once

#include "Outfit.h"  // StyleRefKey, Outfit - pure, no engine types

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace OS::SetDetector {
    // A StyleCatalog item flattened to plain data so the algorithm stays
    // engine-free and unit-testable.
    struct DetectStyle {
        std::string   name;
        std::string   source;    // defining plugin filename
        std::string   edid;      // best-effort; empty on runtimes without EDID retention
        std::uint32_t slotMask{ 0 };
        std::uint32_t primaryBit{ 0 };  // the one slot it lists under
        std::uint8_t  armorType{ 0 };   // 0 light, 1 heavy, 2 clothing
        bool          fits{ true };     // renders on the player (else flagged, still usable)
        StyleRefKey   key;
    };

    // A weapon/ammo catalog entry flattened to engine-free data
    struct DetectWeapon {
        std::string   name;
        std::string   source;
        std::string   edid;
        WeaponClass   weaponClass{ WeaponClass::Sword };
        StyleRefKey   key;
    };

    // One of the game's own outfit records (OTFT), flattened to the catalog keys of the armour it names
    struct DetectOutfit {
        std::vector<StyleRefKey> pieces;  // catalog keys; order is the record's
    };

    struct Options {
        // A small plugin whose pieces have no usable name/EDID stem is treated
        // as one outfit; a large one is dropped (anti-Frankenstein, §4.3).
        std::size_t              maxResidualPieces{ 8 };
        std::vector<StyleRefKey> excludeBodyKeys;
        // How many variant rows a set may add beyond its base
        std::size_t              maxVariantRows{ 8 };
    };

    struct DetectedSet {
        std::string name;    // human preset name
        std::string source;  // clean plugin name (browser group header)
        std::string sourcePlugin;  // raw filename, used for exact weapon matching
        std::string stem;          // normalized set identity, used for weapon matching
        Outfit      outfit;
        bool        fullyFits{ true };  // every representative renders on the player
        int         coverage{ 0 };  // major slots filled (head/body/hands/feet)
        // (primaryBit, count of unused alternates) per filled slot - the
        // "(+N variants)" hint.
        std::vector<std::pair<std::uint32_t, int>> variants;
    };

    struct Stats {
        int clusters{ 0 };          // total clusters formed (named + residual)
        int residualClusters{ 0 };  // of those, empty-stem (nameless) clusters
        int residualDropped{ 0 };   // residual clusters skipped (plugin too big)
        int qualified{ 0 };         // clusters that produced a set (pre-dedup)
        int deduped{ 0 };           // sets dropped as already owned/authored
        int variantRows{ 0 };       // rows added for an alternate piece
        int variantsDropped{ 0 };   // alternates the per-set cap refused
    };

    // Cluster the styles into coherent single-plugin sets, sorted by (clean plugin name, coverage desc, name). a_stats,
    // if non-null, receives per-run diagnostics
    [[nodiscard]] std::vector<DetectedSet> Detect(const std::vector<DetectStyle>& a_styles,
                                                  const Options& a_opts,
                                                  Stats* a_stats = nullptr);

    // Fill the empty slots of already-detected sets from the game's own outfit records, and re-sort. a_styles supplies
    // the slot/fit facts for the keys a_outfits names; a key that is not in it is skipped
    struct Completion {
        // The refusals are not one thing
        enum class Reason {
            kFilled,
            kContested,  // the records naming this body disagreed
            kOverlaps,   // the piece contests a slot the set already occupies
        };
        std::string   setName;
        std::string   pieceName;
        std::uint32_t bit{ 0 };
        Reason        reason{ Reason::kFilled };
    };

    std::size_t CompleteFromOutfits(std::vector<DetectedSet>& a_sets,
                                    const std::vector<DetectOutfit>& a_outfits,
                                    const std::vector<DetectStyle>& a_styles,
                                    std::vector<Completion>* a_log = nullptr,
                                    std::vector<Completion>* a_declined = nullptr);

    // Attach weapon/ammo styles whose raw plugin and normalized name stem both
    // match a detected armor set. Every unmatched class remains passthrough.
    void LinkWeapons(std::vector<DetectedSet>& a_sets,
                     const std::vector<DetectWeapon>& a_weapons);

    // The set identity: display name minus slot-nouns and variant tokens.
    // Exposed for unit tests.
    [[nodiscard]] std::string NameStem(std::string_view a_displayName);

    // A plugin filename turned into a readable label: no extension/version,
    // camelCase and separators split, title-cased. Exposed for unit tests.
    [[nodiscard]] std::string CleanPluginName(std::string_view a_source);
}  // namespace OS::SetDetector
