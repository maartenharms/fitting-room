#include "PaintScrape.h"

#include "OverlayLocations.h"
#include "OverlayTextures.h"  // the rescan that carries the new answers to the cards
#include "Settings.h"         // [Debug] bPaintScrape, the CTD A/B switch

#include <json/json.h>

#include <cstddef>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <unordered_map>

namespace OS::PaintScrape {
    namespace {
        using OverlayLocations::Mask;

        constexpr const char* kPanelsPath = "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance";

        struct ListSpec {
            const char* fn;
            const char* alias;
            Mask        bit;
            const char* label;
        };

        constexpr ListSpec kLists[] = {
            { "RSM_AddWarpaints", "FR_orig_RSM_AddWarpaints", OverlayLocations::kWarpaint,
              "warpaint" },
            { "RSM_AddBodyPaints", "FR_orig_RSM_AddBodyPaints",
              OverlayLocations::Bit(OverlayPlan::Location::kBody), "body" },
            { "RSM_AddHandPaints", "FR_orig_RSM_AddHandPaints",
              OverlayLocations::Bit(OverlayPlan::Location::kHands), "hands" },
            { "RSM_AddFeetPaints", "FR_orig_RSM_AddFeetPaints",
              OverlayLocations::Bit(OverlayPlan::Location::kFeet), "feet" },
            { "RSM_AddFacePaints", "FR_orig_RSM_AddFacePaints",
              OverlayLocations::Bit(OverlayPlan::Location::kFace), "face" },
        };
        constexpr std::size_t kListCount = std::size(kLists);

        // ---- what was captured ------------------------------------------------
        std::mutex                             g_lock;
        std::unordered_map<std::string, Mask>  g_rows;
        std::size_t                            g_entries[kListCount]{};
        std::size_t                            g_malformed = 0;

        // Install state, main thread only.
        bool          g_installed      = false;
        std::size_t   g_wrapped        = 0;  // how many of the five went on
        int           g_attempts       = 0;
        std::uint32_t g_generation     = 0;  // bumped on every open and close
        bool          g_menuOpen       = false;

        constexpr int kMaxAttempts = 30;

        void Note(std::size_t a_list, const char* a_entry) {
            if (!a_entry) {
                return;
            }
            const auto paths = OverlayLocations::PathsInEntry(a_entry);
            std::scoped_lock lock{ g_lock };
            ++g_entries[a_list];
            if (paths.empty()) {
                ++g_malformed;
                return;
            }
            for (const auto& path : paths) {
                auto& mask = g_rows[OverlayLocations::Key(path)];
                mask = static_cast<Mask>(mask | kLists[a_list].bit);
            }
        }

        // ---- the wrapper -------------------------------------------------------

        class Recorder : public RE::GFxFunctionHandler {
        public:
            explicit Recorder(std::size_t a_list) : list(a_list) {}

            void Call(Params& a_params) override {
                // A Scaleform callback must never throw into the player.
                try {
                    Forward(a_params);
                } catch (...) {
                    spdlog::error("PaintScrape: forwarding {} threw; RaceMenu's {} list may be "
                                  "short this trip.",
                                  kLists[list].fn, kLists[list].label);
                }
                try {
                    Record(a_params);
                } catch (...) {
                    spdlog::error("PaintScrape: recording {} threw; the scrape is incomplete.",
                                  kLists[list].fn);
                }
            }

        private:
            void Forward(Params& a_params) {
                RE::GFxValue        self;
                RE::GFxValue*       target = nullptr;
                if (a_params.thisPtr && a_params.thisPtr->IsObject()) {
                    target = a_params.thisPtr;
                } else if (a_params.movie &&
                           a_params.movie->GetVariable(&self, kPanelsPath) && self.IsObject()) {
                    target = &self;
                }
                if (!target) {
                    spdlog::error("PaintScrape: {} was called with no object to forward to, so "
                                  "RaceMenu's {} list lost this pack's rows.",
                                  kLists[list].fn, kLists[list].label);
                    return;
                }
                if (!target->Invoke(kLists[list].alias, a_params.retVal, a_params.args,
                                    a_params.argCount)) {
                    spdlog::error("PaintScrape: {} could not be forwarded to {}; RaceMenu's {} "
                                  "list lost this pack's rows.",
                                  kLists[list].fn, kLists[list].alias, kLists[list].label);
                }
            }

            void Record(Params& a_params) {
                if (a_params.argCount >= 1 && a_params.args && a_params.args[0].IsArray()) {
                    const auto& list0 = a_params.args[0];
                    const auto  count = list0.GetArraySize();
                    for (std::uint32_t i = 0; i < count; ++i) {
                        RE::GFxValue entry;
                        if (list0.GetElement(i, &entry) && entry.IsString()) {
                            Note(list, entry.GetString());
                        }
                    }
                    return;
                }
                for (std::uint32_t i = 0; i < a_params.argCount && a_params.args; ++i) {
                    if (a_params.args[i].IsString()) {
                        Note(list, a_params.args[i].GetString());
                    }
                }
            }

