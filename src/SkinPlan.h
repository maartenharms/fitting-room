#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace OS::SkinPlan {
    // Where packs live, relative to textures\, in the form an override wants.
    inline constexpr std::string_view kSkinsDir = "FittingRoom\\skins\\";

    // The base SKIN's identity where a pack id is wanted and there is no pack: the star on its card, so the default
    // skin can be a favourite too
    inline constexpr std::string_view kBaseSkinId = "<base>";

    // One pack: a folder name and every .dds it holds, by lower-cased file name
    struct Pack {
        std::string                        id;  // the folder name, as found
        std::map<std::string, std::string> files;  // lower name -> override path

        [[nodiscard]] std::size_t Count() const { return files.size(); }
        friend bool operator==(const Pack&, const Pack&) = default;
    };

    [[nodiscard]] inline std::string Lower(std::string_view a_text) {
        std::string out{ a_text };
        std::transform(out.begin(), out.end(), out.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    // The last segment of a path, lower-cased, whichever separator it uses.
    // Empty in gives empty out.
    [[nodiscard]] inline std::string FileName(std::string_view a_path) {
        const auto cut = a_path.find_last_of("\\/");
        return Lower(cut == std::string_view::npos ? a_path : a_path.substr(cut + 1));
    }

    // The pack folder a scanned file belongs to: the first segment under the skins root
    [[nodiscard]] inline std::string PackIdOf(std::string_view a_overridePath) {
        const auto lowered = Lower(a_overridePath);
        const auto root    = Lower(kSkinsDir);
        if (lowered.rfind(root, 0) != 0) {
            return {};
        }
        const auto rest = a_overridePath.substr(root.size());
        const auto sep  = rest.find('\\');
        if (sep == std::string_view::npos || sep == 0) {
            return {};
        }
        return std::string{ rest.substr(0, sep) };
    }

    // Fold a scanned override path into its pack, if it has one
    [[nodiscard]] inline std::string AddFile(std::vector<Pack>& a_packs,
                                             std::string_view   a_overridePath) {
        const auto id = PackIdOf(a_overridePath);
        if (id.empty()) {
            return {};
        }
        const auto name = FileName(a_overridePath);
        if (name.size() <= 4 || name.compare(name.size() - 4, 4, ".dds") != 0) {
            return {};
        }
        auto it = std::find_if(a_packs.begin(), a_packs.end(),
                               [&](const Pack& a_p) { return a_p.id == id; });
        if (it == a_packs.end()) {
            a_packs.push_back(Pack{ id, {} });
            it = std::prev(a_packs.end());
        }
        it->files.emplace(name, std::string{ a_overridePath });
        return id;
    }

    [[nodiscard]] inline std::string SexSiblingOf(std::string_view a_relative) {
        const auto name = FileName(a_relative);
        if (name.empty()) {
            return {};
        }
        const auto dir = a_relative.substr(0, a_relative.size() - name.size());
        std::string swapped;
        if (name.rfind("female", 0) == 0) {
            swapped = name.substr(2);  // female... -> male...
        } else if (name.rfind("male", 0) == 0) {
            swapped = "fe" + name;     // male... -> female...
        } else {
            return {};
        }
        return std::string{ dir } + swapped;
    }

    // What the pack has for a slot that currently shows a_currentPath, or empty.
    [[nodiscard]] inline std::string Match(const Pack& a_pack, std::string_view a_currentPath) {
        const auto name = FileName(a_currentPath);
        if (name.empty()) {
            return {};
        }
        const auto it = a_pack.files.find(name);
        return it == a_pack.files.end() ? std::string{} : it->second;
    }

    // A skin is its colour, normal, subsurface and specular maps. The rest (parallax, cube, reflectance, wetness)
    // belong to the mesh or another mod: a pack that carries one would leave it behind on the next swap
    [[nodiscard]] constexpr bool IsSkinSlot(std::uint8_t a_slot) { return a_slot <= 2 || a_slot == 7; }

    // The game path one of our staged files mirrors: textures\ and what follows its pack folder. Empty for others
    [[nodiscard]] inline std::string MirroredOriginal(std::string_view a_ownPath) {
        const auto id = PackIdOf(a_ownPath);
        if (id.empty()) {
            return {};
        }
        return "textures\\" + std::string{ a_ownPath.substr(kSkinsDir.size() + id.size() + 1) };
    }

    // Whether a path is one of this plugin's own staged files
    [[nodiscard]] inline bool IsOwnFile(std::string_view a_path) {
        return Lower(a_path).find(Lower(kSkinsDir)) != std::string::npos;
    }

    // Whether a_path's folder is one of a_siblings' folders, case and slash aside
    [[nodiscard]] inline bool SitsBeside(std::string_view a_path, const std::vector<std::string>& a_siblings) {
        const auto folder = [](std::string_view a_p) {
            auto low = Lower(a_p);
            std::replace(low.begin(), low.end(), '/', '\\');
            const auto cut = low.find_last_of('\\');
            return cut == std::string::npos ? std::string{} : low.substr(0, cut);
        };
        const auto mine = folder(a_path);
        return !mine.empty() && std::any_of(a_siblings.begin(), a_siblings.end(),
                                            [&](const std::string& a_s) { return folder(a_s) == mine; });
    }

    // A face slot showing one of our files that a_pack (null when clearing) doesn't put a file in
    [[nodiscard]] inline bool IsLeftover(const Pack* a_pack, std::uint8_t a_slot, bool a_faceSkin,
                                         std::string_view a_current) {
        if (!IsOwnFile(a_current)) {
            return false;
        }
        return !a_pack || !a_faceSkin || !IsSkinSlot(a_slot) || Match(*a_pack, a_current).empty();
    }

    // Match, for a painter about to write a new row: empty when the slot already shows one of our staged files
    [[nodiscard]] inline std::string OwedMatch(const Pack& a_pack, std::string_view a_currentPath) {
        return IsOwnFile(a_currentPath) ? std::string{} : Match(a_pack, a_currentPath);
    }

    // ---- which packs fit this character ---------------------------------------
    // Subsurface and specular maps are named alike by UBE and vanilla-named bodies, so they don't tell them apart
    [[nodiscard]] inline bool NamesTheBody(std::string_view a_name) {
        return !a_name.ends_with("_sk.dds") && !a_name.ends_with("_s.dds");
    }

    [[nodiscard]] inline bool Fits(const Pack& a_pack, const std::vector<std::string>& a_liveNames) {
        if (a_liveNames.empty()) {
            return true;
        }
        const bool packNamesBody = std::any_of(a_pack.files.begin(), a_pack.files.end(),
                                               [](const auto& a_file) { return NamesTheBody(a_file.first); });
        for (const auto& name : a_liveNames) {
            if (packNamesBody && !NamesTheBody(Lower(name))) {
                continue;
            }
            if (a_pack.files.contains(Lower(name))) {
                return true;
            }
        }
        return false;
    }

    // ---- what the game's own skin is called ---------------------------------
    [[nodiscard]] inline std::string DefaultNameFromPath(std::string_view a_realPath,
                                                         std::string_view a_virtualPath) {
        const auto real = Lower(a_realPath);
        // "\mods\<name>\textures\" in the real path: Mod Organizer's layout
        constexpr std::string_view kMods = "\\mods\\";
        constexpr std::string_view kTex  = "\\textures\\";
        for (auto at = real.find(kMods); at != std::string::npos;
             at = real.find(kMods, at + 1)) {
            const auto start = at + kMods.size();
            const auto end   = real.find('\\', start);
            if (end == std::string::npos || end == start) {
                continue;
            }
            if (real.compare(end, kTex.size(), kTex) == 0) {
                // The original spelling, not the lowered one: a mod is named
                // by its author.
                return std::string{ a_realPath.substr(start, end - start) };
            }
        }
        // Fallback: the first folder under textures\ in the virtual path.
        const auto virt  = Lower(a_virtualPath);
        constexpr std::string_view kTexRoot = "textures\\";
        auto at = virt.rfind(kTexRoot);
        if (at == std::string::npos) {
            return {};
        }
        const auto start = at + kTexRoot.size();
        const auto end   = virt.find('\\', start);
        if (end == std::string::npos || end == start) {
            return {};
        }
        std::string_view folder = a_virtualPath.substr(start, end - start);
        if (Lower(folder) == "actors") {
            return {};  // the vanilla tree: the game's own textures
        }
        while (!folder.empty() && (folder.front() == '!' || folder.front() == '_')) {
            folder.remove_prefix(1);  // "!UBE" and "_Foo" are load-order sorting, not names
        }
        return std::string{ folder };
    }

    [[nodiscard]] inline bool IsOverlayNode(std::string_view a_name) {
        return a_name.find("[Ovl") != std::string_view::npos ||
               a_name.find("[SOvl") != std::string_view::npos;
    }

    [[nodiscard]] inline std::vector<std::string> NodeKeys(std::string_view a_geometryName,
                                                           std::size_t a_realGeometryCount) {
        std::vector<std::string> out;
        out.emplace_back(a_geometryName);
        if (a_realGeometryCount == 1) {
            out.emplace_back();
        }
        return out;
    }

    struct Written {
        std::string   armorMod;
        std::uint32_t armorLocal{ 0 };
        std::string   addonMod;
        std::uint32_t addonLocal{ 0 };
        std::string   node;
        std::uint8_t  slot{ 0 };
        std::string   original;

        friend bool operator==(const Written&, const Written&) = default;
    };

    [[nodiscard]] inline bool SameKey(const Written& a_lhs, const Written& a_rhs) {
        return a_lhs.armorMod == a_rhs.armorMod && a_lhs.armorLocal == a_rhs.armorLocal &&
               a_lhs.addonMod == a_rhs.addonMod && a_lhs.addonLocal == a_rhs.addonLocal &&
               a_lhs.node == a_rhs.node && a_lhs.slot == a_rhs.slot;
    }

    // ---- what a pack change does to one row -----------------------------------
    enum class RowFate : std::uint8_t {
        Move,    // the new pack carries a file of this name: rewrite the override
        Remove,  // it does not and the addon is here: take the override off, put
                 // the original back, and let the row go
        Hold,    // it does not and the addon is away: take the override off and
                 // keep the row, because it is all that names the original
    };

    [[nodiscard]] inline RowFate FateOf(const Pack* a_pack, std::string_view a_original,
                                        bool a_present) {
        if (a_pack && !Match(*a_pack, a_original).empty()) {
            return RowFate::Move;
        }
        // A row that never recorded an original holds nothing worth keeping, so
        // there is no gap for it to survive.
        return (a_present || a_original.empty()) ? RowFate::Remove : RowFate::Hold;
    }

    [[nodiscard]] inline RowFate FateOf(const Pack* a_pack, const Written& a_row, bool a_worn) {
        return FateOf(a_pack, a_row.original, a_worn);
    }

    struct HeadWritten {
        std::string  node;
        std::uint8_t slot{ 0 };
        std::string  original;

        friend bool operator==(const HeadWritten&, const HeadWritten&) = default;
    };

    [[nodiscard]] inline bool SameKey(const HeadWritten& a_lhs, const HeadWritten& a_rhs) {
        return a_lhs.node == a_rhs.node && a_lhs.slot == a_rhs.slot;
    }

    // ---- bare skin -----------------------------------------------------------
    struct ActorSkin {
        std::string              pack;  // empty means the game's own skin
        std::vector<Written>     written;
        std::vector<HeadWritten> head;
        std::vector<HeadWritten> bare;

        friend bool operator==(const ActorSkin&, const ActorSkin&) = default;
    };

    [[nodiscard]] inline const Written* FindKey(const std::vector<Written>& a_rows,
                                                 const Written&              a_row) {
        const auto it = std::find_if(a_rows.begin(), a_rows.end(),
                                     [&](const Written& a_w) { return SameKey(a_w, a_row); });
        return it == a_rows.end() ? nullptr : &*it;
    }

    [[nodiscard]] inline const HeadWritten* FindKey(const std::vector<HeadWritten>& a_rows,
                                                     const HeadWritten&              a_row) {
        const auto it = std::find_if(a_rows.begin(), a_rows.end(),
                                     [&](const HeadWritten& a_w) { return SameKey(a_w, a_row); });
        return it == a_rows.end() ? nullptr : &*it;
    }
}  // namespace OS::SkinPlan
