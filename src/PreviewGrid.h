#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <memory>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

#include "PreviewFilter.h"  // the slot-bit constants the pose rule reads

namespace OS::PreviewGrid {
    // FNV-1a-64, the disk cache's index and the tag on its file names
    [[nodiscard]] inline std::uint64_t Fnv1a64(std::string_view a_s) {
        std::uint64_t h = 0xCBF29CE484222325ull;
        for (const unsigned char c : a_s) {
            h ^= c;
            h *= 0x100000001B3ull;
        }
        return h;
    }

    // 0 for a byte that isn't UTF-8: game names are often in the Windows code page, and the path conversion throws on them
    [[nodiscard]] inline std::size_t Utf8Length(std::string_view a_s, std::size_t a_i) {
        const auto lead = static_cast<unsigned char>(a_s[a_i]);
        if (lead < 0x80) {
            return 1;
        }
        std::size_t   len = 0;
        unsigned char lo = 0x80, hi = 0xBF;
        if (lead >= 0xC2 && lead <= 0xDF) {
            len = 2;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            len = 3;
            lo  = lead == 0xE0 ? 0xA0 : 0x80;
            hi  = lead == 0xED ? 0x9F : 0xBF;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            len = 4;
            lo  = lead == 0xF0 ? 0x90 : 0x80;
            hi  = lead == 0xF4 ? 0x8F : 0xBF;
        } else {
            return 0;
        }
        if (a_i + len > a_s.size()) {
            return 0;
        }
        for (std::size_t k = 1; k < len; ++k) {
            const auto c = static_cast<unsigned char>(a_s[a_i + k]);
            if (c < (k == 1 ? lo : 0x80) || c > (k == 1 ? hi : 0xBF)) {
                return 0;
            }
        }
        return len;
    }

