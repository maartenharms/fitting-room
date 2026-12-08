#include "PCH.h"

#include "RuleStore.h"

#include "BuildChannel.h"
#include "Persistence.h"
#include "RuleCodec.h"

#include <json/json.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <vector>

namespace OS::RuleStore {
    using namespace OS::Rules;

    namespace {
        const auto kRootDir  = BuildChannel::DataRoot();
        const auto kSeedPath = BuildChannel::DataPath("rules.json");
        const auto kPacksDir = BuildChannel::DataPath("Rules");
        // Sanity cap, same reasoning as PresetStore's kMaxPresetBytes: a hand-written rule pack is a few KB even with
        // dozens of rules; anything bigger is not one of ours and must not stall the scan
        constexpr std::uintmax_t kMaxPackBytes = 256 * 1024;

        std::string Lower(std::string a_s) {
            std::ranges::transform(a_s, a_s.begin(), [](unsigned char a_c) {
                return static_cast<char>(std::tolower(a_c));
            });
            return a_s;
        }

        std::mutex g_currentLock;
        RuleSet    g_current;

        std::atomic<bool> g_saveActive{ false };

        std::mutex g_packsLock;
        RuleSet    g_authored;
        RuleSet    g_packs;

        std::set<std::string> g_loggedCollisions;

        std::atomic<bool> g_mirrorPending{ false };

        std::mutex  g_engineStateLock;
        EngineState g_engineState;

        // Caller must hold g_packsLock.
        void ResetPackOverridesLocked() {
            g_packs = g_authored;
            g_loggedCollisions.clear();
        }

        bool ParseRulesDocument(const std::filesystem::path& a_path, RuleSet& a_out,
                                 std::string& a_error, std::vector<std::string>& a_warnings) {
            std::ifstream           in(a_path);
            Json::Value             root;
            Json::CharReaderBuilder rb;
            std::string             errs;
            if (!in || !Json::parseFromStream(rb, in, &root, &errs)) {
                a_error = errs.empty() ? "not valid JSON (open failed)" : errs;
                return false;
            }
            return RuleCodec::JsonToRules(root, a_out, a_error, &a_warnings);
        }

        void RenameAside(const std::filesystem::path& a_path) {
            const std::string bad = a_path.string() + ".bad";
            std::error_code   ec;
            std::filesystem::remove(bad, ec);
            ec.clear();
            std::filesystem::rename(a_path, bad, ec);
            if (ec) {
                spdlog::error("RuleStore: could not preserve rejected '{}' as '{}' ({}); it may "
                              "still be overwritten by the next save.",
                              a_path.string(), bad, ec.message());
            } else {
                spdlog::warn("RuleStore: preserved the rejected file as '{}'.", bad);
            }
        }

        void SaveMirrorNow() {
            const auto      root = RuleCodec::RulesToJson(Snapshot());
            std::error_code ec;
            std::filesystem::create_directories(kRootDir, ec);
            const std::string tmp     = kSeedPath.string() + ".tmp";
            bool              writeOk = false;
            {
                std::ofstream out(tmp, std::ios::trunc);
                if (!out) {
                    spdlog::error("RuleStore: cannot write {}.", tmp);
                    return;
                }
                Json::StreamWriterBuilder wb;
                wb["indentation"] = "  ";
                out << Json::writeString(wb, root);
                writeOk = out.good();
            }  // out closed here - required before remove()/rename() below on Windows
            if (!writeOk) {
                // A partial write (disk full, I/O error) must not become the new rules.json: rename() would replace a
                // good file with truncated JSON
                spdlog::error(
                    "RuleStore: write to {} failed midway; rules.json left untouched.", tmp);
                std::error_code ec2;
                std::filesystem::remove(tmp, ec2);
                return;
            }
            std::filesystem::rename(tmp, kSeedPath, ec);
            if (ec) {  // cross-volume or locked: fall back to copy
                std::filesystem::copy_file(
                    tmp, kSeedPath, std::filesystem::copy_options::overwrite_existing, ec);
                std::filesystem::remove(tmp, ec);
            }
            spdlog::debug("RuleStore: rules.json saved ({} rule(s)).", root["rules"].size());
        }
    }  // namespace

    void WithRules(const std::function<void(RuleSet&)>& a_fn) {
        {
            std::scoped_lock l(g_currentLock);
            a_fn(g_current);
        }
        QueueMirrorSave();
    }

    RuleSet Snapshot() {
        std::scoped_lock l(g_currentLock);
        return g_current;
    }

