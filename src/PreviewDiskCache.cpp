#include "PreviewDiskCache.h"

#include "BuildChannel.h"
#include "FuckCompat.h"  // FUCK::GetPluginConfigPath, the fallback root
#include "PreviewGrid.h"
#include "Settings.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <system_error>
#include <unordered_map>

namespace OS::PreviewDiskCache {
    std::uint32_t ThumbnailPx() {
        // EditorUI's tooltipPicture before the resolution scale, and half again, so the enlarged card is drawn finer than it's shown
        constexpr float kTooltipPx = 256.0f * 1.5f;
        const float     scale      = FUCK::GetResolutionScale();
        const auto      tooltip    = static_cast<std::uint32_t>(std::ceil(kTooltipPx * (scale > 0.0f ? scale : 1.0f) / 64.0f)) * 64u;
        return (std::min)(1024u, (std::max)(Settings::GetSingleton().previewThumbPx, tooltip));
    }

    namespace {
        constexpr const char* kRendererVersion = "fittingroom-preview-png-v29";

        // All state is render-thread-only (the drain is the sole caller), so
        // plain members and no lock, the PreviewCache contract.
        struct Store {
            std::filesystem::path       root;
            PreviewManifest::Manifest   manifest;
            std::uint64_t               tick{ 0 };
            std::uint64_t               bytes{ 0 };  // ready entries' file sizes
            bool                        dirty{ false };
            bool                        loaded{ false };
            bool                        collisionSaid{ false };
            // Each file's owner by its folded name, so two keys never share a file, and the names chosen but not yet
            // marked ready
            std::unordered_map<std::string, std::string> owners;
            std::unordered_map<std::string, std::string> pending;
        };
        Store* g_store = nullptr;  // leaked at exit on purpose, IconImages' reason

        std::filesystem::path ManifestPath(const Store& a_s) {
            return a_s.root / "manifest.json";
        }

        // As UTF-8, since a name can be in any language and a plain string would be read in the system's code page
        std::filesystem::path FileFor(const Store& a_s, const std::string& a_file) {
            return a_s.root / std::filesystem::path{ std::u8string{ a_file.begin(), a_file.end() } };
        }

        std::string Folded(std::string a_file) {
            for (auto& c : a_file) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            return a_file;
        }

        std::filesystem::path ResolveRoot() {
            const auto primary = BuildChannel::DataPath("PreviewCache");
            std::error_code ec;
            // A manifest there means the cache already works, so there's no probe, as under MO2 its file would leave an empty
            // PreviewCache in Overwrite even with the cache in a mod
            if (std::filesystem::exists(primary / "manifest.json", ec)) {
                spdlog::info("PreviewDiskCache: root '{}'", primary.string());
                return primary;
            }
            std::filesystem::create_directories(primary, ec);
            const auto probe = primary / "probe.tmp";
            {
                std::ofstream out(probe, std::ios::binary | std::ios::trunc);
                out << "probe";
            }
            std::ifstream in(probe, std::ios::binary);
            std::string   text{ std::istreambuf_iterator<char>(in),
                              std::istreambuf_iterator<char>() };
            in.close();
            std::filesystem::remove(probe, ec);
            if (text == "probe") {
                spdlog::info("PreviewDiskCache: root '{}' (vfs write probe passed).",
                             primary.string());
                return primary;
            }
            char buf[MAX_PATH]{};
            FUCK::GetPluginConfigPath("Fitting Room", buf, sizeof buf);
            if (buf[0] != '\0') {
                const auto fallback = std::filesystem::path{ buf } / "PreviewCache";
                std::filesystem::create_directories(fallback, ec);
                spdlog::warn(
                    "PreviewDiskCache: the Data tree refused the write probe, so the "
                    "cache lives at '{}' instead.",
                    fallback.string());
                return fallback;
            }
            spdlog::warn(
                "PreviewDiskCache: no writable root anywhere, so thumbnails rebuild "
                "every session.");
            return primary;
        }

        void WipeImages(Store& a_s) {
            std::error_code ec;
            for (const auto& entry :
                 std::filesystem::directory_iterator(a_s.root, ec)) {
                std::error_code entryEc;
                if (entry.is_regular_file(entryEc) && entry.path().extension() == ".png") {
                    std::filesystem::remove(entry.path(), entryEc);
                }
            }
            std::filesystem::remove(ManifestPath(a_s), ec);
            a_s.owners.clear();
            a_s.pending.clear();
        }

