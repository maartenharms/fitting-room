#include "Requip.h"

#include "OutfitDye.h"
#include "HitEffects.h"  // the two hit-effect bodies the library declares and does not define
#include "RequipFlourish.h"
#include "Settings.h"

#include <atomic>
#include <chrono>
#include <cstdio>   // sscanf, for the INI colour
#include <cstdlib>  // strtoul, for the INI form ids
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace OS::Requip {
    namespace {
        using Clock = std::chrono::steady_clock;
        using RequipFlourish::Phase;
        using RequipFlourish::Teardown;

        std::mutex        g_lock;
        Phase             g_phase{ Phase::kIdle };
        Clock::time_point g_phaseStart{};
        std::uint32_t     g_waitFrames{ 0 };
        RE::FormID        g_actorId{ 0 };
        std::size_t       g_armedShapes{ 0 };

        std::uint32_t         g_slotMask{ 0 };
        std::function<void()> g_commit;

        // Read without the lock from Tick's first line, so it must be atomic.
        std::atomic<bool> g_sessionLive{ false };

        // The Seamstone violet, parsed from the INI once per flourish.
        RE::NiColor g_peak{ 0.59f, 0.35f, 0.86f };

        constexpr const char* kEsp      = "FittingRoomLore.esp";
        constexpr RE::FormID  kArtID    = 0x806;  // ARTO the ground plume and body aura
        constexpr RE::FormID  kShaderID = 0x807;  // EFSH the membrane pass over the actor

        std::vector<RE::BGSArtObject*> g_art;
        // Played per changed garment, on the garment's own node.
        std::vector<RE::BGSArtObject*> g_slotArt;
        RE::TESEffectShader*           g_shader{ nullptr };

        void PlayCue(RE::Actor* a_actor, const std::string& a_editorID) {
            if (!a_actor || a_editorID.empty()) {
                return;
            }
            auto* const am = RE::BSAudioManager::GetSingleton();
            if (!am) {
                return;
            }
            RE::BSSoundHandle handle;
            am->GetSoundHandleByName(handle, a_editorID.c_str(), 0x10);
            if (!handle.IsValid()) {
                static std::set<std::string> reported;
                if (reported.insert(a_editorID).second) {
                    spdlog::warn("Requip: no sound descriptor named '{}' in this load "
                                 "order, so the cue is silent.", a_editorID);
                }
                return;
            }
            handle.SetPosition(a_actor->GetPosition());
            handle.Play();
        }

        template <class T>
        [[nodiscard]] T* LookupSpec(RE::TESDataHandler* a_dh, const std::string& a_spec,
                                    const char* a_key) {
            if (a_spec.empty()) {
                return nullptr;  // not set; the ESP records are the default
            }
            const auto bar = a_spec.find('|');
            if (bar == std::string::npos || bar == 0 || bar + 1 >= a_spec.size()) {
                spdlog::warn("Requip: {} = '{}' is not Plugin.esm|0xFORMID.", a_key,
                             a_spec);
                return nullptr;
            }
            const std::string plugin = a_spec.substr(0, bar);
            const std::string idText = a_spec.substr(bar + 1);

            char*             stop = nullptr;
            const unsigned long id = std::strtoul(idText.c_str(), &stop, 16);
            if (stop == idText.c_str() || id == 0) {
                spdlog::warn("Requip: {} = '{}' has no readable form id.", a_key,
                             a_spec);
                return nullptr;
            }

            auto* const form =
                a_dh->LookupForm<T>(static_cast<RE::FormID>(id & 0x00FFFFFFu), plugin);
            if (!form) {
                spdlog::warn("Requip: {} = '{}' did not resolve. Wrong plugin name, wrong id, "
                             "or the wrong record type for this slot.", a_key, a_spec);
            }
            return form;
        }

        template <class T>
        [[nodiscard]] std::vector<T*> LookupList(RE::TESDataHandler* a_dh,
                                                 const std::string& a_spec, const char* a_key) {
            std::vector<T*> out;
            std::size_t     at = 0;
            while (at <= a_spec.size()) {
                const auto comma = a_spec.find(',', at);
                auto       piece = a_spec.substr(
                    at, comma == std::string::npos ? std::string::npos : comma - at);

                const auto first = piece.find_first_not_of(" \t");
                const auto last  = piece.find_last_not_of(" \t");
                if (first != std::string::npos) {
                    piece = piece.substr(first, last - first + 1);
                    if (auto* const form = LookupSpec<T>(a_dh, piece, a_key)) {
                        out.push_back(form);
                    }
                }
                if (comma == std::string::npos) {
                    break;
                }
                at = comma + 1;
            }
            return out;
        }

        void PlayAura(RE::Actor* a_actor, std::uint32_t a_slotMask) {
            if (!a_actor) {
                return;
            }
            const auto dur = static_cast<float>(RequipFlourish::kBurnSeconds +
                                                RequipFlourish::kCondenseSeconds);
            const auto& settings = Settings::GetSingleton();
            if (settings.requipSoundOn) {
                PlayCue(a_actor, settings.requipSoundId);
            }
            if (settings.requipAura) {
                if (g_shader) {
                    OS::HitFx::InstantiateHitShader(a_actor, g_shader, dur);
                }
                for (auto* const art : g_art) {
                    OS::HitFx::InstantiateHitArt(a_actor, art, dur, nullptr, false, false);
                }
            }

            if (!settings.requipAura || g_slotArt.empty()) {
                return;
            }
            const auto nodes = OutfitDye::RequipSlotNodes(a_actor, a_slotMask);
            for (auto* const node : nodes) {
                for (auto* const art : g_slotArt) {
                    OS::HitFx::InstantiateHitArt(a_actor, art, dur, nullptr, false, false, node);
                }
            }
            spdlog::debug("Requip: aura on {} actor art, {} garment node(s) x {} art.",
                          g_art.size(), nodes.size(), g_slotArt.size());
        }

        [[nodiscard]] double ElapsedLocked() {
            const double raw =
                std::chrono::duration<double>(Clock::now() - g_phaseStart).count();
            return raw * static_cast<double>(Settings::GetSingleton().requipSpeed);
        }

        void EnterLocked(Phase a_phase) {
            g_phase      = a_phase;
            g_phaseStart = Clock::now();
            g_waitFrames = 0;
        }

        void TeardownLocked(Teardown a_why) {
            OutfitDye::EndRequip();
            g_phase       = Phase::kIdle;
            g_armedShapes = 0;
            g_actorId     = 0;
            g_slotMask    = 0;
            g_commit      = nullptr;
            g_waitFrames  = 0;
            spdlog::debug("Requip: ended, reason {}.", static_cast<int>(a_why));
        }

        void ParsePeakColour() {
            const auto& s = Settings::GetSingleton().requipColour;
            int         r = 150, g = 90, b = 220;
            if (std::sscanf(s.c_str(), "%d,%d,%d", &r, &g, &b) != 3) {
                r = 150;
                g = 90;
                b = 220;
            }
            const auto chan = [](int v) {
                const int c = v < 0 ? 0 : (v > 255 ? 255 : v);
                return static_cast<float>(c) / 255.0f;
            };
            g_peak = RE::NiColor{ chan(r), chan(g), chan(b) };
        }
    }  // namespace

    void Begin(RE::Actor* a_actor, std::uint32_t a_slotMask, std::function<void()> a_commit) {
        if (!a_commit) {
            return;  // nothing to do and nothing to fall back to
        }
        if (!Settings::GetSingleton().requipFlourish || !a_actor || a_slotMask == 0) {
            a_commit();  // the swap still has to happen
            return;
        }

        {
            std::scoped_lock l(g_lock);
            if (g_phase != Phase::kIdle) {
                TeardownLocked(Teardown::kSuperseded);
            }
        }

        const std::uint32_t paintMask =
            Settings::GetSingleton().requipFlashAll ? ~0u : a_slotMask;

        PlayAura(a_actor, paintMask);
        ParsePeakColour();

        const std::size_t armed = OutfitDye::ArmRequip(a_actor, paintMask);

        bool commitNow = false;
        {
            std::scoped_lock l(g_lock);
            g_actorId     = a_actor->GetFormID();
            g_armedShapes = armed;
            g_slotMask    = paintMask;
            if (armed == 0) {
                g_commit = nullptr;
                EnterLocked(Phase::kWait);
                commitNow = true;
            } else {
                g_commit = std::move(a_commit);
                EnterLocked(Phase::kBurn);
            }
        }
        if (commitNow) {
            a_commit();
        }
    }

    void Tick() {
        if (!g_sessionLive.load(std::memory_order_acquire)) {
            return;
        }
        std::scoped_lock l(g_lock);
        if (g_phase == Phase::kIdle) {
            return;  // the common case, and it costs one compare
        }

        auto* const actor =
            g_actorId != 0 ? RE::TESForm::LookupByID<RE::Actor>(g_actorId) : nullptr;
        const bool alive = actor != nullptr && actor->Get3D(false) != nullptr;

        const double elapsed = ElapsedLocked();
        const auto   why     = RequipFlourish::Classify(
            g_phase, alive, g_sessionLive.load(std::memory_order_acquire),
            /*superseded*/ false, elapsed, g_waitFrames);
        if (RequipFlourish::EndsIt(why)) {
            auto owed = g_phase == Phase::kBurn ? std::move(g_commit) : std::function<void()>{};
            TeardownLocked(why);
            if (owed) {
                owed();
            }
            return;
        }

        switch (g_phase) {
            case Phase::kBurn: {
                OutfitDye::PulseRequip(RequipFlourish::BurnMix(elapsed), g_peak);
                if (RequipFlourish::NextPhase(g_phase, false, elapsed) == Phase::kWait) {
                    auto commit = std::move(g_commit);
                    g_commit    = nullptr;
                    EnterLocked(Phase::kWait);
                    if (commit) {
                        commit();
                    }
                }
                break;
            }
            case Phase::kWait: {
                ++g_waitFrames;
                const bool ready = OutfitDye::RequipLiveShapes() == 0;
                if (RequipFlourish::NextPhase(g_phase, ready, elapsed) == Phase::kCondense) {
                    OutfitDye::EndRequip();
                    g_armedShapes = OutfitDye::ArmRequip(actor, g_slotMask, /*logEmpty*/ false);
                    if (g_armedShapes == 0) {
                        break;
                    }
                    EnterLocked(Phase::kCondense);
                }
                break;
            }
            case Phase::kCondense:
                OutfitDye::PulseRequip(RequipFlourish::CondenseMix(elapsed), g_peak);
                break;
            case Phase::kIdle:
                break;
        }
    }

    void ResolveForms() {
        auto* const dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            return;
        }

        const auto& settings = Settings::GetSingleton();
        g_art     = LookupList<RE::BGSArtObject>(dh, settings.requipArtForm, "sRequipArtForm");
        g_slotArt = LookupList<RE::BGSArtObject>(dh, settings.requipSlotArtForm,
                                                 "sRequipSlotArtForm");
        g_shader =
            LookupSpec<RE::TESEffectShader>(dh, settings.requipShaderForm, "sRequipShaderForm");
        const bool artFromIni    = !g_art.empty();
        const bool shaderFromIni = g_shader != nullptr;

        if ((g_art.empty() || !g_shader) && dh->LookupModByName(kEsp)) {
            if (g_art.empty()) {
                if (auto* const own = dh->LookupForm<RE::BGSArtObject>(kArtID, kEsp)) {
                    g_art.push_back(own);
                }
            }
            if (!g_shader) {
                g_shader = dh->LookupForm<RE::TESEffectShader>(kShaderID, kEsp);
            }
        }

        if (g_art.empty() || !g_shader) {
            spdlog::warn(
                "Requip: art {}, shader {}, so the aura doesn't play. Author ARTO {:#x} and EFSH {:#x} in {}, or set "
                "sRequipArtForm/sRequipShaderForm",
                         g_art.empty() ? "MISSING" : "ok", g_shader ? "ok" : "MISSING", kArtID,
                         kShaderID, kEsp);
        } else {
            spdlog::debug("Requip: aura resolved, {} art from {}, {} per-garment art, shader "
                         "from {}.",
                         g_art.size(),
                         artFromIni ? settings.requipArtForm : std::string{ kEsp },
                         g_slotArt.size(),
                         shaderFromIni ? settings.requipShaderForm : std::string{ kEsp });
        }
    }

    void Start() { g_sessionLive.store(true, std::memory_order_release); }

    void Stop() {
        g_sessionLive.store(false, std::memory_order_release);
        std::scoped_lock l(g_lock);
        if (g_phase != Phase::kIdle) {
            auto owed = g_phase == Phase::kBurn ? std::move(g_commit) : std::function<void()>{};
            TeardownLocked(Teardown::kSessionEnded);
            if (owed) {
                owed();
            }
        }
    }
}  // namespace OS::Requip