    RuleSet Merged() {
        RuleSet                out = Snapshot();
        std::set<std::string> ids;
        for (const auto& r : out) {
            ids.insert(r.id);
        }

        std::scoped_lock l(g_packsLock);
        for (const auto& pack : g_packs) {
            if (ids.contains(pack.id)) {
                if (g_loggedCollisions.insert(pack.id).second) {
                    spdlog::warn("RuleStore: pack rule '{}' from '{}' collides with a save "
                                 "rule id; the save's own rule wins, pack rule dropped.",
                                 pack.id, pack.packName);
                }
                continue;
            }
            out.push_back(pack);
        }
        return out;
    }

    void ScanPacks() {
        try {
            RuleSet     collected;
            std::size_t skippedFiles = 0;

            std::error_code ec;
            if (std::filesystem::exists(kPacksDir, ec)) {
                std::vector<std::filesystem::path> files;
                for (const auto& entry : std::filesystem::directory_iterator(kPacksDir, ec)) {
                    if (entry.is_regular_file(ec) &&
                        Lower(entry.path().extension().string()) == ".json") {
                        files.push_back(entry.path());
                    }
                }
                std::ranges::sort(files);

                for (const auto& path : files) {
                    const auto file = path.filename().string();

                    if (const auto size = std::filesystem::file_size(path, ec);
                        !ec && size > kMaxPackBytes) {
                        spdlog::warn("RuleStore: skip pack '{}': {} bytes (cap {}).", file, size,
                                     kMaxPackBytes);
                        ++skippedFiles;
                        continue;
                    }

                    RuleSet                  parsed;
                    std::string              error;
                    std::vector<std::string> warnings;
                    if (!ParseRulesDocument(path, parsed, error, warnings)) {
                        spdlog::warn("RuleStore: skip pack '{}': {}.", file, error);
                        ++skippedFiles;
                        continue;
                    }
                    for (const auto& w : warnings) {
                        spdlog::warn("RuleStore: pack '{}': {}", file, w);
                    }

                    for (auto& rule : parsed) {
                        rule.packName = file;
                        collected.push_back(std::move(rule));
                    }
                    spdlog::info("RuleStore: pack '{}': {} rule(s).", file, parsed.size());
                }
            }

            RuleSet                deduped;
            std::set<std::string> seen;
            for (auto& rule : collected) {
                if (!seen.insert(rule.id).second) {
                    spdlog::warn(
                        "RuleStore: pack '{}': duplicate rule id '{}' (already provided by an "
                        "earlier pack), skipped.",
                        rule.packName, rule.id);
                    continue;
                }
                deduped.push_back(std::move(rule));
            }

            std::size_t authoredCount = 0;
            {
                std::scoped_lock l(g_packsLock);
                const bool wasRescan = !g_authored.empty() || !g_packs.empty();
                g_authored    = deduped;
                g_packs       = std::move(deduped);
                g_loggedCollisions.clear();
                authoredCount = g_authored.size();
                if (wasRescan) {
                    spdlog::info(
                        "RuleStore: pack rescan reset every pack-rule enable override; "
                        "reapply the loaded save's disabled-id list.");
                }
            }
            spdlog::info("RuleStore: {} pack rule(s) loaded, {} file(s) skipped.", authoredCount,
                         skippedFiles);
        } catch (const std::exception& e) {
            spdlog::error("RuleStore: ScanPacks threw: {}; pack state left unchanged.", e.what());
        } catch (...) {
            spdlog::error(
                "RuleStore: ScanPacks threw a non-standard exception; pack state left unchanged.");
        }
    }

    void SetPackRuleEnabled(const std::string& a_id, bool a_enabled) {
        std::scoped_lock l(g_packsLock);
        for (auto& rule : g_packs) {
            if (rule.id == a_id) {
                rule.enabled = a_enabled;
                spdlog::info("RuleStore: pack rule '{}' ({}) {}.", a_id, rule.packName,
                             a_enabled ? "enabled" : "disabled");
                return;
            }
        }
        spdlog::info(
            "RuleStore: SetPackRuleEnabled('{}'): no loaded pack rule with that id (ignored).",
            a_id);
    }

    void QueueMirrorSave(bool a_pairRules) {
        if (!g_saveActive.load(std::memory_order_acquire)) {
            spdlog::debug("RuleStore: QueueMirrorSave skipped - no save loaded yet.");
            return;
        }
        if (g_mirrorPending.exchange(true, std::memory_order_acq_rel)) {
            return;  // one save already queued
        }
        if (a_pairRules) {
            Persistence::QueueLibrarySave(false);
        }
        auto* task = SKSE::GetTaskInterface();
        if (!task) {
            g_mirrorPending.store(false, std::memory_order_release);
            SaveMirrorNow();  // startup edge: save inline
            return;
        }
        task->AddTask([] {
            g_mirrorPending.store(false, std::memory_order_release);
            // Defensive: a background file save must never take the game down.
            try {
                SaveMirrorNow();
            } catch (const std::exception& e) {
                spdlog::error("RuleStore: SaveMirrorNow threw: {}", e.what());
            } catch (...) {
                spdlog::error("RuleStore: SaveMirrorNow threw a non-standard exception.");
            }
        });
    }

