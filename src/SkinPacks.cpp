#include "SkinPacks.h"

#include "OverlayPlan.h"  // FromScanPath, the one way a disk path becomes an override path

#include <algorithm>
#include <atomic>
#include <system_error>
#include <thread>
#include <utility>

namespace OS::SkinPacks {
    namespace {
        std::atomic<std::uint64_t>                   g_generation{ 0 };
        std::atomic<int>                             g_active{ 0 };
        std::atomic<std::shared_ptr<const Snapshot>> g_snapshot{
            std::make_shared<const Snapshot>()
        };

        constexpr const char* kSkinsDir = "FittingRoom/skins";
    }  // namespace

    Snapshot ScanRoot(const std::filesystem::path& a_texturesRoot) {
        Snapshot        snap;
        const auto      root = a_texturesRoot / kSkinsDir;
        std::error_code ec;
        if (!std::filesystem::exists(root, ec) || ec) {
            snap.diagnostic = "no skins folder at " + root.string();
            return snap;
        }

        std::filesystem::recursive_directory_iterator it{
            root, std::filesystem::directory_options::skip_permission_denied, ec
        };
        if (ec) {
            snap.diagnostic = "could not walk " + root.string() + ": " + ec.message();
            return snap;
        }

        std::size_t loose      = 0;
        std::size_t duplicates = 0;
        std::size_t unreadable = 0;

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

            const auto overridePath = OverlayPlan::FromScanPath(file.string());
            if (overridePath.empty()) {
                return;
            }
            const auto before = snap.packs.size();
            const auto id     = SkinPlan::AddFile(snap.packs, overridePath);
            if (id.empty()) {
                ++loose;  // sitting at the root, in no pack
                return;
            }
            // AddFile keeps the first of two same-named files in one pack and
            // says nothing; the count is how a pack author finds out.
            if (snap.packs.size() == before) {
                const auto* pack = Find(snap, id);
                if (pack && pack->files.at(SkinPlan::FileName(overridePath)) != overridePath) {
                    ++duplicates;
                }
            }
        };

        const std::filesystem::recursive_directory_iterator end{};
        while (it != end) {
            try {
                take(*it);
            } catch (const std::exception& e) {
                ++unreadable;
                spdlog::warn("SkinPacks: skipped an entry under {} that could not be read: {}",
                             root.string(), e.what());
            } catch (...) {
                ++unreadable;
                spdlog::warn("SkinPacks: skipped an entry under {} that threw something that "
                             "is not a std::exception.", root.string());
            }
            std::error_code stepEc;
            it.increment(stepEc);
            if (stepEc) {
                snap.diagnostic +=
                    "the walk of " + root.string() + " stopped early: " + stepEc.message() + " ";
                break;
            }
        }

        std::sort(snap.packs.begin(), snap.packs.end(),
                  [](const SkinPlan::Pack& a_lhs, const SkinPlan::Pack& a_rhs) {
                      return SkinPlan::Lower(a_lhs.id) < SkinPlan::Lower(a_rhs.id);
                  });

        snap.diagnostic += std::to_string(snap.packs.size()) + " skin pack(s) from " +
                           std::to_string(snap.filesSeen) + " files";
        if (loose != 0) {
            snap.diagnostic += ", " + std::to_string(loose) + " loose at the root and ignored";
        }
        if (duplicates != 0) {
            snap.diagnostic += ", " + std::to_string(duplicates) +
                               " same-named file(s) inside one pack (the first found is used)";
        }
        if (unreadable != 0) {
            snap.diagnostic += ", " + std::to_string(unreadable) +
                               " entry/entries that could not be read and were skipped";
        }
        snap.diagnostic += ".";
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
                spdlog::info("SkinPacks: {}", next.diagnostic);
                for (const auto& pack : next.packs) {
                    spdlog::info("SkinPacks:   '{}' with {} file(s).", pack.id, pack.Count());
                }
                if (g_generation.load(std::memory_order_acquire) == requested) {
                    g_snapshot.store(std::make_shared<const Snapshot>(std::move(next)),
                                     std::memory_order_release);
                }
            } catch (const std::exception& e) {
                spdlog::critical(
                    "SkinPacks: the skin pack scan threw and was abandoned, so the page shows the previous scan: {}",
                    e.what() ? e.what() : "a std::exception with no message");
                if (const auto logger = spdlog::default_logger()) {
                    logger->flush();
                }
            } catch (...) {
                spdlog::critical(
                    "SkinPacks: the skin pack scan threw a non-standard exception and was abandoned");
                if (const auto logger = spdlog::default_logger()) {
                    logger->flush();
                }
            }
        }).detach();
    }

    std::shared_ptr<const Snapshot> Get() {
        return g_snapshot.load(std::memory_order_acquire);
    }

    std::shared_ptr<const Snapshot> EnsureScanned() {
        auto current = g_snapshot.load(std::memory_order_acquire);
        if (current && current->generation != 0) {
            return current;  // somebody has already published a real one
        }
        const auto requested = g_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        auto       next      = ScanRoot("Data/textures");
        next.generation      = requested;
        spdlog::info("SkinPacks: scanned on demand, no page had asked yet: {}", next.diagnostic);
        auto published = std::make_shared<const Snapshot>(std::move(next));
        if (g_generation.load(std::memory_order_acquire) == requested) {
            g_snapshot.store(published, std::memory_order_release);
        }
        return published;
    }

    bool Scanning() { return g_active.load(std::memory_order_acquire) != 0; }

    const SkinPlan::Pack* Find(const Snapshot& a_snap, std::string_view a_id) {
        for (const auto& pack : a_snap.packs) {
            if (pack.id == a_id) {
                return &pack;
            }
        }
        return nullptr;
    }
}  // namespace OS::SkinPacks