        Store& Get() {
            if (g_store) {
                return *g_store;
            }
            const auto t0 = std::chrono::steady_clock::now();
            g_store       = new Store{};
            g_store->root = ResolveRoot();
            g_store->manifest.thumbnailSize = ThumbnailPx();
            g_store->manifest.rendererVersion = kRendererVersion;

            std::size_t   statted = 0;
            std::ifstream in(ManifestPath(*g_store), std::ios::binary);
            if (in) {
                const std::string text{ std::istreambuf_iterator<char>(in),
                                        std::istreambuf_iterator<char>() };
                const auto parsed = PreviewManifest::FromText(
                    text, g_store->manifest.thumbnailSize, kRendererVersion);
                if (parsed) {
                    g_store->manifest = *parsed;
                    for (auto& [hash, e] : g_store->manifest.entries) {
                        g_store->tick = (std::max)(g_store->tick, e.updatedTick);
                        if (e.status != PreviewManifest::Status::kReady) {
                            continue;
                        }
                        g_store->owners[Folded(e.file)] = hash;
                        if (e.bytes == 0) {
                            std::error_code ec;
                            const auto      size = std::filesystem::file_size(
                                FileFor(*g_store, e.file), ec);
                            if (ec) {
                                continue;
                            }
                            e.bytes = size;
                            ++statted;
                        }
                        g_store->bytes += e.bytes;
                    }
                    if (statted > 0) {
                        g_store->dirty = true;
                    }
                } else {
                    spdlog::info(
                        "PreviewDiskCache: manifest stale or unreadable, starting the "
                        "cache over.");
                    WipeImages(*g_store);
                }
            }
            g_store->loaded = true;
            spdlog::debug("PreviewDiskCache: disk-cache.manifest.load {} entries in "
                          "{:.1f} ms ({} needed a size from disk).",
                          g_store->manifest.entries.size(),
                          std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - t0)
                              .count(),
                          statted);
            return *g_store;
        }

        std::string HashOf(const std::string& a_diskKey) {
            char buf[20]{};
            std::snprintf(buf, sizeof buf, "%016llX",
                          static_cast<unsigned long long>(
                              PreviewGrid::Fnv1a64(a_diskKey)));
            return buf;
        }

        void ForgetBytes(Store& a_s, const std::string& a_hash) {
            const auto it = a_s.manifest.entries.find(a_hash);
            if (it == a_s.manifest.entries.end() ||
                it->second.status != PreviewManifest::Status::kReady) {
                return;
            }
            a_s.bytes -= (std::min)(a_s.bytes, it->second.bytes);
        }

