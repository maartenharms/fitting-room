#pragma once

#include "Outfit.h"  // StyleRefKey

#include <cctype>
#include <set>
#include <string>
#include <string_view>

namespace OS {
    // The set of styles the player has starred
    class FavoriteSet {
    public:
        static std::string KeyLine(const StyleRefKey& a_key) {
            return a_key.modName + "|" + std::to_string(a_key.localFormID);
        }

        // A key for something that is not a form: OBody presets are bare names with no plugin and no form ID, so there
        // is nothing to build a StyleRefKey out of
        static std::string NamedKeyLine(std::string_view a_kind, std::string_view a_name) {
            return "@" + std::string{ a_kind } + "|" + std::string{ a_name };
        }

        [[nodiscard]] bool Contains(const StyleRefKey& a_key) const {
            return !a_key.Empty() && ContainsLine(KeyLine(a_key));
        }
        [[nodiscard]] bool ContainsLine(std::string_view a_line) const {
            return !a_line.empty() && keys_.contains(std::string{ a_line });
        }

        bool Toggle(const StyleRefKey& a_key) {
            return a_key.Empty() ? false : ToggleLine(KeyLine(a_key));
        }
        bool ToggleLine(std::string a_line) {
            if (a_line.empty()) {
                return false;
            }
            if (const auto it = keys_.find(a_line); it != keys_.end()) {
                keys_.erase(it);
                return false;
            }
            keys_.insert(std::move(a_line));
            return true;
        }

        void Add(const StyleRefKey& a_key) {
            if (!a_key.Empty()) {
                keys_.insert(KeyLine(a_key));
            }
        }
        void Remove(const StyleRefKey& a_key) {
            if (!a_key.Empty()) {
                keys_.erase(KeyLine(a_key));
            }
        }

        [[nodiscard]] std::size_t Size() const { return keys_.size(); }

        // Newline-joined key lines (sorted, since keys_ is a std::set). Round-trips through LoadLines.
        [[nodiscard]] std::string Serialize() const {
            std::string s;
            for (const auto& k : keys_) {
                s += k;
                s += '\n';
            }
            return s;
        }

        // Replace the set from a newline-delimited blob (tolerant of CRLF and
        // blank lines), e.g. FUCK's list of them, joined.
        void LoadLines(std::string_view a_text) {
            keys_.clear();
            std::size_t i = 0;
            while (i <= a_text.size()) {
                const std::size_t nl  = a_text.find('\n', i);
                const std::size_t end = nl == std::string_view::npos ? a_text.size() : nl;
                std::string_view  line = a_text.substr(i, end - i);
                if (!line.empty() && line.back() == '\r') {
                    line.remove_suffix(1);
                }
                if (!line.empty()) {
                    keys_.emplace(line);
                }
                if (nl == std::string_view::npos) {
                    break;
                }
                i = nl + 1;
            }
        }

    private:
        std::set<std::string> keys_;
    };

    namespace Favorites {
        void LoadAtStartup();  // kDataLoaded - before the editor can open

        [[nodiscard]] bool IsFavorite(const StyleRefKey& a_key);

        // Flip + persist immediately; returns the new state (true = favorited).
        bool Toggle(const StyleRefKey& a_key);

        [[nodiscard]] bool IsFavoriteLine(std::string_view a_line);
        bool               ToggleLine(std::string a_line);

        [[nodiscard]] inline std::string BodyKey(std::string_view a_preset) {
            return FavoriteSet::NamedKeyLine("body", a_preset);
        }

        [[nodiscard]] inline std::string DyeKey(std::string_view a_id) {
            return FavoriteSet::NamedKeyLine("dye", a_id);
        }

        [[nodiscard]] inline std::string SkinKey(std::string_view a_packId) {
            return FavoriteSet::NamedKeyLine("skin", a_packId);
        }

        [[nodiscard]] inline std::string OverlayKey(std::string_view a_path) {
            std::string folded;
            folded.reserve(a_path.size());
            for (const char c : a_path) {
                folded.push_back(c == '/' ? '\\'
                                          : static_cast<char>(std::tolower(
                                                static_cast<unsigned char>(c))));
            }
            return FavoriteSet::NamedKeyLine("overlay", folded);
        }

        [[nodiscard]] std::size_t Count();
    }  // namespace Favorites
}  // namespace OS
