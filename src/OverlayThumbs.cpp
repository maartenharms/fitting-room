#include "OverlayThumbs.h"

#include "BuildChannel.h"
#include "FuckCompat.h"
#include "PreviewPng.h"
#include "WorkerGuard.h"  // no worker body may reach terminate

#include <DirectXTex.h>

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace OS::OverlayThumbs {
    namespace {
        constexpr std::uint32_t kThumbPx = 128;

        enum class Stage : std::uint8_t {
            kQueued,   // wanted, worker has not finished
            kOnDisk,   // PNG written, waiting for a Pump to make it a handle
            kReady,
            kFailed,
        };

        struct Entry {
            Stage                 stage{ Stage::kQueued };
            Alpha                 alpha{ Alpha::kUnknown };
            std::filesystem::path png;
            FUCK::Image           image;
        };

        constexpr double kMaskClearFraction = 0.05;
        constexpr std::uint8_t kClearAlpha  = 8;
        constexpr double        kWhiteMaskFraction = 0.90;
        constexpr std::uint8_t  kWhiteMin          = 200;
        constexpr std::uint8_t  kWhiteSpread       = 40;
        constexpr int kVerdictVersion = 2;

        std::mutex                                     g_lock;
        std::unordered_map<std::string, Entry>         g_entries;  // keyed by texture path
        std::deque<std::string>                        g_queue;
        std::condition_variable                        g_wake;
        bool                                           g_stopping{ false };
        std::unique_ptr<std::thread>                   g_worker;
        std::filesystem::path                          g_root;
        bool                                           g_rootResolved{ false };

        std::filesystem::path ResolveRoot() {
            const auto      primary = BuildChannel::DataPath("OverlayThumbs");
            std::error_code ec;
            // Thumbnails there mean it already works, so there's no probe, as under MO2 its file would leave an empty
            // OverlayThumbs in Overwrite even with the thumbnails in a mod
            if (!std::filesystem::is_empty(primary, ec) && !ec) {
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
                return primary;
            }
            char buf[MAX_PATH]{};
            FUCK::GetPluginConfigPath("Fitting Room", buf, sizeof buf);
            if (buf[0] != '\0') {
                const auto fallback = std::filesystem::path{ buf } / "OverlayThumbs";
                std::filesystem::create_directories(fallback, ec);
                return fallback;
            }
            return primary;
        }

        [[nodiscard]] std::string KeyFrom(const std::string& a_texturePath,
                                          std::uint64_t a_size, std::uint64_t a_stamp) {
            std::string lowered = a_texturePath;
            std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const auto hash = std::hash<std::string>{}(
                lowered + "|" + std::to_string(a_size) + "|" + std::to_string(a_stamp) + "|" +
                std::to_string(kThumbPx) + "|v" + std::to_string(kVerdictVersion));
            char buf[32]{};
            std::snprintf(buf, sizeof buf, "%016llx",
                          static_cast<unsigned long long>(hash));
            return std::string{ buf };
        }

        [[nodiscard]] std::string DiskKey(const std::string&           a_texturePath,
                                          const std::filesystem::path& a_source) {
            std::error_code sizeEc;
            const auto      rawSize = std::filesystem::file_size(a_source, sizeEc);
            const std::uint64_t size = sizeEc ? 0u : static_cast<std::uint64_t>(rawSize);
            std::error_code timeEc;
            const auto      wt = std::filesystem::last_write_time(a_source, timeEc);
            const std::uint64_t stamp =
                timeEc ? 0u : static_cast<std::uint64_t>(wt.time_since_epoch().count());
            return KeyFrom(a_texturePath, size, stamp);
        }

        [[nodiscard]] std::string DiskKey(const std::string& a_texturePath,
                                          std::size_t        a_archivedSize) {
            return KeyFrom(a_texturePath, static_cast<std::uint64_t>(a_archivedSize), 0u);
        }

        [[nodiscard]] const char* SuffixFor(Alpha a_alpha) {
            switch (a_alpha) {
                case Alpha::kMask:      return "-mask.png";
                case Alpha::kWhiteMask: return "-white.png";
                case Alpha::kArt:
                case Alpha::kUnknown:
                    break;
            }
            return "-art.png";
        }

        [[nodiscard]] std::filesystem::path PngFor(const std::filesystem::path& a_root,
                                                   const std::string&           a_key,
                                                   Alpha                        a_alpha) {
            return a_root / (a_key + SuffixFor(a_alpha));
        }

        // Whether a decoded thumbnail is real overlay art, a tint mask with no
        // transparency, or a tint mask with a shape (white RGB under the alpha).
        [[nodiscard]] Alpha ClassifyAlpha(const std::vector<std::uint8_t>& a_rgba) {
            if (a_rgba.empty()) {
                return Alpha::kArt;
            }
            const std::size_t pixels = a_rgba.size() / 4;
            std::size_t       clear  = 0;
            std::size_t       white  = 0;
            for (std::size_t i = 0; i < pixels; ++i) {
                const auto* px = &a_rgba[i * 4];
                if (px[3] < kClearAlpha) {
                    ++clear;
                    continue;
                }
                const auto lo = (std::min)({ px[0], px[1], px[2] });
                const auto hi = (std::max)({ px[0], px[1], px[2] });
                if (lo >= kWhiteMin && hi - lo <= kWhiteSpread) {
                    ++white;
                }
            }
            const double fraction = static_cast<double>(clear) / static_cast<double>(pixels);
            if (fraction < kMaskClearFraction) {
                return Alpha::kMask;
            }
            const std::size_t painted = pixels - clear;
            if (painted != 0 &&
                static_cast<double>(white) / static_cast<double>(painted) >= kWhiteMaskFraction) {
                return Alpha::kWhiteMask;
            }
            return Alpha::kArt;
        }

        [[nodiscard]] std::filesystem::path SourceFor(const std::string& a_texturePath) {
            std::string native = a_texturePath;
            std::replace(native.begin(), native.end(), '\\', '/');
            return std::filesystem::path{ "Data/textures" } / native;
        }

        constexpr std::size_t kMaxArchivedDds = 128ull * 1024ull * 1024ull;

        [[nodiscard]] std::vector<std::uint8_t> ArchiveBytes(const std::string& a_texturePath) {
            std::string full = a_texturePath;
            std::replace(full.begin(), full.end(), '/', '\\');
            full = "textures\\" + full;
            RE::BSResourceNiBinaryStream stream{ full.c_str() };
            if (!stream.good() || !stream.stream) {
                return {};
            }
            const std::size_t total = stream.stream->totalSize;
            if (total == 0 || total > kMaxArchivedDds) {
                return {};
            }
            std::vector<std::uint8_t> bytes(total);
            if (!stream.read(reinterpret_cast<char*>(bytes.data()),
                             static_cast<std::uint32_t>(total))) {
                return {};
            }
            return bytes;
        }

        [[nodiscard]] bool BuildPngFrom(DirectX::ScratchImage&       loaded,
                                        const std::filesystem::path& a_root,
                                        const std::string&           a_key,
                                        std::filesystem::path&       a_dest,
                                        Alpha&                       a_alpha) {
            HRESULT hr = S_OK;
            const auto& meta = loaded.GetMetadata();
            const auto* top  = loaded.GetImage(0, 0, 0);
            if (!top) {
                return false;
            }

            // Already RGBA is used as it is, as converting to the same format is refused. That covers the
            // 24-bit masks too, which the loader expands to it
            DirectX::ScratchImage rgba;
            const DirectX::Image* plain = top;
            if (DirectX::IsCompressed(meta.format)) {
                hr = DirectX::Decompress(*top, DXGI_FORMAT_R8G8B8A8_UNORM, rgba);
            } else if (meta.format != DXGI_FORMAT_R8G8B8A8_UNORM) {
                hr = DirectX::Convert(*top, DXGI_FORMAT_R8G8B8A8_UNORM,
                                      DirectX::TEX_FILTER_DEFAULT | DirectX::TEX_FILTER_FORCE_NON_WIC,
                                      DirectX::TEX_THRESHOLD_DEFAULT, rgba);
            }
            if (FAILED(hr)) {
                spdlog::debug("OverlayThumbs: format {} couldn't be converted ({:#010x}).",
                              static_cast<int>(meta.format), static_cast<std::uint32_t>(hr));
                return false;
            }
            if (rgba.GetImageCount() > 0) {
                plain = rgba.GetImage(0, 0, 0);
            }

            // FANT rather than the default filter, because the default routes through WIC and WIC wants a COM apartment
            // this thread has not initialised
            DirectX::ScratchImage scaled;
            hr = DirectX::Resize(*plain, kThumbPx, kThumbPx,
                                 DirectX::TEX_FILTER_FANT, scaled);
            if (FAILED(hr)) {
                return false;
            }
            const auto* out = scaled.GetImage(0, 0, 0);
            if (!out || !out->pixels) {
                return false;
            }

            std::vector<std::uint8_t> packed;
            packed.resize(static_cast<std::size_t>(kThumbPx) * kThumbPx * 4);
            for (std::uint32_t y = 0; y < kThumbPx; ++y) {
                std::memcpy(packed.data() + static_cast<std::size_t>(y) * kThumbPx * 4,
                            out->pixels + static_cast<std::size_t>(y) * out->rowPitch,
                            static_cast<std::size_t>(kThumbPx) * 4);
            }
            a_alpha = ClassifyAlpha(packed);
            a_dest  = PngFor(a_root, a_key, a_alpha);
            return PreviewPng::WriteRgba(a_dest, packed, kThumbPx, kThumbPx);
        }

        [[nodiscard]] bool BuildPng(const std::filesystem::path& a_source,
                                    const std::filesystem::path& a_root,
                                    const std::string&           a_key,
                                    std::filesystem::path&       a_dest,
                                    Alpha&                       a_alpha) {
            DirectX::ScratchImage loaded;
            if (FAILED(DirectX::LoadFromDDSFile(a_source.wstring().c_str(),
                                                DirectX::DDS_FLAGS_NONE, nullptr, loaded))) {
                return false;
            }
            return BuildPngFrom(loaded, a_root, a_key, a_dest, a_alpha);
        }

        [[nodiscard]] bool BuildPngFromMemory(const std::vector<std::uint8_t>& a_bytes,
                                              const std::filesystem::path&     a_root,
                                              const std::string&               a_key,
                                              std::filesystem::path&           a_dest,
                                              Alpha&                           a_alpha) {
            DirectX::ScratchImage loaded;
            if (FAILED(DirectX::LoadFromDDSMemory(a_bytes.data(), a_bytes.size(),
                                                  DirectX::DDS_FLAGS_NONE, nullptr, loaded))) {
                return false;
            }
            return BuildPngFrom(loaded, a_root, a_key, a_dest, a_alpha);
        }

        void BuildOne(const std::string& wanted) {
                const auto source = SourceFor(wanted);
                std::error_code ec;
                bool            ok = false;
                std::filesystem::path dest;
                Alpha                 alpha = Alpha::kUnknown;
                const bool                loose = std::filesystem::exists(source, ec) && !ec;
                std::vector<std::uint8_t> archived;
                if (!loose) {
                    archived = ArchiveBytes(wanted);
                }
                if (loose || !archived.empty()) {
                    const auto key = loose ? DiskKey(wanted, source)
                                           : DiskKey(wanted, archived.size());
                    for (const auto candidate : { Alpha::kArt, Alpha::kMask, Alpha::kWhiteMask }) {
                        const auto path = PngFor(g_root, key, candidate);
                        if (std::filesystem::exists(path, ec) && !ec) {
                            dest  = path;
                            alpha = candidate;
                            ok    = true;
                            break;
                        }
                    }
                    if (!ok) {
                        ok = loose ? BuildPng(source, g_root, key, dest, alpha)
                                   : BuildPngFromMemory(archived, g_root, key, dest, alpha);
                    }
                }

                std::lock_guard lock(g_lock);
                auto            it = g_entries.find(wanted);
                if (it == g_entries.end()) {
                    return;
                }
                if (ok) {
                    it->second.png   = dest;
                    it->second.alpha = alpha;
                    it->second.stage = Stage::kOnDisk;
                } else {
                    it->second.stage = Stage::kFailed;
                    spdlog::debug("OverlayThumbs: '{}' could not be read.", wanted);
                }
        }

        void WorkerLoop() {
            for (;;) {
                std::string wanted;
                {
                    std::unique_lock lock(g_lock);
                    g_wake.wait(lock, [] { return g_stopping || !g_queue.empty(); });
                    if (g_stopping) {
                        return;
                    }
                    wanted = std::move(g_queue.front());
                    g_queue.pop_front();
                }

                // Guarded per item, not per thread, and the difference is the whole point here
                if (!WorkerGuard::RunOnce("OverlayThumbs", [&] { BuildOne(wanted); })) {
                    std::lock_guard lock(g_lock);
                    auto            it = g_entries.find(wanted);
                    if (it != g_entries.end()) {
                        it->second.stage = Stage::kFailed;
                    }
                }
            }
        }

        void EnsureWorker() {
            if (!g_rootResolved) {
                g_rootResolved = true;
                g_root         = ResolveRoot();
                spdlog::info("OverlayThumbs: cache root '{}'.", g_root.string());
            }
            if (!g_worker) {
                g_worker = std::make_unique<std::thread>(WorkerLoop);
            }
        }
    }  // namespace

    ImTextureID Texture(const std::string& a_texturePath) {
        if (a_texturePath.empty()) {
            return static_cast<ImTextureID>(0);
        }
        std::lock_guard lock(g_lock);
        EnsureWorker();
        auto it = g_entries.find(a_texturePath);
        if (it == g_entries.end()) {
            g_entries.emplace(a_texturePath, Entry{});
            g_queue.push_back(a_texturePath);
            g_wake.notify_one();
            return static_cast<ImTextureID>(0);
        }
        if (it->second.stage == Stage::kReady && it->second.image.IsLoaded()) {
            return it->second.image.GetID();
        }
        return static_cast<ImTextureID>(0);
    }

    bool Failed(const std::string& a_texturePath) {
        std::lock_guard lock(g_lock);
        const auto      it = g_entries.find(a_texturePath);
        return it != g_entries.end() && it->second.stage == Stage::kFailed;
    }

    Alpha AlphaKind(const std::string& a_texturePath) {
        std::lock_guard lock(g_lock);
        const auto      it = g_entries.find(a_texturePath);
        return it == g_entries.end() ? Alpha::kUnknown : it->second.alpha;
    }

    void Pump() {
        std::string           wanted;
        std::filesystem::path png;
        {
            std::lock_guard lock(g_lock);
            for (auto& [path, entry] : g_entries) {
                if (entry.stage == Stage::kOnDisk) {
                    wanted = path;
                    png    = entry.png;
                    break;  // at most one per present
                }
            }
        }
        if (wanted.empty()) {
            return;
        }

        // Constructed outside the lock
        FUCK::Image image(png.string().c_str());

        std::lock_guard lock(g_lock);
        auto            it = g_entries.find(wanted);
        if (it == g_entries.end()) {
            return;
        }
        if (image.IsLoaded()) {
            it->second.image = std::move(image);
            it->second.stage = Stage::kReady;
        } else {
            it->second.stage = Stage::kFailed;
            spdlog::debug("OverlayThumbs: '{}' built but would not load.", png.string());
        }
    }

    void ForgetAll() {
        std::lock_guard lock(g_lock);
        g_entries.clear();
        g_queue.clear();
    }
}  // namespace OS::OverlayThumbs
