#pragma once

#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>

// Finding the skins a load order installed but hid, and deciding where each one's files have to be put so the engine
// can read them
namespace OS::SkinImport {
    namespace detail {
        [[nodiscard]] inline std::string Lower(std::string_view a_text) {
            std::string out{ a_text };
            for (auto& c : out) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return out;
        }

        inline constexpr std::string_view kMods = "\\mods\\";
        inline constexpr std::string_view kTex  = "\\textures\\";

        // The offset just past the "\mods\" that names a real mod folder, and the offset of the separator that ends
        // that folder's name
        struct Split {
            std::size_t start{ std::string::npos };  // first character of the mod name
            std::size_t end{ std::string::npos };    // the separator after it
            [[nodiscard]] bool Ok() const { return start != std::string::npos; }
        };

        [[nodiscard]] inline Split SplitAtMod(std::string_view a_realPath) {
            const auto real = Lower(a_realPath);
            for (auto at = real.find(kMods); at != std::string::npos;
                 at      = real.find(kMods, at + 1)) {
                const auto start = at + kMods.size();
                const auto end   = real.find('\\', start);
                if (end == std::string::npos || end == start) {
                    continue;
                }
                if (real.compare(end, kTex.size(), kTex) == 0) {
                    return Split{ start, end };
                }
            }
            return {};
        }
    }  // namespace detail

    struct Owner {
        std::string mod;       // the folder name, spelled as its author spelled it
        std::string relative;  // "textures\actors\character\female\femalebody_1.dds"

        [[nodiscard]] bool Ok() const { return !mod.empty() && !relative.empty(); }
        friend bool        operator==(const Owner&, const Owner&) = default;
    };

    // Empty is the honest answer for VORTEX and for a manual install
    [[nodiscard]] inline Owner OwnerOf(std::string_view a_realPath) {
        const auto split = detail::SplitAtMod(a_realPath);
        if (!split.Ok()) {
            return {};
        }
        Owner out;
        out.mod      = std::string{ a_realPath.substr(split.start, split.end - split.start) };
        out.relative = std::string{ a_realPath.substr(split.end + 1) };
        return out;
    }

    // Everything up to and including the "\mods\" that owns this file, so the siblings can be listed
    [[nodiscard]] inline std::string ModsRootOf(std::string_view a_realPath) {
        const auto split = detail::SplitAtMod(a_realPath);
        if (!split.Ok()) {
            return {};
        }
        return std::string{ a_realPath.substr(0, split.start) };
    }

    [[nodiscard]] inline std::string CandidatePath(std::string_view a_modsRoot,
                                                   std::string_view a_modName,
                                                   std::string_view a_relative) {
        std::string out{ a_modsRoot };
        if (!out.empty() && out.back() != '\\' && out.back() != '/') {
            out.push_back('\\');
        }
        out += a_modName;
        out.push_back('\\');
        out += a_relative;
        return out;
    }

    // Where the hard link goes: under the skins folder, in a folder named after the mod, keeping the rest of the source
    // path
    [[nodiscard]] inline std::string LinkTarget(std::string_view a_skinsDir,
                                                std::string_view a_modName,
                                                std::string_view a_relative) {
        constexpr std::string_view kTexRoot = "textures\\";
        std::string_view           rel      = a_relative;
        if (rel.size() > kTexRoot.size() &&
            detail::Lower(rel.substr(0, kTexRoot.size())) == kTexRoot) {
            rel.remove_prefix(kTexRoot.size());
        }
        std::string out{ a_skinsDir };
        while (!out.empty() && (out.back() == '\\' || out.back() == '/')) {
            out.pop_back();
        }
        out.push_back('\\');
        out += a_modName;
        out.push_back('\\');
        out += rel;
        return out;
    }
}  // namespace OS::SkinImport