        void EvictToBudget(Store& a_s) {
            const std::uint64_t budget =
                static_cast<std::uint64_t>(Settings::GetSingleton().previewCacheMiB) *
                1024ull * 1024ull;
            while (a_s.bytes > budget) {
                std::string   victim;
                std::uint64_t oldest = ~0ull;
                for (const auto& [hash, e] : a_s.manifest.entries) {
                    if (e.status == PreviewManifest::Status::kReady &&
                        e.updatedTick < oldest) {
                        oldest = e.updatedTick;
                        victim = hash;
                    }
                }
                if (victim.empty()) {
                    break;
                }
                auto&           e = a_s.manifest.entries[victim];
                std::error_code ec;
                const auto      path = FileFor(a_s, e.file);
                a_s.owners.erase(Folded(e.file));
                ForgetBytes(a_s, victim);
                std::filesystem::remove(path, ec);
                a_s.manifest.entries.erase(victim);
                a_s.dirty = true;
            }
        }
    }  // namespace

    Hit Lookup(const std::string& a_diskKey) {
        auto& s = Get();
        Hit   hit;
        const auto it = s.manifest.entries.find(HashOf(a_diskKey));
        if (it == s.manifest.entries.end()) {
            return hit;
        }
        if (it->second.key != a_diskKey) {
            if (!s.collisionSaid) {
                s.collisionSaid = true;
                spdlog::warn(
                    "PreviewDiskCache: fnv collision between '{}' and '{}'; the "
                    "second key rebuilds every session. Worth knowing, harmless.",
                    it->second.key, a_diskKey);
            }
            return hit;
        }
        switch (it->second.status) {
            case PreviewManifest::Status::kReady:
                hit.status = PreviewManifest::Status::kReady;
                hit.file   = FileFor(s, it->second.file);
                break;
            case PreviewManifest::Status::kFailed:
                hit.status        = PreviewManifest::Status::kFailed;
                hit.failureReason = it->second.failureReason;
                break;
            case PreviewManifest::Status::kStale:
            case PreviewManifest::Status::kMissing:
                break;  // both read as missing, so the card re-renders
        }
        return hit;
    }

    std::filesystem::path PathFor(const std::string& a_diskKey, std::string_view a_plugin,
                                  std::string_view a_label) {
        auto&      s    = Get();
        const auto hash = HashOf(a_diskKey);
        // A picture made again keeps its file
        if (const auto it = s.manifest.entries.find(hash);
            it != s.manifest.entries.end() && it->second.key == a_diskKey && !it->second.file.empty()) {
            s.pending[hash] = it->second.file;
            return FileFor(s, it->second.file);
        }
        // Three characters of the hash, and more only while another key holds that name
        const auto  full = PreviewGrid::Fnv1a64(a_diskKey);
        std::string file;
        for (std::size_t tag = 3; tag <= 16; ++tag) {
            file             = PreviewGrid::ReadableFileFor(a_plugin, a_label, full, tag);
            const auto owner = s.owners.find(Folded(file));
            if (owner == s.owners.end() || owner->second == hash) {
                break;
            }
        }
        s.pending[hash] = file;
        return FileFor(s, file);
    }

    void MarkReady(const std::string& a_diskKey, std::uint32_t a_w, std::uint32_t a_h) {
        auto&      s    = Get();
        const auto hash = HashOf(a_diskKey);
        const auto chosen = s.pending.find(hash);
        if (chosen == s.pending.end()) {
            spdlog::warn("PreviewDiskCache: '{}' was marked ready without a file chosen for it.", a_diskKey);
            return;
        }
        ForgetBytes(s, hash);
        if (const auto it = s.manifest.entries.find(hash);
            it != s.manifest.entries.end() && !it->second.file.empty() && it->second.file != chosen->second) {
            s.owners.erase(Folded(it->second.file));
        }
        PreviewManifest::Entry e;
        e.key         = a_diskKey;
        e.status      = PreviewManifest::Status::kReady;
        e.file        = chosen->second;
        s.pending.erase(chosen);
        s.owners[Folded(e.file)] = hash;
        e.width       = a_w;
        e.height      = a_h;
        e.updatedTick = ++s.tick;
        std::error_code ec;
        if (const auto size = std::filesystem::file_size(FileFor(s, e.file), ec); !ec) {
            e.bytes = size;
        }
        s.bytes += e.bytes;
        s.manifest.entries[hash] = std::move(e);
        s.dirty = true;
        EvictToBudget(s);
    }

    void MarkFailed(const std::string& a_diskKey, const std::string& a_reason) {
        auto&      s    = Get();
        const auto hash = HashOf(a_diskKey);
        ForgetBytes(s, hash);
        s.pending.erase(hash);
        if (const auto it = s.manifest.entries.find(hash); it != s.manifest.entries.end() && !it->second.file.empty()) {
            s.owners.erase(Folded(it->second.file));
        }
        PreviewManifest::Entry e;
        e.key           = a_diskKey;
        e.status        = PreviewManifest::Status::kFailed;
        e.failureReason = a_reason;
        e.updatedTick   = ++s.tick;
        s.manifest.entries[hash] = std::move(e);
        s.dirty = true;
    }

    void FlushIfDirty() {
        auto& s = Get();
        if (!s.dirty) {
            return;
        }
        const auto t0   = std::chrono::steady_clock::now();
        const auto text = PreviewManifest::ToText(s.manifest);
        const auto tmp  = std::filesystem::path{ ManifestPath(s) }.concat(L".tmp");
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) {
                spdlog::warn("PreviewDiskCache: manifest write failed, staying dirty.");
                return;
            }
            out << text;
            if (!out) {
                spdlog::warn("PreviewDiskCache: manifest write failed, staying dirty.");
                return;
            }
        }
        std::error_code ec;
        std::filesystem::rename(tmp, ManifestPath(s), ec);
        if (ec) {
            std::filesystem::remove(ManifestPath(s), ec);
            std::filesystem::rename(tmp, ManifestPath(s), ec);
        }
        if (ec) {
            spdlog::warn("PreviewDiskCache: manifest rename failed: {}.", ec.message());
            return;
        }
        s.dirty = false;
        spdlog::debug("PreviewDiskCache: disk-cache.manifest.save {} entries in "
                      "{:.1f} ms.",
                      s.manifest.entries.size(),
                      std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0)
                          .count());
    }

    void RebuildAll() {
        auto& s = Get();
        WipeImages(s);
        s.manifest.entries.clear();
        s.bytes = 0;
        s.tick  = 0;
        s.dirty = false;
        spdlog::info("PreviewDiskCache: rebuilt empty on request; thumbnails render "
                     "again as they are browsed.");
    }
}  // namespace OS::PreviewDiskCache
