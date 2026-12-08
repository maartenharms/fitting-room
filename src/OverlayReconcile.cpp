#include "OverlayReconcile.h"
#include <cctype>
#include <algorithm>

#include "MakeupBaseline.h"   // the tint list we hold ourselves, for the same load
#include "OutfitSession.h"  // ReconcilePlayerOverlays: the two passes in one drain
#include "OverlayBaseline.h"  // the art we hold ourselves, put back into an empty store
#include "OverlayApi.h"     // Layers, Read: what RaceMenu holds for the body layers
#include "OverlayPlan.h"    // Occupied, Location

#include <atomic>
#include <chrono>
#include <cstring>
#include <string>

namespace OS::OverlayReconcile {
    namespace {
        [[nodiscard]] double NowSeconds() {
            using clock = std::chrono::steady_clock;
            return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
        }

        // Armed state, written from skee's callback thread and from the load path, read on the game thread
        std::atomic<bool>   g_armed{ false };
        std::atomic<double> g_dueAt{ 0.0 };
        std::atomic<int>    g_attemptsThisLoad{ 0 };
        std::atomic<bool>   g_applyRanThisLoad{ false };
        // One extra attempt, granted by an overlay edit once the budget is
        // spent and consumed by the next attempt that runs.
        std::atomic<bool>   g_editRearm{ false };
        std::atomic<std::uint32_t> g_storeGeneration{ 0 };
        constexpr int    kMaxAttemptsPerLoad = 2;
        constexpr double kFaceDelaySeconds   = 0.15;
        constexpr double kLoadDelaySeconds   = 2.0;

        void Arm(double a_delay) {
            const double due = NowSeconds() + a_delay;
            // The earlier of two arms wins; a later fire cannot push a pending
            // check further out.
            double cur = g_dueAt.load(std::memory_order_relaxed);
            if (!g_armed.load(std::memory_order_relaxed) || due < cur) {
                g_dueAt.store(due, std::memory_order_relaxed);
            }
            g_armed.store(true, std::memory_order_release);
        }

        [[nodiscard]] int OccupiedLayers(RE::Actor* a_player, OverlayPlan::Location a_loc) {
            int n = 0;
            for (const auto& layer : OverlayApi::Layers()) {
                if (layer.location != a_loc) {
                    continue;
                }
                if (OverlayPlan::Occupied(OverlayApi::Read(a_player, layer.node))) {
                    ++n;
                }
            }
            return n;
        }

        [[nodiscard]] bool IsResetDiffuse(const char* a_path) {
            std::string lower{ a_path };
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return lower.find("overlays\\default.dds") != std::string::npos ||
                   lower.find("overlays/default.dds") != std::string::npos;
        }

