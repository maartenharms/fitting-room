#include "Favorites.h"

#include "FUCK/FUCK_API.h"

#include <atomic>
#include <mutex>

namespace OS::Favorites {
    namespace {
        // FUCK keeps the favourites, in Fitting Room's favourites.json, with its combos'. This is a copy to read from
        constexpr const char* kList = "Styles";

        std::mutex        g_mutex;
        FavoriteSet       g_set;                    // guarded by g_mutex
        std::atomic<bool> g_any{ false };           // fast path: skip the lock when nothing is starred
    }

    // After SettingsUI::Register has connected to FUCK
    void LoadAtStartup() {
        std::scoped_lock l(g_mutex);
        std::string blob;
        FUCK::ForEachFavourite(kList, [&](const char* a_line) {
            blob += a_line;
            blob += '\n';
        });
        g_set.LoadLines(blob);
        g_any.store(g_set.Size() > 0, std::memory_order_relaxed);
        spdlog::info("Favorites: {} favorited style(s) loaded.", g_set.Size());
    }

    bool IsFavorite(const StyleRefKey& a_key) {
        if (!g_any.load(std::memory_order_relaxed) || a_key.Empty()) {
            return false;  // fast path: nothing starred, no lock
        }
        std::scoped_lock l(g_mutex);
        return g_set.Contains(a_key);
    }

    bool IsFavoriteLine(std::string_view a_line) {
        if (!g_any.load(std::memory_order_relaxed) || a_line.empty()) {
            return false;  // fast path: nothing starred, no lock
        }
        std::scoped_lock l(g_mutex);
        return g_set.ContainsLine(a_line);
    }

    bool ToggleLine(std::string a_line) {
        std::scoped_lock l(g_mutex);
        const bool now = g_set.ToggleLine(a_line);
        if (!a_line.empty()) {
            FUCK::SetFavourite(kList, a_line.c_str(), now);
        }
        g_any.store(g_set.Size() > 0, std::memory_order_relaxed);
        return now;
    }

    bool Toggle(const StyleRefKey& a_key) {
        return !a_key.Empty() && ToggleLine(FavoriteSet::KeyLine(a_key));
    }

    std::size_t Count() {
        std::scoped_lock l(g_mutex);
        return g_set.Size();
    }
}  // namespace OS::Favorites