    bool LoadSeed(RuleSet& a_out) {
        a_out.clear();
        try {
            std::error_code ec;
            if (!std::filesystem::exists(kSeedPath, ec)) {
                spdlog::info("RuleStore: no rules.json seed yet (fresh install).");
                return false;
            }
            std::string              error;
            std::vector<std::string> warnings;
            if (!ParseRulesDocument(kSeedPath, a_out, error, warnings)) {
                spdlog::error("RuleStore: rules.json rejected: {}.", error);
                a_out.clear();
                RenameAside(kSeedPath);
                return false;
            }
            for (const auto& w : warnings) {
                spdlog::warn("RuleStore: rules.json: {}", w);
            }
            spdlog::info("RuleStore: loaded {} rule(s) from the rules.json seed.", a_out.size());
            return true;
        } catch (const std::exception& e) {
            spdlog::error("RuleStore: LoadSeed threw: {}; treating rules.json as unreadable.",
                          e.what());
            a_out.clear();
            return false;
        } catch (...) {
            spdlog::error(
                "RuleStore: LoadSeed threw a non-standard exception; treating rules.json as "
                "unreadable.");
            a_out.clear();
            return false;
        }
    }

    void OnSaveLoaded(RuleSet a_fromCoSave) {
        std::size_t count = 0;
        {
            std::scoped_lock l(g_currentLock);
            g_current = std::move(a_fromCoSave);
            count     = g_current.size();
        }
        {
            std::scoped_lock l(g_packsLock);
            ResetPackOverridesLocked();
        }
        {
            std::scoped_lock l(g_engineStateLock);
            g_engineState = EngineState{};
        }
        g_saveActive.store(true, std::memory_order_release);
        spdlog::info("RuleStore: save loaded with {} rule(s).", count);
    }

    void OnNewGame() {
        RuleSet seed;
        LoadSeed(seed);
        std::size_t count = 0;
        {
            std::scoped_lock l(g_currentLock);
            g_current = std::move(seed);
            count     = g_current.size();
        }
        {
            std::scoped_lock l(g_packsLock);
            ResetPackOverridesLocked();
        }
        {
            std::scoped_lock l(g_engineStateLock);
            g_engineState = EngineState{};
        }
        g_saveActive.store(true, std::memory_order_release);
        spdlog::info("RuleStore: new game rule set ready ({} rule(s)).", count);
    }

    void OnRevert() {
        g_saveActive.store(false, std::memory_order_release);
        {
            std::scoped_lock l(g_currentLock);
            g_current.clear();
        }
        {
            std::scoped_lock l(g_packsLock);
            ResetPackOverridesLocked();
        }
        {
            std::scoped_lock l(g_engineStateLock);
            g_engineState = EngineState{};
        }
        spdlog::info("RuleStore: reverted; rule state cleared pending the next load.");
    }

    EngineState GetEngineState() {
        std::scoped_lock l(g_engineStateLock);
        return g_engineState;
    }

    void SetEngineState(EngineState a_state) {
        std::scoped_lock l(g_engineStateLock);
        g_engineState = std::move(a_state);
    }

    std::vector<std::string> DisabledPackRuleIds() {
        std::vector<std::string> out;
        std::scoped_lock         l(g_packsLock);
        for (const auto& rule : g_packs) {
            if (!rule.enabled) {
                out.push_back(rule.id);
            }
        }
        return out;
    }

    void RenameOutfitEverywhere(const std::string& a_from, const std::string& a_to) {
        if (a_from.empty() || a_from == a_to) {
            return;  // nothing to rewrite, or not actually a rename
        }
        std::size_t rulesChanged = 0;
        {
            // The pure rewrite itself lives in RuleModel.h (RenameBasesIn) so it is shared with RuleModelTests, not
            // reimplemented here under a lock where a test can't reach it
            std::scoped_lock l(g_currentLock);
            rulesChanged = RenameBasesIn(g_current, a_from, a_to);
        }
        bool pinChanged = false;
        {
            std::scoped_lock l(g_engineStateLock);
            if (g_engineState.pinned && g_engineState.pinnedName == a_from) {
                g_engineState.pinnedName = a_to;
                pinChanged               = true;
            }
        }
        if (rulesChanged == 0 && !pinChanged) {
            return;
        }
        spdlog::info("RuleStore: outfit renamed '{}' -> '{}': {} rule base(s){}.", a_from, a_to,
                     rulesChanged, pinChanged ? ", pin" : "");
        QueueMirrorSave();
    }
}  // namespace OS::RuleStore