    // A part of a file name with what Windows refuses left out, any byte that isn't UTF-8 made '_', cut to a length on a
    // whole UTF-8 character
    [[nodiscard]] inline std::string FileNamePart(std::string_view a_in, std::size_t a_max) {
        std::string out;
        out.reserve((std::min)(a_in.size(), a_max));
        for (std::size_t i = 0; i < a_in.size();) {
            const char c = a_in[i];
            const auto u = static_cast<unsigned char>(c);
            if (u < 0x20 || std::string_view{ "<>:\"/\\|?*" }.find(c) != std::string_view::npos) {
                ++i;
                continue;
            }
            const auto len = Utf8Length(a_in, i);
            if (len == 0) {
                out.push_back('_');
                ++i;
                continue;
            }
            out.append(a_in.substr(i, len));
            i += len;
        }
        if (out.size() > a_max) {
            std::size_t cut = a_max;
            while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) {
                --cut;
            }
            out.resize(cut);
        }
        // Windows drops a trailing dot or space itself, so the name it keeps would differ from the one recorded
        while (!out.empty() && (out.back() == '.' || out.back() == ' ')) {
            out.pop_back();
        }
        while (!out.empty() && out.front() == ' ') {
            out.erase(out.begin());
        }
        return out;
    }

    // "Skyrim-Steel Armor-a3f.png": the plugin without its extension, the card's name, and the start of the key's hash,
    // so a person can find a picture and two pictures of one item still differ. A longer tag settles a clash
    [[nodiscard]] inline std::string ReadableFileFor(std::string_view a_plugin, std::string_view a_label,
                                                     std::uint64_t a_hash, std::size_t a_tagLength) {
        if (const auto dot = a_plugin.rfind('.'); dot != std::string_view::npos) {
            a_plugin = a_plugin.substr(0, dot);
        }
        char hex[20]{};
        std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(a_hash));
        std::string out;
        for (const auto part : { FileNamePart(a_plugin, 48), FileNamePart(a_label, 64) }) {
            if (!part.empty()) {
                out += part;
                out.push_back('-');
            }
        }
        out.append(hex, (std::min<std::size_t>)(a_tagLength, 16));
        out.append(".png");
        return out;
    }

    [[nodiscard]] inline std::string FoldPath(std::string_view a_in) {
        std::string out;
        out.reserve(a_in.size());
        for (const char c : a_in) {
            out.push_back(c == '\\' ? '/'
                                    : static_cast<char>(std::tolower(
                                          static_cast<unsigned char>(c))));
        }
        return out;
    }

    enum class SceneKind : std::uint8_t {
        kGear,
        kHair,
        kEyes,
        kBrows,
        kFacialHair,
        kBody,
        kSkin,
        kHeadPart  // one of the head part types past the game's own, such as lashes
    };

    [[nodiscard]] inline bool IsHeadPartKind(SceneKind a_kind) {
        switch (a_kind) {
            case SceneKind::kHair:
            case SceneKind::kEyes:
            case SceneKind::kBrows:
            case SceneKind::kFacialHair:
            case SceneKind::kHeadPart:
                return true;
            case SceneKind::kGear:
            case SceneKind::kBody:
            case SceneKind::kSkin:
                return false;
        }
        return false;
    }

    // Whose subject is a body, so the garment filters must not touch it
    [[nodiscard]] inline bool IsBodySubjectKind(SceneKind a_kind) {
        switch (a_kind) {
            case SceneKind::kBody:
            case SceneKind::kSkin:
                return true;
            case SceneKind::kGear:
            case SceneKind::kHair:
            case SceneKind::kEyes:
            case SceneKind::kBrows:
            case SceneKind::kFacialHair:
            case SceneKind::kHeadPart:
                return false;
        }
        return false;
    }

    [[nodiscard]] inline bool DrawsGreyBody(SceneKind a_kind) {
        switch (a_kind) {
            case SceneKind::kBody:
                return true;
            case SceneKind::kSkin:
            case SceneKind::kGear:
            case SceneKind::kHair:
            case SceneKind::kEyes:
            case SceneKind::kBrows:
            case SceneKind::kFacialHair:
            case SceneKind::kHeadPart:
                return false;
        }
        return false;
    }

    [[nodiscard]] inline bool IsAlignedKind(SceneKind a_kind) {
        return a_kind == SceneKind::kHair || a_kind == SceneKind::kFacialHair ||
               a_kind == SceneKind::kEyes || a_kind == SceneKind::kHeadPart;
    }

    // The mannequin's own head is a subject of the anchor, not only its source, on every kind
    [[nodiscard]] inline bool RootConsultsHeadAnchor(bool a_mannequin,
                                                     bool a_mannequinHead,
                                                     SceneKind a_kind) {
        if (a_mannequinHead) {
            return true;  // the figure's own head, on every card
        }
        if (a_mannequin) {
            return false;  // body, hands, feet and tail are skinned; never moved
        }
        return IsAlignedKind(a_kind);  // the item, unchanged
    }

    [[nodiscard]] inline bool RootPublishesHeadAnchor(bool a_mannequin,
                                                      bool a_mannequinHead,
                                                      SceneKind a_kind) {
        if (!a_mannequin) {
            return false;  // only the figure reports where its head bone is
        }
        return a_mannequinHead || IsAlignedKind(a_kind);
    }

    struct TextureSwapEntry {
        static constexpr std::uint32_t kAllGeometry = 0xFFFFFFFFu;
        std::uint32_t              geomIndex{ 0 };
        std::array<std::string, 8> texPaths{};  // record paths, unrooted, TX00..TX07
        // The skin pack rule, a third way to pick a geometry
        std::string                whenTex0Name;
    };

    // What identifies a scene on disk, stable across sessions and load order changes: the plugin name plus local
    // FormID, never a runtime FormID
    struct SceneIdentity {
        std::string              plugin;
        std::uint32_t            localFormId{ 0 };
        std::string              editorId;
        std::string              label;  // the card's name, for its file's name, never identity
        std::int8_t              weaponClass{ -1 };  // WeaponClass, for which way up it's shown. Context, never identity
        std::vector<std::string> modelPaths;
        // Parallel to modelPaths when present; EMPTY when the scene carries no swap anywhere, which is what keeps every
        // swap-less key byte-identical (pinned)
        std::vector<std::vector<TextureSwapEntry>> swaps;
        // Parallel to modelPaths when present; empty when no preview scope covers any path in the scene, which keeps
        // every scope-less key byte-identical (pinned)
        std::vector<std::string> scopeTags;
        std::uint32_t            slotMask{ 0 };  // context, never identity
        SceneKind                kind{ SceneKind::kGear };  // context, never identity
        // How many leading entries of modelPaths are mannequin rather than item
        std::size_t              mannequinPathCount{ 0 };
        // The mannequin's own version, and identity, unlike the count beside it
        std::string              mannequinTag;
        std::size_t              mannequinHeadIndex{ static_cast<std::size_t>(-1) };
        std::size_t              mannequinFeetIndex{ static_cast<std::size_t>(-1) };
        // What a body card needs to rebuild its shape, since the card is built long after it is requested and the
        // slider values cannot be recovered from an identity
        struct BodyShape {
            std::string                                projectFile;
            std::string                                setName;
            std::string                                runtimeMesh;
            // No morphShape here: the build takes the shapes from BodyMorphSource's source, where each shape knows its
            // own geometry, and a copy here could only go stale
            std::vector<std::pair<std::string, float>> sliders;
            // The character's weight as 0..1
            float                                      weight01{ 1.0f };
        };
        std::shared_ptr<const BodyShape> bodyShape;
        // How many leading modelPaths the body morph applies to: one on a body card (its reference mesh), zero
        // elsewhere
        std::size_t morphPathCount{ 0 };
        // How many leading modelPaths are rooted at Data rather than under meshes
        std::size_t dataRootedPathCount{ 0 };
    };

    [[nodiscard]] inline bool StandsUpright(std::uint32_t a_slotMask, bool a_headPart) {
        return a_headPart || (a_slotMask & ~PreviewFilter::kShieldSlotBit) != 0;
    }

    // The mannequin: what a scene wants under its item. kFigure is the body the
    // skin ARMO resolves to plus the race's head.
    enum class MannequinKind : std::uint8_t { kNone, kFigure };

    // Weapons and ammo must answer kNone
    [[nodiscard]] inline MannequinKind MannequinFor(SceneKind    a_kind,
                                                    std::uint32_t a_slotMask) {
        switch (a_kind) {
            case SceneKind::kHair:
            case SceneKind::kFacialHair:
            case SceneKind::kHeadPart:
                return MannequinKind::kFigure;
            case SceneKind::kGear:
                return StandsUpright(a_slotMask, false) ? MannequinKind::kFigure
                                                        : MannequinKind::kNone;
            case SceneKind::kEyes:
                // An eye in a face, rather than a disembodied eyeball.
                return MannequinKind::kFigure;
            case SceneKind::kBody:
            case SceneKind::kSkin:
                // The body is the subject, so composing the mannequin onto it would put this load order's body inside
                // the body being photographed, two near-identical meshes z-fighting
                return MannequinKind::kNone;
            default:
                return MannequinKind::kNone;
        }
    }

    // A TXST texture path as the engine resolves it: relative to Data\Textures, with a leading "textures/" removed
    [[nodiscard]] inline std::string NormalizeTexturePath(std::string_view a_folded) {
        constexpr std::string_view kPrefix{ "textures/" };
        if (a_folded.size() > kPrefix.size() &&
            a_folded.compare(0, kPrefix.size(), kPrefix) == 0) {
            a_folded.remove_prefix(kPrefix.size());
        }
        return std::string{ a_folded };
    }

    [[nodiscard]] inline std::string DiskKeyFor(const SceneIdentity& a_id) {
        char formId[12]{};
        std::snprintf(formId, sizeof formId, "%08x", a_id.localFormId);
        std::string paths;
        for (std::size_t i = 0; i < a_id.modelPaths.size(); ++i) {
            if (!paths.empty()) {
                paths.push_back(';');
            }
            paths += FoldPath(a_id.modelPaths[i]);
            // The scope tag goes after the swaps and before the next path, in a fixed order, or a path carrying both
            // orphans its own thumbnail between runs
            const auto tag = i < a_id.scopeTags.size() ? std::string_view{ a_id.scopeTags[i] }
                                                       : std::string_view{};
            const bool hasSwaps = i < a_id.swaps.size() && !a_id.swaps[i].empty();
            if (!hasSwaps) {
                if (!tag.empty()) {
                    paths.push_back('#');
                    paths += tag;
                }
                continue;
            }
            paths.push_back('@');
            for (std::size_t e = 0; e < a_id.swaps[i].size(); ++e) {
                if (e != 0) {
                    paths.push_back(',');
                }
                const auto& entry = a_id.swaps[i][e];
                if (!entry.whenTex0Name.empty()) {
                    // '=' and the name: a spelling no index or '*' can produce, so a by-name entry never keys like an
                    // indexed one and every existing key is untouched
                    paths.push_back('=');
                    paths += FoldPath(entry.whenTex0Name);
                } else if (entry.geomIndex == TextureSwapEntry::kAllGeometry) {
                    paths.push_back('*');
                } else {
                    paths += std::to_string(entry.geomIndex);
                }
                paths.push_back(':');
                // Normalised, so the two spellings of one texture fold to one
                // key and share one card.
                paths += NormalizeTexturePath(FoldPath(entry.texPaths[0]));
            }
            if (!tag.empty()) {
                paths.push_back('#');
                paths += tag;
            }
        }
        auto key = FoldPath(a_id.plugin) + "|" + formId + "|" +
                   FoldPath(a_id.editorId) + "|" + paths + "|none";
        if (!a_id.mannequinTag.empty()) {
            key += "|";
            key += a_id.mannequinTag;
        }
        return key;
    }

    [[nodiscard]] inline const TextureSwapEntry* SwapFor(
        const std::vector<TextureSwapEntry>& a_entries, std::uint32_t a_index,
        std::string_view a_tex0Name = {}) {
        for (const auto& e : a_entries) {
            if (e.whenTex0Name.empty() && e.geomIndex == a_index) {
                return &e;
            }
        }
        if (!a_tex0Name.empty()) {
            for (const auto& e : a_entries) {
                if (!e.whenTex0Name.empty() && FoldPath(e.whenTex0Name) == FoldPath(a_tex0Name)) {
                    return &e;
                }
            }
        }
        for (const auto& e : a_entries) {
            if (e.whenTex0Name.empty() && e.geomIndex == TextureSwapEntry::kAllGeometry) {
                return &e;
            }
        }
        return nullptr;
    }

    // The cache-decision half: enough of an entry to decide pruning, build
    // order and eviction without holding the entry itself.
    enum class State : std::uint8_t { kQueued, kReady, kFailed };

    struct EntryMeta {
        std::uint64_t requestFrame{ 0 };  // the PRESENT counter, never a Draw counter
        std::uint64_t lastUsed{ 0 };
        State         state{ State::kQueued };
        // The trailing two stay behind state on purpose: the tests build
        // metas positionally as { requestFrame, lastUsed, state, ... }.
        std::uint64_t readyFrame{ 0 };  // the present that made it kReady; 0 = never
        std::uint32_t orderHint{ 0 };   // the card's on-screen index this present
    };

    // How much of a just-readied thumbnail to show, 0..1 over kRevealFrames presents: the card fades in instead of
    // popping, and a cold page filling one card per frame reads as arrival rather than flicker
    inline constexpr std::uint64_t kRevealFrames = 9;

    [[nodiscard]] inline float RevealAlpha(std::uint64_t a_readyFrame,
                                           std::uint64_t a_now) {
        if (a_readyFrame == 0) {
            return 1.0f;
        }
        if (a_now < a_readyFrame) {
            return 0.0f;  // a clock behind the stamp reveals nothing yet
        }
        const auto steps = a_now - a_readyFrame + 1;
        return steps >= kRevealFrames
                   ? 1.0f
                   : static_cast<float>(steps) / static_cast<float>(kRevealFrames);
    }

    // Queued entries whose stamp is two or more presents old were requested by a view nobody is looking at, and pruning
    // them makes scrolling free
    [[nodiscard]] inline std::vector<std::size_t> PruneSelection(
        const std::vector<EntryMeta>& a_entries, std::uint64_t a_currentFrame) {
        std::vector<std::size_t> out;
        for (std::size_t i = 0; i < a_entries.size(); ++i) {
            if (a_entries[i].state == State::kQueued &&
                a_entries[i].requestFrame + 1 < a_currentFrame) {
                out.push_back(i);
            }
        }
        return out;
    }

    [[nodiscard]] inline std::optional<std::size_t> NextToBuild(
        const std::vector<EntryMeta>& a_entries) {
        std::optional<std::size_t> best;
        for (std::size_t i = 0; i < a_entries.size(); ++i) {
            if (a_entries[i].state != State::kQueued) {
                continue;
            }
            if (!best) {
                best = i;
                continue;
            }
            const auto& b = a_entries[*best];
            const auto& c = a_entries[i];
            if (c.requestFrame < b.requestFrame ||
                (c.requestFrame == b.requestFrame && c.orderHint < b.orderHint)) {
                best = i;
            }
        }
        return best;
    }

    // Only Ready entries hold a display handle, so only they count against the cap and only they can be evicted. Never one drawn this
    // frame or the last, as a grid showing more than the cap would evict its own cards and load them again forever
    [[nodiscard]] inline std::optional<std::size_t> LruVictim(
        const std::vector<EntryMeta>& a_entries, std::size_t a_cap, std::uint64_t a_currentFrame) {
        std::size_t                ready = 0;
        std::optional<std::size_t> oldest;
        for (std::size_t i = 0; i < a_entries.size(); ++i) {
            if (a_entries[i].state != State::kReady) {
                continue;
            }
            ++ready;
            if (a_entries[i].lastUsed + 1 >= a_currentFrame) {
                continue;
            }
            if (!oldest || a_entries[i].lastUsed < a_entries[*oldest].lastUsed) {
                oldest = i;
            }
        }
        if (ready <= a_cap) {
            return std::nullopt;
        }
        return oldest;
    }
}  // namespace OS::PreviewGrid