            std::size_t list;
        };

        Recorder* HandlerFor(std::size_t a_list) {
            static Recorder* handlers[kListCount] = {};
            if (!handlers[a_list]) {
                handlers[a_list] = new Recorder(a_list);
            }
            return handlers[a_list];
        }

        // ---- installing --------------------------------------------------------

        enum class Probe {
            kNoMovie,    // RaceMenu is not up, or has no movie yet
            kNoPanels,   // the movie is there and the panels instance is not
            kReady,      // the panels instance is there
        };

        Probe ProbePanels(RE::GFxMovieView*& a_movie, RE::GFxValue& a_panels) {
            auto* const ui = RE::UI::GetSingleton();
            if (!ui) {
                return Probe::kNoMovie;
            }
            const auto menu = ui->GetMenu(RE::RaceSexMenu::MENU_NAME);
            if (!menu || !menu->uiMovie) {
                return Probe::kNoMovie;
            }
            a_movie = menu->uiMovie.get();
            if (!a_movie->GetVariable(&a_panels, kPanelsPath) || !a_panels.IsObject()) {
                return Probe::kNoPanels;
            }
            return Probe::kReady;
        }

        // The measurement the whole route was gated on, written once per attempt
        // that mattered rather than every frame.
        void SayProbe(int a_attempt, Probe a_probe, const RE::GFxValue& a_panels) {
            if (a_probe != Probe::kReady) {
                spdlog::debug("PaintScrape: attempt {}: {}.", a_attempt,
                             a_probe == Probe::kNoMovie
                                 ? "the RaceSex Menu has no movie yet"
                                 : "the movie is up but _root.RaceSexMenuBaseInstance."
                                   "RaceSexPanelsInstance is not there yet");
                return;
            }
            RE::GFxValue member;
            const bool   has = a_panels.GetMember(kLists[1].fn, &member);
            spdlog::debug("PaintScrape: attempt {}: RaceSexPanelsInstance exists; {} is {} "
                         "(GFx type {}).",
                         a_attempt, kLists[1].fn,
                         has && member.IsObject() ? "callable" : "NOT there",
                         has ? static_cast<int>(member.GetType()) : -1);
        }

        bool Install(int a_attempt) {
            RE::GFxMovieView* movie = nullptr;
            RE::GFxValue      panels;
            const auto        probe = ProbePanels(movie, panels);
            if (a_attempt == 1 || probe == Probe::kReady) {
                SayProbe(a_attempt, probe, panels);
            }
            if (probe != Probe::kReady) {
                return false;
            }

            if (panels.HasMember(kLists[0].alias)) {
                spdlog::debug("PaintScrape: already wrapped on this movie, attempt {} did "
                             "nothing.",
                             a_attempt);
                g_installed = true;
                return true;
            }

            std::size_t wrapped = 0;
            for (std::size_t i = 0; i < kListCount; ++i) {
                RE::GFxValue original;
                if (!panels.GetMember(kLists[i].fn, &original) || !original.IsObject()) {
                    spdlog::warn("PaintScrape: {} is not on RaceSexPanelsInstance, so the {} "
                                 "list cannot be read.",
                                 kLists[i].fn, kLists[i].label);
                    continue;
                }
                if (!panels.SetMember(kLists[i].alias, original)) {
                    spdlog::warn("PaintScrape: could not park {} as {}; leaving it alone.",
                                 kLists[i].fn, kLists[i].alias);
                    continue;
                }
                RE::GFxValue wrapper;
                movie->CreateFunction(&wrapper, HandlerFor(i));
                if (!wrapper.IsObject() || !panels.SetMember(kLists[i].fn, wrapper)) {
                    // Put it back. A half-installed list whose original is only
                    // under the alias is a paint list RaceMenu never gets.
                    panels.SetMember(kLists[i].fn, original);
                    panels.DeleteMember(kLists[i].alias);
                    spdlog::warn("PaintScrape: could not wrap {}, so it was left as it was.",
                                 kLists[i].fn);
                    continue;
                }
                ++wrapped;
            }

            g_wrapped   = wrapped;
            g_installed = wrapped > 0;
            spdlog::debug("PaintScrape: wrapped {} of {} paint list(s) on attempt {}.", wrapped,
                         kListCount, a_attempt);
            return g_installed;
        }