        [[nodiscard]] int CountPaintedClonesUnder(RE::NiAVObject* a_root,
                                                  const char*     a_prefix) {
            if (!a_root) {
                return -1;
            }
            const auto prefixLen = std::strlen(a_prefix);
            int        n         = 0;
            RE::BSVisit::TraverseScenegraphGeometries(
                a_root, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    const char* name = a_geom->name.c_str();
                    if (!name || std::strncmp(name, a_prefix, prefixLen) != 0 ||
                        !std::strstr(name, "Ovl")) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    if (auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                            a_geom->GetGeometryRuntimeData()
                                .shaderProperty
                                .get())) {
                        if (auto* const mat = static_cast<RE::BSLightingShaderMaterialBase*>(
                                prop->material)) {
                            if (const auto ts = mat->textureSet) {
                                const char* d = ts->GetTexturePath(
                                    RE::BSTextureSet::Texture::kDiffuse);
                                if (d && *d && !IsResetDiffuse(d)) {
                                    ++n;
                                }
                            }
                        }
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            return n;
        }

        // Clones under one root whose name starts with a_prefix and carries
        // "Ovl" (which also matches the spell "[SOvl" nodes; both are skee's).
        [[nodiscard]] int CountClonesUnder(RE::NiAVObject* a_root, const char* a_prefix) {
            if (!a_root) {
                return -1;
            }
            const auto prefixLen = std::strlen(a_prefix);
            int        n         = 0;
            RE::BSVisit::TraverseScenegraphGeometries(
                a_root, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    const char* name = a_geom->name.c_str();
                    if (name && std::strncmp(name, a_prefix, prefixLen) == 0 &&
                        std::strstr(name, "Ovl")) {
                        ++n;
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            return n;
        }

        int RebindDivergedClones(RE::NiAVObject* a_root, const char* a_who) {
            if (!a_root) {
                return 0;
            }
            int fixed = 0;
            RE::BSVisit::TraverseScenegraphGeometries(
                a_root, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    const char* name = a_geom->name.c_str();
                    if (!name || !std::strstr(name, "Ovl") ||
                        (std::strncmp(name, "Body [", 6) != 0 &&
                         std::strncmp(name, "Hands [", 7) != 0 &&
                         std::strncmp(name, "Feet [", 6) != 0 &&
                         std::strncmp(name, "Face [", 6) != 0)) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                        a_geom->GetGeometryRuntimeData()
                            .shaderProperty
                            .get());
                    if (!prop) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const mat =
                        static_cast<RE::BSLightingShaderMaterialBase*>(prop->material);
                    if (!mat || !mat->textureSet) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const char* setPath =
                        mat->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse);
                    const char* boundName = nullptr;
                    if (auto* const bound = mat->diffuseTexture.get()) {
                        boundName = bound->name.c_str();
                    }
                    // The rule lives in OverlayPlan::CloneNeedsRebind.
                    if (!OverlayPlan::CloneNeedsRebind(setPath ? setPath : "",
                                                       boundName ? boundName : "")) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    mat->OnLoadTextureSet(0, mat->textureSet.get());
                    ++fixed;
                    spdlog::info(
                        "OverlayReconcile: {} '{}' drew bound '{}' while the set "
                        "says '{}'; rebound to the set.",
                        a_who, name, boundName ? boundName : "",
                        setPath ? setPath : "");
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            return fixed;
        }
    }  // namespace

    int CountPlayerBodyClones() {
        auto* const player = RE::PlayerCharacter::GetSingleton();
        return CountClonesUnder(player ? player->Get3D(false) : nullptr, "Body [");
    }

    int CountPlayerFirstPersonClones() {
        auto* const player = RE::PlayerCharacter::GetSingleton();
        auto* const root   = player ? player->Get3D(true) : nullptr;
        if (!root) {
            return -1;
        }
        return CountClonesUnder(root, "Body [") + CountClonesUnder(root, "Hands [");
    }

    void LogOverlayCensus(RE::Actor* a_actor) {
        if (!a_actor) {
            return;
        }
        for (const bool firstPerson : { false, true }) {
            auto* const root = a_actor->Get3D(firstPerson);
            const char* who  = firstPerson ? "1p" : "3p";
            if (!root) {
                spdlog::debug("OverlayCensus: {} root absent on '{}'.", who,
                              a_actor->GetName());
                continue;
            }
            const int body  = CountClonesUnder(root, "Body [");
            const int hands = CountClonesUnder(root, "Hands [");
            const int feet  = CountClonesUnder(root, "Feet [");
            const int face  = CountClonesUnder(root, "Face [");
            spdlog::debug("OverlayCensus: {} on '{}': body {}, hands {}, feet {}, face {}.",
                          who, a_actor->GetName(), body, hands, feet, face);
            int shown = 0;
            RE::BSVisit::TraverseScenegraphGeometries(
                root, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (shown >= 10) {
                        return RE::BSVisit::BSVisitControl::kStop;
                    }
                    const char* name = a_geom->name.c_str();
                    if (!name || !std::strstr(name, "Ovl") ||
                        (std::strncmp(name, "Body [", 6) != 0 &&
                         std::strncmp(name, "Hands [", 7) != 0 &&
                         std::strncmp(name, "Feet [", 6) != 0 &&
                         std::strncmp(name, "Face [", 6) != 0)) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    if (auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                            a_geom->GetGeometryRuntimeData()
                                .shaderProperty
                                .get())) {
                        if (auto* const mat = static_cast<RE::BSLightingShaderMaterialBase*>(
                                prop->material)) {
                            const char* setPath = nullptr;
                            if (const auto ts = mat->textureSet) {
                                setPath = ts->GetTexturePath(
                                    RE::BSTextureSet::Texture::kDiffuse);
                            }
                            const char* boundName = nullptr;
                            if (auto* const bound = mat->diffuseTexture.get()) {
                                boundName = bound->name.c_str();
                            }
                            const bool setArt = setPath && *setPath &&
                                                !IsResetDiffuse(setPath);
                            const bool boundArt = boundName && *boundName &&
                                                  !IsResetDiffuse(boundName);
                            if (setArt || boundArt) {
                                ++shown;
                                spdlog::debug(
                                    "OverlayCensus:   {} '{}' set='{}' bound='{}'{}",
                                    who, name, setPath ? setPath : "",
                                    boundName ? boundName : "",
                                    setArt != boundArt ? " (HALVES DISAGREE)" : "");
                            }
                        }
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            if (shown == 0) {
                spdlog::debug("OverlayCensus:   {} every clone wears the default, "
                              "path and bound both.",
                              who);
            }
        }
    }

    void OnLoad() {
        g_attemptsThisLoad.store(0, std::memory_order_relaxed);
        g_armed.store(false, std::memory_order_relaxed);
        g_applyRanThisLoad.store(false, std::memory_order_relaxed);
        // The first check after this load pushes the record even on store
        // agreement; the rebuilt 3D is the half the store cannot vouch for.
        OverlayBaseline::NoteLoadBoundary();
        MakeupBaseline::NoteLoadBoundary();
        g_storeGeneration.fetch_add(1, std::memory_order_release);
    }

    void ArmAfterLoadRefresh() { Arm(kLoadDelaySeconds); }

    void NoteFaceInstall() {
        g_storeGeneration.fetch_add(1, std::memory_order_release);
        Arm(kFaceDelaySeconds);
    }

    void NoteOverlayEdit() {
        if (g_attemptsThisLoad.load(std::memory_order_relaxed) >= kMaxAttemptsPerLoad &&
            !g_editRearm.exchange(true, std::memory_order_acq_rel)) {
            spdlog::info(
                "OverlayReconcile: an overlay edit re-armed one repair after this load's budget of {}; the check runs "
                "in {:.1f} s",
                         kMaxAttemptsPerLoad, kLoadDelaySeconds);
        }
        Arm(kLoadDelaySeconds);
    }

    void NoteProfileApply() {
        g_storeGeneration.fetch_add(1, std::memory_order_release);
        g_applyRanThisLoad.store(true, std::memory_order_release);
    }

    std::uint32_t StoreGeneration() {
        return g_storeGeneration.load(std::memory_order_acquire);
    }

    void Tick() {
        const double now = NowSeconds();
        if (!g_armed.load(std::memory_order_acquire) ||
            now < g_dueAt.load(std::memory_order_relaxed)) {
            return;
        }
        g_armed.store(false, std::memory_order_relaxed);

        if (g_attemptsThisLoad.load(std::memory_order_relaxed) >= kMaxAttemptsPerLoad &&
            !g_editRearm.load(std::memory_order_acquire)) {
            return;
        }
        auto* const player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Get3D(false) || !OverlayApi::Available()) {
            Arm(kLoadDelaySeconds);
            return;
        }
        if (auto* const ui = RE::UI::GetSingleton();
            ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            Arm(kLoadDelaySeconds);
            return;
        }
        if (const int diverged =
                RebindDivergedClones(player->Get3D(false), "3p") +
                RebindDivergedClones(player->Get3D(true), "1p");
            diverged > 0) {
            spdlog::info(
                "OverlayReconcile: {} clone(s) drew a texture their set does "
                "not name any more; all rebound to their sets.",
                diverged);
        }
        OverlayBaseline::ReassertRecord(player);
        MakeupBaseline::ReassertRecord(player);

        // Third person: body clones against body layers.
        const int  clones       = CountPlayerBodyClones();
        const int  occupiedBody = OccupiedLayers(player, OverlayPlan::Location::kBody);
        const bool thirdBroken  = clones == 0 && occupiedBody > 0;

        if (const int painted = CountPaintedClonesUnder(player->Get3D(false), "Body [");
            occupiedBody == 0 && painted > 0) {
            if (g_applyRanThisLoad.load(std::memory_order_acquire)) {
                spdlog::debug(
                    "OverlayReconcile: the store is empty and the body wears {} painted clone(s), but an apply ran "
                    "this load, so the blank pass is skipped",
                    painted);
                return;
            }
            // Name what is about to be blanked; a count alone cannot say whose
            // art died.
            int shown = 0;
            RE::BSVisit::TraverseScenegraphGeometries(
                player->Get3D(false),
                [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (shown >= 8) {
                        return RE::BSVisit::BSVisitControl::kStop;
                    }
                    const char* name = a_geom->name.c_str();
                    if (!name || std::strncmp(name, "Body [", 6) != 0 ||
                        !std::strstr(name, "Ovl")) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    if (auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                            a_geom->GetGeometryRuntimeData()
                                .shaderProperty
                                .get())) {
                        if (auto* const mat = static_cast<RE::BSLightingShaderMaterialBase*>(
                                prop->material)) {
                            if (const auto ts = mat->textureSet) {
                                const char* d = ts->GetTexturePath(
                                    RE::BSTextureSet::Texture::kDiffuse);
                                if (d && *d && !IsResetDiffuse(d)) {
                                    ++shown;
                                    spdlog::info(
                                        "OverlayReconcile:   blanking '{}' "
                                        "diffuse='{}'",
                                        name, d);
                                }
                            }
                        }
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            int cleared = 0;
            for (const auto& layer : OverlayApi::Layers()) {
                const auto st = OverlayApi::Read(player, layer.node);
                if (st.hasTexture || st.hasTint || st.hasAlpha) {
                    continue;  // the store owns this one
                }
                OverlayApi::Clear(player, layer.node);
                ++cleared;
            }
            spdlog::info(
                "OverlayReconcile: the store is empty and the body still wore art, so {} orphaned clone layer(s) were "
                "blanked",
                cleared);
            return;
        }
        if (!thirdBroken) {
            return;  // healthy, or unreadable; either way not this
        }
        const int attempt = g_attemptsThisLoad.fetch_add(1, std::memory_order_relaxed) + 1;
        g_editRearm.store(false, std::memory_order_release);  // an attempt that runs spends the grant
        spdlog::info("OverlayReconcile: {} layer(s) with art and no clone on the 3p root; "
                     "running the two-pass rebuild (attempt {} this load).",
                     occupiedBody, attempt);
        OutfitSession::ReconcilePlayerOverlays();  // reports its own result when it runs
    }
}  // namespace OS::OverlayReconcile
