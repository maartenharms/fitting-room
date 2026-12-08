#include "OverlayTextures.h"

#include "OverlayLocations.h"
#include "OverlayPlan.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <system_error>
#include <thread>
#include <unordered_set>
#include <utility>

namespace OS::OverlayTextures {
    namespace {
        std::atomic<std::uint64_t>            g_generation{ 0 };
        std::atomic<int>                      g_active{ 0 };
        std::atomic<std::shared_ptr<const Snapshot>> g_snapshot{
            std::make_shared<const Snapshot>()
        };

        // Where overlay art lives, relative to the textures root. skee's own
        // default texture sits directly under it.
        constexpr const char* kOverlaysDir = "actors/character/overlays";

        constexpr const char* kTintMasksDir = "actors/character/character assets/tintmasks";

        struct ArchiveProbe {
            std::size_t asked = 0;  // rows the filesystem could not answer
            std::size_t found = 0;  // of those, rows an archive holds
            double      ms    = 0.0;
        };

        [[nodiscard]] bool TextureResolves(const std::filesystem::path& a_texturesRoot,
                                           const std::string& a_path, ArchiveProbe& a_probe) {
            std::error_code ec;
            if (std::filesystem::exists(a_texturesRoot / a_path, ec) && !ec) {
                return true;
            }
            const auto  start = std::chrono::steady_clock::now();
            std::string full  = "textures\\" + a_path;
            RE::BSResourceNiBinaryStream stream{ full.c_str() };
            const bool                   ok = stream.good();
            a_probe.ms += std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - start)
                              .count();
            ++a_probe.asked;
            if (ok) {
                ++a_probe.found;
            }
            return ok;
        }
    }  // namespace

    Snapshot ScanRoot(const std::filesystem::path& a_texturesRoot) {
        Snapshot   snap;
        const auto root = a_texturesRoot / kOverlaysDir;

        std::vector<std::string> missing;

        std::size_t unreadable = 0;

        const auto walk = [&](const std::filesystem::path& a_root, bool a_tintMasks) {
            std::error_code ec;
            if (!std::filesystem::exists(a_root, ec) || ec) {
                missing.push_back(a_root.string());
                return;
            }

            std::filesystem::recursive_directory_iterator it{
                a_root, std::filesystem::directory_options::skip_permission_denied, ec
            };
            if (ec) {
                snap.diagnostic += "could not walk " + a_root.string() + ": " + ec.message() + " ";
                return;
            }

            const auto take = [&](const std::filesystem::directory_entry& entry) {
                std::error_code fileEc;
                if (!entry.is_regular_file(fileEc) || fileEc) {
                    return;
                }
                const auto& file = entry.path();
                auto        ext  = file.extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });
                if (ext != ".dds") {
                    return;
                }
                ++snap.filesSeen;

                auto overridePath = OverlayPlan::FromScanPath(file.string());
                if (overridePath.empty()) {
                    return;
                }

                if (OverlayPlan::IsMapTexture(overridePath)) {
                    ++snap.mapsSkipped;
                    return;
                }

                Entry item;
                item.name   = OverlayPlan::DisplayName(overridePath);
                item.folder = OverlayPlan::PackFolder(overridePath);
                item.tintMask  = a_tintMasks;
                item.locations = OverlayLocations::For(overridePath);
                item.registered = OverlayLocations::Registered(overridePath);
                item.warpaint   = OverlayLocations::IsWarpaint(item.registered);
                item.path       = std::move(overridePath);
                if (a_tintMasks) {
                    ++snap.tintMasks;
                }
                snap.entries.push_back(std::move(item));
            };

            const std::filesystem::recursive_directory_iterator end{};
            while (it != end) {
                try {
                    take(*it);
                } catch (const std::exception& e) {
                    ++unreadable;
                    spdlog::warn("OverlayTextures: skipped an entry under {} that could not "
                                 "be read: {}", a_root.string(), e.what());
                } catch (...) {
                    ++unreadable;
                    spdlog::warn("OverlayTextures: skipped an entry under {} that threw "
                                 "something that is not a std::exception.", a_root.string());
                }
                std::error_code stepEc;
                it.increment(stepEc);
                if (stepEc) {
                    snap.diagnostic += "the walk of " + a_root.string() +
                                       " stopped early: " + stepEc.message() + " ";
                    break;
                }
            }
        };

        walk(root, false);
        walk(a_texturesRoot / kTintMasksDir, true);

        std::unordered_set<std::string> walked;
        walked.reserve(snap.entries.size() * 2);
        for (const auto& entry : snap.entries) {
            walked.insert(OverlayLocations::Key(entry.path));
        }
        std::size_t  seeded = 0;
        ArchiveProbe archives;
        for (const auto& path : OverlayLocations::TablePaths()) {
            if (walked.contains(path)) {
                continue;
            }
            if (OverlayPlan::IsMapTexture(path)) {
                continue;
            }
            if (!TextureResolves(a_texturesRoot, path, archives)) {
                continue;
            }
            ++snap.filesSeen;
            Entry item;
            item.name   = OverlayPlan::DisplayName(path);
            item.folder = OverlayPlan::PackFolder(path);
            if (item.folder.empty()) {
                const auto cut = path.find_last_of('\\');
                if (cut != std::string::npos) {
                    const auto dir  = path.substr(0, cut);
                    const auto up   = dir.find_last_of('\\');
                    const auto leaf = up == std::string::npos ? dir : dir.substr(up + 1);
                    const auto firstCut = dir.find('\\');
                    const auto top =
                        firstCut == std::string::npos ? dir : dir.substr(0, firstCut);
                    item.folder = (top == leaf) ? leaf : top + " / " + leaf;
                }
            }
            item.tintMask   = OverlayPlan::IsTintMaskPath(path);
            item.locations  = OverlayLocations::For(path);
            item.registered = OverlayLocations::Registered(path);
            item.warpaint   = OverlayLocations::IsWarpaint(item.registered);
            item.path       = path;
            if (item.tintMask) {
                ++snap.tintMasks;
            }
            snap.entries.push_back(std::move(item));
            ++seeded;
        }
        if (seeded != 0) {
            snap.diagnostic += std::to_string(seeded) + " registered files outside the "
                               "scanned roots added from the table. ";
        }
        // The archive half of that, priced. It is the number to compare against
        // if this scan is ever suspected of costing the page its first open.
        if (archives.asked != 0) {
            snap.diagnostic += std::to_string(archives.found) + " of " +
                               std::to_string(archives.asked) +
                               " row(s) the filesystem could not see were found in an "
                               "archive, in " +
                               std::to_string(static_cast<int>(archives.ms + 0.5)) + " ms. ";
        }

        if (snap.entries.empty() && !missing.empty()) {
            snap.diagnostic += "no art at " + missing.front();
            return snap;
        }

        std::unordered_set<std::string> present;
        present.reserve(snap.entries.size() * 2);
        for (const auto& entry : snap.entries) {
            present.insert(OverlayLocations::Key(entry.path));
        }
        for (auto& entry : snap.entries) {
            if (entry.tintMask) {
                continue;
            }
            const auto twin = OverlayLocations::MaskTwinOf(entry.path);
            if (twin.empty() || !present.contains(twin)) {
                continue;
            }
            if (OverlayLocations::MaskTwinIsRedundant(entry.path, twin)) {
                entry.maskTwin = true;
                ++snap.masksHidden;
            }
        }

        std::sort(snap.entries.begin(), snap.entries.end(),
                  [](const Entry& a_lhs, const Entry& a_rhs) {
                      if (a_lhs.tintMask != a_rhs.tintMask) {
                          return !a_lhs.tintMask;
                      }
                      if (a_lhs.folder != a_rhs.folder) {
                          return a_lhs.folder < a_rhs.folder;
                      }
                      return a_lhs.name < a_rhs.name;
                  });

        snap.diagnostic += std::to_string(snap.entries.size() - snap.tintMasks) +
                           " overlay textures and " + std::to_string(snap.tintMasks) +
                           " tint masks from " + std::to_string(snap.filesSeen) + " files (" +
                           std::to_string(snap.mapsSkipped) + " maps skipped, " +
                           std::to_string(snap.masksHidden) +
                           " warpaint mask copies of art already listed).";
        if (unreadable != 0) {
            snap.diagnostic +=
                " " + std::to_string(unreadable) + " entry/entries could not be read and were "
                "skipped.";
        }
        return snap;
    }

    void RequestScan() {
        const auto requested = g_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        g_active.fetch_add(1, std::memory_order_acq_rel);
        std::thread([requested]() {
            struct ActiveGuard {
                ~ActiveGuard() { g_active.fetch_sub(1, std::memory_order_acq_rel); }
            } activeGuard;
            try {
                auto next       = ScanRoot("Data/textures");
                next.generation = requested;
                spdlog::info("OverlayTextures: {}", next.diagnostic);
                if (g_generation.load(std::memory_order_acquire) == requested) {
                    g_snapshot.store(std::make_shared<const Snapshot>(std::move(next)),
                                     std::memory_order_release);
                }
            } catch (const std::exception& e) {
                spdlog::critical(
                    "OverlayTextures: the texture scan threw and was abandoned, so the page shows the previous scan: "
                    "{}",
                    e.what() ? e.what() : "a std::exception with no message");
                if (const auto logger = spdlog::default_logger()) {
                    logger->flush();
                }
            } catch (...) {
                spdlog::critical(
                    "OverlayTextures: the texture scan threw a non-standard exception and was abandoned");
                if (const auto logger = spdlog::default_logger()) {
                    logger->flush();
                }
            }
        }).detach();
    }

    std::shared_ptr<const Snapshot> Get() {
        return g_snapshot.load(std::memory_order_acquire);
    }

    bool Scanning() { return g_active.load(std::memory_order_acquire) != 0; }
}  // namespace OS::OverlayTextures