        void Uninstall() {
            RE::GFxMovieView* movie = nullptr;
            RE::GFxValue      panels;
            if (ProbePanels(movie, panels) != Probe::kReady) {
                return;
            }
            for (std::size_t i = 0; i < kListCount; ++i) {
                RE::GFxValue original;
                if (!panels.GetMember(kLists[i].alias, &original) || !original.IsObject()) {
                    continue;
                }
                panels.SetMember(kLists[i].fn, original);
                panels.DeleteMember(kLists[i].alias);
            }
        }

        // ---- the file ----------------------------------------------------------

        [[nodiscard]] std::string NowStamp() {
            const auto now = std::time(nullptr);
            std::tm    local{};
            if (localtime_s(&local, &now) != 0) {
                return "unknown";
            }
            char buffer[32]{};
            if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &local) == 0) {
                return "unknown";
            }
            return buffer;
        }

        // Returns the row count written, or 0 when nothing was written.
        std::size_t WriteScrape() {
            std::unordered_map<std::string, Mask> rows;
            std::size_t                           entries[kListCount]{};
            std::size_t                           malformed = 0;
            {
                std::scoped_lock lock{ g_lock };
                rows = g_rows;
                for (std::size_t i = 0; i < kListCount; ++i) {
                    entries[i] = g_entries[i];
                }
                malformed = g_malformed;
            }

            if (g_wrapped != kListCount) {
                spdlog::warn("PaintScrape: only {} of {} lists were wrapped, so nothing was written",
                             g_wrapped, kListCount);
                return 0;
            }
            if (rows.empty()) {
                spdlog::debug("PaintScrape: RaceMenu closed with no paint rows seen, so the "
                             "scrape file was left as it was.");
                return 0;
            }

            Json::Value root{ Json::objectValue };
            Json::Value paints{ Json::objectValue };
            for (const auto& [key, mask] : rows) {
                paints[key] = OverlayLocations::MaskToLists(mask);
            }
            root["paints"] = paints;

            Json::Value header{ Json::objectValue };
            header["when"]  = NowStamp();
            header["rows"]  = static_cast<Json::UInt64>(rows.size());
            Json::Value seen{ Json::objectValue };
            for (std::size_t i = 0; i < kListCount; ++i) {
                seen[kLists[i].label] = static_cast<Json::UInt64>(entries[i]);
            }
            header["entries"]   = seen;
            header["malformed"] = static_cast<Json::UInt64>(malformed);
            root["scraped"] = header;

            const auto file = OverlayLocations::ScrapedFile();
            std::error_code ec;
            std::filesystem::create_directories(file.parent_path(), ec);
            std::ofstream out{ file };
            if (!out) {
                spdlog::error("PaintScrape: could not open {} for writing, so this trip's "
                              "reading was lost.",
                              file.string());
                return 0;
            }
            Json::StreamWriterBuilder builder;
            builder["indentation"] = "  ";
            out << Json::writeString(builder, root);
            out.close();
            if (!out) {
                spdlog::error("PaintScrape: {} did not write cleanly.", file.string());
                return 0;
            }
            return rows.size();
        }

        void Attempt(std::uint32_t a_generation) {
            // A retry queued before the menu shut must not run after it: the
            // movie it was queued for is gone and the next open gets its own.
            if (a_generation != g_generation || !g_menuOpen || g_installed) {
                return;
            }
            ++g_attempts;
            if (Install(g_attempts)) {
                return;
            }
            if (g_attempts >= kMaxAttempts) {
                spdlog::warn("PaintScrape: gave up after {} attempts; RaceMenu's lists were "
                             "not readable this trip.",
                             g_attempts);
                return;
            }
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask([a_generation] { Attempt(a_generation); });
            }
        }
    }  // namespace

    void OnRaceMenuOpened() {
        if (!Settings::GetSingleton().paintScrape) {
            spdlog::debug("PaintScrape: disabled by [Debug] bPaintScrape, the menu "
                         "visit goes unwrapped.");
            return;
        }
        ++g_generation;
        g_menuOpen  = true;
        g_installed = false;
        g_wrapped   = 0;
        g_attempts  = 0;
        {
            std::scoped_lock lock{ g_lock };
            g_rows.clear();
            for (auto& count : g_entries) {
                count = 0;
            }
            g_malformed = 0;
        }
        Attempt(g_generation);
    }

    void OnRaceMenuClosed() {
        if (!g_menuOpen) {
            return;
        }
        g_menuOpen = false;
        ++g_generation;  // any queued retry is now stale
        if (!g_installed) {
            return;
        }
        Uninstall();

        const auto rows = WriteScrape();
        if (rows == 0) {
            return;
        }
        const auto report = OverlayLocations::Load();
        spdlog::debug("PaintScrape: {} row(s) written to {}. OverlayLocations reloaded: {}",
                     rows, OverlayLocations::ScrapedFile().filename().string(),
                     report.diagnostic);
        OverlayTextures::RequestScan();
    }
}  // namespace OS::PaintScrape
