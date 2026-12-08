#include "PCH.h"

#include "ProfileApply.h"

#include <algorithm>  // ranges::any_of, the slots a look does not name
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "BipedPost.h"
#include "CharacterSex.h"  // the sex a look states; the engine will not keep it
#include "BodyPresetStore.h"
#include "BodyWeight.h"
#include "DefaultBody.h"  // the look's body becomes the character's fallback
#include "LookFaceTint.h"  // the export a preset face bakes its detail into
#include "DefaultLook.h"  // and the look's hair colour becomes its default too
#include "HairColor.h"
#include "HeadPart.h"
#include "MakeupApi.h"
#include "RaceTint.h"   // Slots: the race's own tint count, the makeup step's gate
#include "NodeTransformApi.h"
#include "ObodyApi.h"
#include "EditorWindow.h"  // the apply closes the editor, or re-stages it
#include "SculptWitness.h"
#include "Settings.h"
#include "OutfitSession.h"
#include "CbpcRefresh.h"
#include "VmCall.h"  // a static call that refuses instead of dereferencing null
#include "Overlay1P.h"
#include "OverlayApi.h"
#include "OverlayBaseline.h"  // the record a replacing look leaves behind with the pins
#include "MakeupBaseline.h"   // and the tint-list record is dropped for the same reason
#include "OverlayPlan.h"
#include "OverlayReconcile.h"
#include "RaceMenuMorphApi.h"
#include "ShapeOverlay.h"
#include "SkinApi.h"
#include "StyleRef.h"

namespace OS::ProfileApply {
    namespace {
        std::atomic<long long> g_inFlightUntilMs{ 0 };

        [[nodiscard]] long long SteadyNowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now().time_since_epoch())
                .count();
        }

        void SetInFlight(bool a_on) {
            g_inFlightUntilMs.store(a_on ? SteadyNowMs() + 30'000 : 0);
        }

        std::atomic<bool> g_faceAppliedThisSession{ false };

        // Whether the apply in flight switched the player's race or sex, read once by RunSteps so the sibling steps
        // write into a tint list this race owns
        std::atomic<bool> g_switchedThisApply{ false };

        [[nodiscard]] bool RequiresSatisfied(const ProfileCodec::Profile& a_profile) {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) return false;
            for (const auto& plugin : a_profile.requires_) {
                if (!handler->LookupModByName(plugin)) {
                    spdlog::warn(
                        "ProfileApply: '{}' refused, required plugin '{}' is "
                        "not in the load order.",
                        a_profile.name, plugin);
                    return false;
                }
            }
            return true;
        }

        // ---- the character decision, made once and threaded ---------------

        struct SwitchDecision {
            RE::TESRace* targetRace{ nullptr };  // null: keep the current race
            bool         flipFemale{ false };    // the sex flag must change
            bool         female{ false };        // what it changes to
            bool         differs{ false };       // any of race or sex differ
        };

        void StepCharacter(RE::Actor* a_player, const SwitchDecision& a_d,
                           bool a_faceCarriesRace) {
            if (!a_d.differs) {
                spdlog::info("ProfileApply: step 'character' (already this "
                             "race and sex).");
                return;
            }
            HeadPart::Clear();
            HairColor::Clear();
            if (a_d.flipFemale) {
                OS::CharacterSex::NoteBaselineBeforeWrite(a_player);
                if (auto* const base = a_player->GetActorBase()) {
                    using Flag = RE::ACTOR_BASE_DATA::Flag;
                    if (a_d.female) {
                        base->actorData.actorBaseFlags.set(Flag::kFemale);
                    } else {
                        base->actorData.actorBaseFlags.reset(Flag::kFemale);
                    }
                }
            }
            CharacterSex::Hold(a_d.female);
            // The chargen race is the reverter, and this is the whole mechanism
            if (a_player == RE::PlayerCharacter::GetSingleton()) {
                auto* const pc = RE::PlayerCharacter::GetSingleton();
                auto* const target =
                    a_d.targetRace ? a_d.targetRace : a_player->GetRace();
                auto& raceData = pc->GetRaceData();
                if (target && raceData.charGenRace != target) {
                    spdlog::info(
                        "ProfileApply: step 'character' commits charGenRace "
                        "{:08X} -> {:08X} (the overlay-head trigger).",
                        raceData.charGenRace ? raceData.charGenRace->GetFormID()
                                             : 0u,
                        target->GetFormID());
                    raceData.charGenRace = target;
                }
            }
            if (a_faceCarriesRace) {
                spdlog::info(
                    "ProfileApply: step 'character' ({}the race switch rides "
                    "the face step's LoadCharacterEx).",
                    a_d.flipFemale
                        ? (a_d.female ? "sex flag set to female; "
                                      : "sex flag set to male; ")
                        : "");
                return;
            }
            auto* const race =
                a_d.targetRace ? a_d.targetRace : a_player->GetRace();
            a_player->SwitchRace(race,
                                 a_player == RE::PlayerCharacter::GetSingleton());
            spdlog::info(
                "ProfileApply: step 'character' ({}SwitchRace to '{}').",
                a_d.flipFemale ? (a_d.female ? "sex flag set to female; "
                                             : "sex flag set to male; ")
                               : "",
                race ? race->GetFormEditorID() : "?");
        }

        // ---- the head reconcile for a switched apply ----------------------

        // What finishes a race or sex switch
        std::atomic<bool> g_baseWatchRunning{ false };

        struct HeadWatchState {
            std::atomic<bool> sampleInFlight{ false };
            std::size_t       lastHash{ 0 };
        };

        void SampleFaceNode(const std::shared_ptr<HeadWatchState>& a_state,
                            long long a_ms) {
            auto* const pc = RE::PlayerCharacter::GetSingleton();
            auto* const node = pc ? pc->GetFaceNodeSkinned() : nullptr;
            if (!node) {
                if (a_state->lastHash != 1) {
                    a_state->lastHash = 1;
                    spdlog::info("ProfileApply: head-watch t+{} ms: NO face node.",
                                 a_ms);
                }
                return;
            }
            std::string names;
            std::size_t hash  = 0;
            int         count = 0;
            for (const auto& child : node->GetChildren()) {
                auto* const obj = child.get();
                if (!obj) {
                    continue;
                }
                const char* const name   = obj->name.c_str();
                const bool        hidden = obj->GetAppCulled();
                const float       scale  = obj->local.scale;
                names += name ? name : "<null>";
                if (hidden) {
                    names += "[HIDDEN]";
                }
                if (scale < 0.999f || scale > 1.001f) {
                    names += fmt::format("[s={:.2f}]", scale);
                }
                names += ", ";
                hash = hash * 1315423911u + std::hash<std::string_view>{}(
                                                name ? name : "");
                hash = hash * 31 + (hidden ? 7u : 1u);
                hash = hash * 31 + static_cast<std::size_t>(scale * 100.0f);
                ++count;
            }
            hash = hash * 31 + reinterpret_cast<std::uintptr_t>(node);
            if (hash != a_state->lastHash) {
                a_state->lastHash = hash;
                spdlog::info(
                    "ProfileApply: head-watch t+{} ms: node {} children({}): {}.",
                    a_ms, static_cast<const void*>(node), count, names);
            }
        }

        void ProbeHeadSkins() {
            auto* const pc   = RE::PlayerCharacter::GetSingleton();
            auto* const node = pc ? pc->GetFaceNodeSkinned() : nullptr;
            if (!node) {
                spdlog::debug("WigProbe: no face node.");
                return;
            }
            for (const auto& child : node->GetChildren()) {
                auto* const obj = child.get();
                if (!obj) {
                    continue;
                }
                const char* const nm = obj->name.empty() ? "(unnamed)" : obj->name.c_str();
                auto* const geom = obj->AsGeometry();
                if (!geom) {
                    spdlog::debug("WigProbe: '{}' is not BSGeometry (rtti {}), worldBound r={:.1f}.",
                                 nm, obj->GetRTTI() ? obj->GetRTTI()->name : "?",
                                 obj->worldBound.radius);
                    continue;
                }
                auto* const skin = geom->GetGeometryRuntimeData().skinInstance.get();
                if (!skin) {
                    spdlog::debug("WigProbe: '{}' NO skin instance, worldBound r={:.1f}.",
                                 nm, geom->worldBound.radius);
                    continue;
                }
                auto* const        sd = skin->skinData.get();
                const std::uint32_t nb = sd ? sd->bones : 0u;
                const auto boneTxt = [](RE::NiAVObject* a_bone) {
                    if (!a_bone) {
                        return std::string{ "<null>" };
                    }
                    const auto& p = a_bone->world.translate;
                    return fmt::format("'{}'@({:.0f},{:.0f},{:.0f})",
                                       a_bone->name.c_str(), p.x, p.y, p.z);
                };
                std::string bonesTxt = "none";
                if (skin->bones && nb > 0) {
                    bonesTxt = boneTxt(skin->bones[0]);
                    if (nb > 1) {
                        bonesTxt += " .. " + boneTxt(skin->bones[nb - 1]);
                    }
                }
                std::string parts = "plain-skin";
                if (auto* const dis = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin)) {
                    const auto& rd = dis->GetRuntimeData();
                    parts.clear();
                    for (std::int32_t i = 0; i < rd.numPartitions; ++i) {
                        parts += fmt::format("{}{}{}", i ? " " : "",
                                             rd.partitions[i].slot,
                                             rd.partitions[i].visible ? "+" : "-");
                    }
                    if (parts.empty()) {
                        parts = "0-partitions";
                    }
                }
                spdlog::debug(
                    "WigProbe: '{}' skin={} bones={} rootParent={} [{}] parts[{}] "
                    "worldBound r={:.1f} c=({:.0f},{:.0f},{:.0f}).",
                    nm, static_cast<const void*>(skin), nb,
                    static_cast<const void*>(skin->rootParent), bonesTxt, parts,
                    geom->worldBound.radius, geom->worldBound.center.x,
                    geom->worldBound.center.y, geom->worldBound.center.z);
            }
        }

        std::atomic<bool> g_makeupProbeRunning{ false };

        void DumpMakeupLive(const char* a_where);

        void ArmMakeupProbe() {
            if (g_makeupProbeRunning.exchange(true, std::memory_order_acq_rel)) {
                return;
            }
            std::thread([] {
                struct Rung {
                    int         sleepMs;
                    const char* label;
                };
                static constexpr Rung kRungs[]{
                    { 250, "+0.25s" }, { 250, "+0.5s" }, { 500, "+1s" },
                    { 1000, "+2s" },   { 2000, "+4s" },  { 4000, "+8s" },
                };
                for (const auto& rung : kRungs) {
                    std::this_thread::sleep_for(
                        std::chrono::milliseconds(rung.sleepMs));
                    if (auto* const task = SKSE::GetTaskInterface()) {
                        task->AddTask(
                            [label = rung.label] { DumpMakeupLive(label); });
                    }
                }
                g_makeupProbeRunning.store(false, std::memory_order_release);
            }).detach();
        }

        void ArmBaseWatch() {
            if (g_baseWatchRunning.exchange(true, std::memory_order_acq_rel)) {
                return;
            }
            std::thread([] {
                const auto t0 = std::chrono::steady_clock::now();
                bool          morphCensusQueued = false;
                bool          earlyProbeQueued  = false;
                auto          headState  = std::make_shared<HeadWatchState>();
                while (std::chrono::steady_clock::now() - t0 <
                       std::chrono::seconds(30)) {
                    if (!headState->sampleInFlight.exchange(
                            true, std::memory_order_acq_rel)) {
                        if (auto* task = SKSE::GetTaskInterface()) {
                            const auto ms =
                                std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - t0)
                                    .count();
                            task->AddTask([headState, ms] {
                                SampleFaceNode(headState, ms);
                                headState->sampleInFlight.store(
                                    false, std::memory_order_release);
                            });
                        } else {
                            headState->sampleInFlight.store(
                                false, std::memory_order_release);
                        }
                    }
                    if (!earlyProbeQueued &&
                        std::chrono::steady_clock::now() - t0 >
                            std::chrono::seconds(4)) {
                        earlyProbeQueued = true;
                        if (auto* task = SKSE::GetTaskInterface()) {
                            task->AddTask([] {
                                if (auto* const pc =
                                        RE::PlayerCharacter::GetSingleton()) {
                                    BipedPost::RestoreHeadPartPartitions(
                                        pc, "settle+4s");
                                }
                                ProbeHeadSkins();
                            });
                        }
                    }
                    if (!morphCensusQueued &&
                        std::chrono::steady_clock::now() - t0 >
                            std::chrono::seconds(10)) {
                        morphCensusQueued = true;
                        if (auto* task = SKSE::GetTaskInterface()) {
                            task->AddTask([] {
                                if (auto* const pc =
                                        RE::PlayerCharacter::GetSingleton()) {
                                    BipedPost::RestoreHeadPartPartitions(
                                        pc, "settle+10s");
                                }
                                RaceMenuMorphApi::LogKeyCensus(
                                    RE::PlayerCharacter::GetSingleton(),
                                    "switch-settle-10s");
                                ProbeHeadSkins();
                            });
                        }
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                }
                spdlog::info("ProfileApply: settle watch ended (30 s).");
                g_baseWatchRunning.store(false, std::memory_order_release);
            }).detach();
        }

        void ReconcileSwitchedHead(RE::Actor* a_player,
                                   const std::vector<RE::BGSHeadPart*>& a_preSwitch) {
            auto* const npc  = a_player ? a_player->GetActorBase() : nullptr;
            auto* const node = a_player ? a_player->GetFaceNodeSkinned() : nullptr;
            if (!npc || !node) {
                spdlog::warn(
                    "ProfileApply: the switched head could not reconcile "
                    "({} is missing); the RaceMenu round-trip still repairs "
                    "it by hand.",
                    !npc ? "the actor base" : "the face node");
                return;
            }
            const auto swap = HeadPart::SwapSwitchedParts(a_player, a_preSwitch);
            auto* const mgr = RE::BSFaceGenManager::GetSingleton();
            int         baked = 0;
            for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
                if (auto* const part = npc->headParts[i]) {
                    mgr->PrepareHeadPartForShaders(node, part, npc);
                    ++baked;
                }
            }
            RE::NiUpdateData update{};
            node->Update(update);
            // The node pointer rides the line so the census (HeadBuildHook) can
            // say whether a later build painted this node or a replacement.
            spdlog::info(
                "ProfileApply: head reconciled for the switched character "
                "({} swapped, {} kept, {} removed, {} baked, node {}{}).",
                swap.swapped, swap.kept, swap.removed, baked,
                static_cast<const void*>(node),
                swap.available ? "" : "; the engine swap was unavailable, only the bake ran");
            ArmBaseWatch();
        }

        void RegenerateAppliedHead(RE::Actor* a_player) {
            auto* const npc  = a_player ? a_player->GetActorBase() : nullptr;
            auto* const node = a_player ? a_player->GetFaceNodeSkinned() : nullptr;
            if (!npc || !node) {
                spdlog::warn(
                    "ProfileApply: the applied head could not regenerate "
                    "({} is missing); the doubled morphs stand until the "
                    "next full build.",
                    !npc ? "the actor base" : "the face node");
                return;
            }
            auto* const mgr = RE::BSFaceGenManager::GetSingleton();
            int         baked = 0;
            for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
                if (auto* const part = npc->headParts[i]) {
                    mgr->PrepareHeadPartForShaders(node, part, npc);
                    ++baked;
                }
            }
            RE::NiUpdateData update{};
            node->Update(update);
            spdlog::info(
                "ProfileApply: head regenerated after the same-race face "
                "apply ({} baked, node {}).",
                baked, static_cast<const void*>(node));
            ArmBaseWatch();
        }

        // ---- one function per step, each logging its checklist line -------

        void StepOutfit(const ProfileCodec::Profile& a_profile,
                        const ProfilePlan::Participation& a_take) {
            const auto& outfit  = *a_profile.outfit;
            auto&       session = OutfitSession::GetSingleton();
            int         index   = -1;
            bool        updated = false;
            bool        noDyeTarget = false;
            session.WithLibrary([&](OutfitLibrary& a_lib) {
                if (!a_take.outfit) {
                    // Dyes only: recolour whatever is active, touch nothing
                    // else about it.
                    const int active = a_lib.ActiveIndex();
                    if (active < 0) {
                        noDyeTarget = true;
                        return;
                    }
                    auto* current = a_lib.At(static_cast<std::size_t>(active));
                    if (!current) {
                        noDyeTarget = true;
                        return;
                    }
                    current->CopyDyeStateFrom(outfit);
                    index   = active;
                    updated = true;
                    return;
                }
                const Outfit* current =
                    a_lib.ActiveIndex() >= 0
                        ? a_lib.At(static_cast<std::size_t>(a_lib.ActiveIndex()))
                        : nullptr;
                Outfit incoming = outfit;
                if (!a_take.dyes && current) {
                    incoming.CopyDyeStateFrom(*current);
                }
                if (current) {
                    // The body rides its own checkbox; the push must not drag
                    // the profile outfit's embedded body fields along.
                    incoming.obodyPreset        = current->obodyPreset;
                    incoming.customBodyPresetId = current->customBodyPresetId;
                }
                for (std::size_t i = 0; i < a_lib.Count(); ++i) {
                    if (auto* existing = a_lib.At(i);
                        existing && existing->name == incoming.name) {
                        *existing = incoming;
                        index     = static_cast<int>(i);
                        updated   = true;
                        break;
                    }
                }
                if (index < 0) {
                    index = a_lib.Create(incoming.name);
                    if (index >= 0) *a_lib.At(static_cast<std::size_t>(index)) = incoming;
                }
                if (index >= 0) a_lib.Activate(static_cast<std::size_t>(index));
            });
            if (noDyeTarget) {
                spdlog::info("ProfileApply: step 'outfit' (dyes only, and no "
                             "outfit is active to carry them; nothing "
                             "painted).");
                return;
            }
            if (index < 0) {
                spdlog::warn("ProfileApply: step 'outfit' dropped, the outfit "
                             "library is full.");
                return;
            }
            std::optional<Outfit> pushed;
            session.WithLibrary([&](OutfitLibrary& a_lib) {
                if (const auto* stored = a_lib.At(static_cast<std::size_t>(index))) {
                    pushed = *stored;
                }
            });
            if (!pushed) {
                return;
            }
            session.PushPlayerLookFor(&*pushed);
            spdlog::info("ProfileApply: step 'outfit' ('{}' {} at index {}, "
                         "gear {}, dyes {}, look pushed).",
                         pushed->name, updated ? "updated" : "imported", index,
                         a_take.outfit ? "applied" : "kept",
                         a_take.dyes ? "applied" : "kept");
        }

        // The census itself, on the game thread
        void DumpMakeupLive(const char* a_where) {
            if (!spdlog::should_log(spdlog::level::debug)) {
                return;
            }
            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }
            const auto layers = MakeupApi::Layers(player);
            const auto state  = MakeupApi::Read(player);
            std::string layout;
            for (std::size_t i = 0; i < layers.size(); ++i) {
                if (!layout.empty()) layout += ' ';
                layout += fmt::format("{}:{}", i, MakeupPlan::IdFor(layers[i].type));
            }
            const auto* const npc = player->GetActorBase();
            spdlog::debug(
                "ProfileApply: makeup live list [{}] ({} layer(s), {}; "
                "bodyTintColor ({},{},{})): {}",
                a_where, layers.size(), MakeupApi::ListOrigin(player),
                npc ? npc->bodyTintColor.red : 0, npc ? npc->bodyTintColor.green : 0,
                npc ? npc->bodyTintColor.blue : 0, layout);
            for (std::size_t i = 0; i < layers.size() && i < state.size(); ++i) {
                spdlog::debug(
                    "ProfileApply: makeup live [{}] {:2d} {:12s} alpha={:3d} "
                    "texture='{}'",
                    a_where, i, MakeupPlan::IdFor(layers[i].type),
                    OverlayPlan::AlphaByte(state[i].strength),
                    state[i].hasTexture ? state[i].texture : "(none)");
            }
        }

        void StepMakeup(RE::Actor* a_player, const ProfileCodec::Profile& a_profile,
                        bool a_faceCarried) {
            if (a_faceCarried) {
                const auto layers = MakeupApi::Layers(a_player);
                auto       live   = MakeupApi::Read(a_player);
                const auto raceSlots = RaceTint::Slots(a_player);
                const bool listIsThisRaces =
                    raceSlots.empty() || raceSlots.size() == layers.size();
                if (listIsThisRaces) {
                    DumpMakeupLive("at-facecarried-write");
                    static const std::vector<ProfileCodec::MakeupEntry> kNoMakeup;
                    const auto plan = MakeupPlan::PlanFaceCarried(
                        a_profile.makeup ? *a_profile.makeup : kNoMakeup,
                        layers, live);
                    if (!plan.indices.empty()) {
                        MakeupApi::Write(a_player, plan.indices, plan.target);
                    }
                    spdlog::info(
                        "ProfileApply: makeup replaced ({} written, {} stale cleared, {} skipped for missing slots, "
                        "{} skin tone entr{} left to the preset)",
                        plan.written, plan.cleared, plan.skipped, plan.kept,
                        plan.kept == 1 ? "y" : "ies");
                    ArmMakeupProbe();
                    return;
                }
                spdlog::warn(
                    "ProfileApply: makeup cleared only, as the live tint list is {} slot(s) and this race carries {}. "
                    "Live list: {}",
                    layers.size(), raceSlots.size(),
                    MakeupApi::ListOrigin(a_player));
                std::vector<std::size_t> cleared;
                for (std::size_t i = 0; i < layers.size() && i < live.size(); ++i) {
                    if (!MakeupPlan::AllowsClear(MakeupPlan::CategoryOf(layers[i].type))) {
                        continue;
                    }
                    if (MakeupPlan::IsSkinToneTexture(live[i].texture)) {
                        continue;
                    }
                    if (!live[i].hasTexture && live[i].strength <= 0.0f) {
                        continue;  // already empty, so nothing to say or write
                    }
                    live[i] = MakeupPlan::LayerState{};
                    cleared.push_back(i);
                }
                if (!cleared.empty()) {
                    MakeupApi::Write(a_player, cleared, live);
                    spdlog::info(
                        "ProfileApply: makeup cleared {} paint layer(s) left by the previous look; complexion slots "
                        "untouched",
                        cleared.size());
                }
                return;
            }
            const auto layers = MakeupApi::Layers(a_player);
            // Refuse the whole step when the live list is not this race's
            if (const auto raceSlots = RaceTint::Slots(a_player);
                !raceSlots.empty() && raceSlots.size() != layers.size()) {
                spdlog::warn(
                    "ProfileApply: makeup skipped, as the live tint list is {} slot(s) and this race carries {}. Live "
                    "list: {}",
                    layers.size(), raceSlots.size(), MakeupApi::ListOrigin(a_player));
                ArmMakeupProbe();
                return;
            }
            auto       target = MakeupApi::Read(a_player);
            std::vector<std::size_t> indices;
            std::size_t skipped = 0;
            DumpMakeupLive("at-write");
            std::vector<bool> claimed(target.size(), false);
            for (const auto& entry : *a_profile.makeup) {
                const std::size_t i = MakeupPlan::MatchSlot(entry.index, entry.type,
                                                            entry.state, layers,
                                                            target, claimed);
                if (i == MakeupPlan::kNoSlot) {
                    spdlog::info(
                        "ProfileApply: makeup entry skipped: captured index {} "
                        "type '{}' matched no live slot ({} layer(s); texture "
                        "'{}').",
                        entry.index, MakeupPlan::IdFor(entry.type), layers.size(),
                        entry.state.hasTexture ? entry.state.texture : "(none)");
                    ++skipped;
                    continue;
                }
                if (i != entry.index) {
                    spdlog::info(
                        "ProfileApply: makeup entry rehomed: captured index {} "
                        "type '{}' writes live slot {}.",
                        entry.index, MakeupPlan::IdFor(entry.type), i);
                }
                auto next = entry.state;
                if (!next.hasTexture) {
                    next.hasTexture = target[i].hasTexture;
                    next.texture    = target[i].texture;
                }
                claimed[i] = true;
                target[i]  = std::move(next);
                indices.push_back(i);
            }
            const std::size_t written = indices.size();
            std::size_t       cleared = 0;
            for (std::size_t i = 0; i < layers.size() && i < target.size(); ++i) {
                if (layers[i].type ==
                    static_cast<std::uint32_t>(MakeupPlan::Type::kSkinTone)) {
                    continue;
                }
                if (i < claimed.size() && claimed[i]) {
                    continue;
                }
                if (!target[i].hasTexture && target[i].strength <= 0.0f) {
                    continue;  // already empty, so nothing to say or write
                }
                target[i] = MakeupPlan::LayerState{};
                indices.push_back(i);
                ++cleared;
            }
            MakeupApi::Write(a_player, indices, target);
            spdlog::info("ProfileApply: step 'makeup' ({} layer(s) written, {} "
                         "stale cleared, {} skipped, one rebake).",
                         written, cleared, skipped);
            ArmMakeupProbe();
        }

        void StepWeight(RE::Actor* a_player, const ProfileCodec::Profile& a_profile) {
            BodyWeight::Set(a_player, *a_profile.weight);
            spdlog::info("ProfileApply: step 'weight' ({:.1f}).", *a_profile.weight);
        }

        void StepBody(RE::Actor*, const ProfileCodec::Profile& a_profile) {
            const auto& body = *a_profile.body;
            std::string customId;
            if (body.custom) {
                auto        preset = *body.custom;
                std::string error;
                if (BodyPresetStore::GetSingleton().Save(preset, error)) {
                    customId = preset.id;
                } else if (error.find("already uses that name") !=
                           std::string::npos) {
                    preset.name += " (look)";
                    std::string retryError;
                    if (BodyPresetStore::GetSingleton().Save(preset, retryError)) {
                        customId = preset.id;
                    } else {
                        spdlog::warn("ProfileApply: step 'body' embedded "
                                     "preset '{}' not stored: {}",
                                     preset.name, retryError);
                    }
                } else {
                    spdlog::warn("ProfileApply: step 'body' embedded preset "
                                 "'{}' not stored: {}", preset.name, error);
                }
            }
            bool wrote = false;
            OutfitSession::GetSingleton().WithLibrary([&](OutfitLibrary& a_lib) {
                const int active = a_lib.ActiveIndex();
                auto*     outfit = active >= 0
                                       ? a_lib.At(static_cast<std::size_t>(active))
                                       : nullptr;
                if (!outfit) {
                    return;
                }
                if (!customId.empty()) {
                    outfit->customBodyPresetId = customId;
                    outfit->obodyPreset.clear();
                } else {
                    outfit->obodyPreset        = body.obodyPreset;
                    outfit->customBodyPresetId.clear();
                }
                wrote = true;
            });
            if (!wrote) {
                spdlog::info("ProfileApply: step 'body' (no active outfit to "
                             "carry the body; nothing written).");
                return;
            }
            if (!customId.empty() || !body.obodyPreset.empty()) {
                auto* const player = RE::PlayerCharacter::GetSingleton();
                if (player) {
                    DefaultBody::Set(player, body.obodyPreset, customId);
                    spdlog::info(
                        "ProfileApply: step 'body' set the character default "
                        "({}), so outfits naming no body keep this look's.",
                        !customId.empty() ? "custom preset" : body.obodyPreset);
                }
            }
            spdlog::info("ProfileApply: step 'body' ({} written to the active "
                         "outfit; the settle refresh applies it).",
                         !customId.empty()
                             ? "embedded custom preset"
                             : (body.obodyPreset.empty() ? "no preset"
                                                         : "OBody preset"));
        }

        void StepShape(RE::Actor* a_player, const ProfileCodec::Profile& a_profile) {
            const auto& shape = *a_profile.shape;
            std::size_t morphs = 0;
            if (!shape.morphs.empty() && RaceMenuMorphApi::Available()) {
                std::vector<RaceMenuMorphApi::MorphValue> values;
                values.reserve(shape.morphs.size());
                for (const auto& [name, value] : shape.morphs) {
                    values.push_back({ name, value });
                }
                const auto result = RaceMenuMorphApi::ApplyShape(a_player, values);
                morphs            = result.valuesSet;
            }
            std::size_t bones = 0;
            if (!shape.scales.empty() && NodeTransformApi::Available()) {
                std::vector<ShapeOverlay::Adjustment> plan;
                for (const auto& [id, value] : shape.scales) {
                    for (std::size_t i = 0; i < ShapeOverlay::kSliderCount; ++i) {
                        if (id == ShapeOverlay::kSliders[i].id) {
                            auto part = ShapeOverlay::PlanFor(i, value);
                            plan.insert(plan.end(), part.begin(), part.end());
                            break;
                        }
                    }
                }
                const auto result = NodeTransformApi::Apply(a_player, plan);
                bones             = result.bonesWritten;
            }
            spdlog::info("ProfileApply: step 'shape' ({} morph value(s), {} "
                         "bone(s) scaled).", morphs, bones);
        }

        void StepSkin(RE::Actor* a_player, const ProfileCodec::Profile& a_profile) {
            SkinApi::Apply(a_player, a_profile.skin->pack);
            spdlog::info("ProfileApply: step 'skin' (pack '{}').",
                         a_profile.skin->pack);
        }

        void StepOverlays(RE::Actor* a_player, const ProfileCodec::Profile& a_profile) {
            if (!OverlayApi::Available()) {
                spdlog::warn("ProfileApply: step 'overlays' dropped, the "
                             "overlay interfaces are unavailable.");
                return;
            }
            if (!OverlayApi::HasOverlays(a_player)) {
                OverlayApi::Install(a_player);
            }
            const auto& layers  = OverlayApi::Layers();
            std::size_t written = 0;
            std::size_t skipped = 0;
            std::size_t cleared = 0;
            std::vector<const OverlayPlan::Layer*> named;
            for (const auto& info : OverlayPlan::kLocations) {
                const auto& entries =
                    a_profile.overlays->byLocation[OverlayPlan::Slot(info.location)];
                for (const auto& entry : entries) {
                    const OverlayPlan::Layer* slot = nullptr;
                    for (const auto& layer : layers) {
                        if (layer.location == info.location &&
                            layer.index == entry.index) {
                            slot = &layer;
                            break;
                        }
                    }
                    if (!slot) {
                        ++skipped;
                        continue;
                    }
                    OverlayApi::Write(a_player, slot->node, entry.state);
                    named.push_back(slot);
                    ++written;
                }
            }
            for (const auto& layer : layers) {
                const bool isNamed =
                    std::ranges::any_of(named, [&](const OverlayPlan::Layer* a_l) {
                        return a_l->node == layer.node;
                    });
                if (isNamed || !OverlayPlan::Occupied(OverlayApi::Read(a_player, layer.node))) {
                    continue;
                }
                OverlayApi::Clear(a_player, layer.node);
                ++cleared;
            }
            Overlay1P::PaintPlayer(a_player);
            OverlayReconcile::LogOverlayCensus(a_player);
            spdlog::info(
                "ProfileApply: overlays ({} layer(s) written, {} cleared as the look doesn't name them, {} skipped "
                "for missing slots)",
                         written, cleared, skipped);
            OverlayApi::StandDownNodePush(OverlayPlan::kNodePushQuietAfterApplyMs);
        }

        void RunStep(ProfilePlan::Step a_step, RE::Actor* a_player,
                     const ProfileCodec::Profile& a_profile,
                     const ProfilePlan::Participation& a_take) {
            switch (a_step) {
                case ProfilePlan::Step::kCharacter:
                    break;  // runs at the head of the apply task, never here
                case ProfilePlan::Step::kFace:
                    break;  // dispatched ahead of the drain, never here
                case ProfilePlan::Step::kOutfit:
                    StepOutfit(a_profile, a_take);
                    break;
                case ProfilePlan::Step::kMakeup:
                    StepMakeup(a_player, a_profile,
                               a_take.face && a_profile.face.has_value());
                    break;
                case ProfilePlan::Step::kWeight:
                    StepWeight(a_player, a_profile);
                    break;
                case ProfilePlan::Step::kBody:
                    StepBody(a_player, a_profile);
                    break;
                case ProfilePlan::Step::kShape:
                    StepShape(a_player, a_profile);
                    break;
                case ProfilePlan::Step::kSkin:
                    StepSkin(a_player, a_profile);
                    break;
                case ProfilePlan::Step::kOverlays:
                    StepOverlays(a_player, a_profile);
                    break;
            }
        }

        void RunSteps(std::vector<ProfilePlan::Step> a_steps,
                      ProfileCodec::Profile a_profile,
                      ProfilePlan::Participation a_take) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded()) {
                spdlog::warn("ProfileApply: the player unloaded mid-apply; the "
                             "remaining steps are dropped.");
                SetInFlight(false);
                return;
            }
            // The list is rebuilt to this race's slots before any step writes into it
            MakeupApi::RebuildListForRace(
                player, g_switchedThisApply.exchange(false, std::memory_order_acq_rel));
            for (const auto step : a_steps) {
                RunStep(step, player, a_profile, a_take);
            }
            const MakeupPlan::LayerState* capturedSkin = nullptr;
            if (a_profile.makeup) {
                for (const auto& entry : *a_profile.makeup) {
                    if (entry.type ==
                        static_cast<std::uint32_t>(MakeupPlan::Type::kSkinTone)) {
                        capturedSkin = &entry.state;
                        break;
                    }
                }
            }
            if (capturedSkin && (a_take.makeup || a_take.face)) {
                MakeupApi::PaintBodyFromTint(player, capturedSkin->tint,
                                             capturedSkin->strength);
            } else if (a_profile.face) {
                MakeupApi::SyncBodyToSkinTone(player);
            }
            OutfitSession::RequestRefresh();
            if (Settings::GetSingleton().stayInEditorAfterApply) {
                EditorWindow::RequestRestage();
            } else {
                EditorWindow::RequestClose();
            }
            SetInFlight(false);
            // The character step ran, so the race or sex may have changed under CBPC's per-actor bone list, which is
            // built once and never rebuilt by a sex flip (CBPC's own log shows it)
            if (a_take.character) {
                CbpcRefresh::QueueAfterSwitch();
            }
            spdlog::info("ProfileApply: settle refresh queued (the editor-open "
                         "pass).");
            if (a_take.face && a_profile.face.has_value()) {
                MakeupApi::StandDownFaceWatch(MakeupPlan::kFaceWatchQuietAfterApplyMs);
                if (MakeupApi::HoldsSkinTone()) {
                    MakeupApi::ReleaseSkinTone();
                    spdlog::info("ProfileApply: released the held skin tone, as this look brings its own face");
                }
            }
            if (Settings::GetSingleton().replaceOnLookApply) {
                const auto present = ProfilePlan::ParticipationFor(a_profile);
                std::size_t wiped  = 0;
                if (!present.overlays && OverlayApi::Available()) {
                    for (const auto& layer : OverlayApi::Layers()) {
                        if (OverlayPlan::Occupied(OverlayApi::Read(player, layer.node))) {
                            OverlayApi::Clear(player, layer.node);
                            ++wiped;
                        }
                    }
                }
                if (!present.shape) {
                    RaceMenuMorphApi::ClearShape(player);
                    if (NodeTransformApi::Available()) {
                        NodeTransformApi::ClearOwned(player);
                    }
                }
                if (!present.skin) {
                    SkinApi::Apply(player, std::string{});
                }
                spdlog::info(
                    "ProfileApply: replace-on-apply removed what this look doesn't carry ({} overlay layer(s){}{})",
                    wiped, present.shape ? "" : ", the shape",
                    present.skin ? "" : ", the skin pack");
            }
            spdlog::info("ProfileApply: '{}' complete.", a_profile.name);
        }

        class LoadAnswer : public RE::BSScript::IStackCallbackFunctor {
        public:
            LoadAnswer(std::vector<ProfilePlan::Step> a_steps,
                       ProfileCodec::Profile a_profile,
                       ProfilePlan::Participation a_take,
                       RE::TESRace* a_owedOnFailure,
                       std::vector<RE::BGSHeadPart*> a_preSwitchParts)
                : steps_(std::move(a_steps)), profile_(std::move(a_profile)),
                  take_(a_take), owedOnFailure_(a_owedOnFailure),
                  preSwitchParts_(std::move(a_preSwitchParts)) {}

            void operator()(RE::BSScript::Variable a_result) override {
                const bool ok = a_result.IsBool() && a_result.GetBool();
                spdlog::info("ProfileApply: step 'face' answered {}.",
                             ok ? "true" : "FALSE (jslot missing or refused; "
                                           "the siblings still apply)");
                if (ok) {
                    g_faceAppliedThisSession.store(true);
                }
                if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([steps = std::move(steps_),
                                    profile = std::move(profile_),
                                    take = take_, ok,
                                    owed = owedOnFailure_,
                                    preSwitch = std::move(preSwitchParts_)]() mutable {
                        if (!ok && owed) {
                            if (auto* player =
                                    RE::PlayerCharacter::GetSingleton()) {
                                spdlog::info(
                                    "ProfileApply: the face carried the race "
                                    "switch and failed; SwitchRace to '{}' "
                                    "runs by itself.",
                                    owed->GetFormEditorID());
                                player->SwitchRace(owed, true);
                            }
                        }
                        if (owed) {
                            if (auto* player =
                                    RE::PlayerCharacter::GetSingleton()) {
                                ReconcileSwitchedHead(player, preSwitch);
                            }
                        } else if (ok) {
                            if (auto* player =
                                    RE::PlayerCharacter::GetSingleton()) {
                                RegenerateAppliedHead(player);
                            }
                        }
                        if (ok) {
                            OutfitSession::GetSingleton()
                                .ReassertPlayerHairColor();
                        }
                        RunSteps(std::move(steps), std::move(profile), take);
                    });
                }
            }
            bool CanSave() const override { return false; }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            std::vector<ProfilePlan::Step> steps_;
            ProfileCodec::Profile          profile_;
            ProfilePlan::Participation     take_;
            RE::TESRace*                   owedOnFailure_;
            std::vector<RE::BGSHeadPart*>  preSwitchParts_;
        };

        void EvictPlayerHeadModelCache(RE::TESNPC* a_npc) {
            auto* const mgr = RE::BSFaceGenManager::GetSingleton();
            if (!a_npc || !mgr) {
                return;
            }
            std::uint32_t evicted = 0;
            {
                RE::BSWriteLockGuard lock{ mgr->modelMap.lock };
                const auto evict = [&](RE::BGSHeadPart* a_part) {
                    if (!a_part) {
                        return;
                    }
                    if (const auto& path = a_part->model; !path.empty()) {
                        evicted += static_cast<std::uint32_t>(
                            mgr->modelMap.map.erase(path));
                    }
                    for (auto* const extra : a_part->extraParts) {
                        if (extra && !extra->model.empty()) {
                            evicted += static_cast<std::uint32_t>(
                                mgr->modelMap.map.erase(extra->model));
                        }
                    }
                };
                for (std::int32_t i = 0; i < a_npc->numHeadParts; ++i) {
                    evict(a_npc->headParts[i]);
                }
            }
            spdlog::info("ProfileApply: step 'face' evicted {} cached head "
                         "model(s); the rebuild clones from disk.",
                         evicted);
        }

        // The apply-time erase's chain link: whatever ClearPreset answered, run the face dispatch next, on the main
        // thread
        class ChainLink : public RE::BSScript::IStackCallbackFunctor {
        public:
            ChainLink(const char* a_what, std::function<void()> a_next)
                : what_(a_what), next_(std::move(a_next)) {}

            void operator()(RE::BSScript::Variable a_result) override {
                const bool yes = a_result.IsBool() && a_result.GetBool();
                spdlog::info("ProfileApply: step 'face' {} ({}).", what_,
                             yes ? "true" : "false");
                if (auto* tasks = SKSE::GetTaskInterface()) {
                    tasks->AddTask([fn = std::move(next_)] { fn(); });
                } else {
                    next_();
                }
            }
            bool CanSave() const override { return false; }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            const char*           what_;
            std::function<void()> next_;
        };
    }  // namespace

    void Apply(RE::Actor* a_player, const ProfileCodec::Profile& a_profile,
               const ProfilePlan::Participation& a_boxes) {
        if (!a_player) return;
        if (!RequiresSatisfied(a_profile)) return;

        auto take = ProfilePlan::And(
            ProfilePlan::ParticipationFor(a_profile), a_boxes);

        if (!Settings::GetSingleton().looksRaceMenu &&
            (take.character || take.face)) {
            spdlog::info(
                "ProfileApply: character and face steps are off (bLooksRaceMenu=0), so the RaceMenu preset, race and "
                "sex aren't applied");
            take.character = false;
            take.face      = false;
        }

        SwitchDecision decision;
        if (a_profile.character) {
            auto* const base      = a_player->GetActorBase();
            const bool  femaleNow = base && base->IsFemale();
            auto* const raceNow   = a_player->GetRace();
            StyleRefKey current;
            const bool  haveKey = raceNow && StyleRef::Make(raceNow, current);
            const bool  raceDiffers =
                haveKey && !(current == a_profile.character->race);
            const bool sexDiffers =
                a_profile.character->female != femaleNow;
            if (take.character) {
                if (raceDiffers) {
                    auto* const dh = RE::TESDataHandler::GetSingleton();
                    auto* const target =
                        dh ? dh->LookupForm<RE::TESRace>(
                                 a_profile.character->race.localFormID,
                                 a_profile.character->race.modName)
                           : nullptr;
                    if (!target) {
                        spdlog::warn(
                            "ProfileApply: '{}' was captured on {}|{:06X}, which no longer resolves, so the character "
                            "block is dropped",
                            a_profile.name, a_profile.character->race.modName,
                            a_profile.character->race.localFormID);
                        take.character = false;
                    } else {
                        decision.targetRace = target;
                    }
                }
                if (take.character) {
                    decision.flipFemale = sexDiffers;
                    decision.female     = a_profile.character->female;
                    decision.differs    = raceDiffers || sexDiffers;
                }
            } else if (raceDiffers || sexDiffers) {
                spdlog::warn(
                    "ProfileApply: '{}' was captured on {}|{:06X} ({}); this character is {}|{:06X} ({}). The "
                    "Character box is off, so race and sex stay",
                    a_profile.name, a_profile.character->race.modName,
                    a_profile.character->race.localFormID,
                    a_profile.character->female ? "female" : "male",
                    haveKey ? current.modName : "?",
                    haveKey ? current.localFormID : 0u,
                    femaleNow ? "female" : "male");
            }
        }

        auto steps = ProfilePlan::Build(take);
        if (steps.empty()) {
            spdlog::info("ProfileApply: '{}' has nothing to apply.",
                         a_profile.name);
            return;
        }
        spdlog::info("ProfileApply: '{}' begins, {} step(s).", a_profile.name,
                     steps.size());
        SetInFlight(true);
        OverlayReconcile::NoteProfileApply();
        MakeupApi::CancelFaceRebake();

        const bool character =
            !steps.empty() && steps.front() == ProfilePlan::Step::kCharacter;
        if (character) steps.erase(steps.begin());
        const bool face =
            !steps.empty() && steps.front() == ProfilePlan::Step::kFace;
        if (face) steps.erase(steps.begin());
        const bool faceCarries =
            face && a_profile.face &&
            a_profile.face->folder == ProfileCodec::FaceFolder::kExported;

        auto work = [steps = std::move(steps), profile = a_profile, take,
                     decision, character, face, faceCarries]() mutable {
            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded()) {
                spdlog::warn("ProfileApply: the player unloaded before the "
                             "apply began; every step is dropped.");
                SetInFlight(false);
                return;
            }
            std::vector<RE::BGSHeadPart*> preSwitch;
            if (character && decision.differs) {
                if (auto* const base = player->GetActorBase()) {
                    for (std::int8_t i = 0; i < base->numHeadParts; ++i) {
                        if (base->headParts[i]) {
                            preSwitch.push_back(base->headParts[i]);
                        }
                    }
                }
            }
            // What RunSteps reads to decide the tint list rebuild: this apply moves the race or the sex
            g_switchedThisApply.store(character && decision.differs,
                                      std::memory_order_release);
            if (character) {
                StepCharacter(player, decision, faceCarries);
            }
            RE::TESRace* const owed =
                (character && decision.differs && faceCarries)
                    ? (decision.targetRace ? decision.targetRace
                                           : player->GetRace())
                    : nullptr;
            if (!face) {
                if (character && decision.differs) {
                    ReconcileSwitchedHead(player, preSwitch);
                }
                RunSteps(std::move(steps), std::move(profile), take);
                return;
            }

            if (face && !faceCarries && character && decision.differs) {
                ReconcileSwitchedHead(player, preSwitch);
            }

            const auto siblings = steps;  // for the refused path; cb owns `steps`
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) {
                spdlog::warn("ProfileApply: no Papyrus VM, the face block is "
                             "dropped and the siblings apply.");
                if (owed) {
                    spdlog::info("ProfileApply: the face carried the race "
                                 "switch; SwitchRace to '{}' runs by itself.",
                                 owed->GetFormEditorID());
                    player->SwitchRace(owed, true);
                }
                RunSteps(std::move(steps), std::move(profile), take);
                return;
            }
            // The race handed to skee is the decision's: its ApplyPreset
            // calls SetRace with exactly this argument, which is the switch.
            auto* const raceArg =
                decision.targetRace ? decision.targetRace : player->GetRace();
            const bool presetFolder = !faceCarries;
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{
                new LoadAnswer(std::move(steps), profile, take, owed,
                               std::move(preSwitch))
            };
            if (profile.face->hairColour && profile.face->hairColour->set) {
                const auto& t = *profile.face->hairColour;
                DefaultLook::SetHairColour(player, t);
                spdlog::info("ProfileApply: face set the default hair colour to ({},{},{}) from the look",
                             t.r, t.g, t.b);
            }
            {
                const auto  pinned  = DefaultLook::For(player);
                std::size_t dropped = 0;
                for (const auto part :
                     { DefaultLook::Part::kHair, DefaultLook::Part::kEyes,
                       DefaultLook::Part::kBrows, DefaultLook::Part::kFacialHair }) {
                    if (DefaultLook::Has(player, part)) {
                        DefaultLook::Clear(player, part);
                        ++dropped;
                    }
                }
                // Over a copy, because ClearSlot mutates the list this would
                // otherwise be walking.
                for (const auto& pin : pinned.customHeadParts) {
                    DefaultLook::ClearSlot(player, pin.slot);
                    ++dropped;
                }
                if (dropped != 0) {
                    spdlog::info(
                        "ProfileApply: face dropped {} pinned default part(s) ({} invented slot(s)), as this look "
                        "brings its own head. The default hair colour stays",
                        dropped, pinned.customHeadParts.size());
                }
            }
            if (Settings::GetSingleton().replaceOnLookApply &&
                OverlayBaseline::HasAny()) {
                OverlayBaseline::Clear();
                spdlog::info(
                    "ProfileApply: face dropped the overlay record, as this look replaces the character");
            }
            if (Settings::GetSingleton().replaceOnLookApply) {
                const bool had = MakeupBaseline::HasAny();
                static const std::vector<ProfileCodec::MakeupEntry> kNoMakeup;
                const auto& block = profile.makeup ? *profile.makeup : kNoMakeup;
                MakeupBaseline::Adopt(block);
                spdlog::info(
                    "ProfileApply: face {} the tint-list record with this look's makeup ({} entr{}), as this look "
                    "replaces the character",
                    had ? "replaced" : "seeded", block.size(),
                    block.size() == 1 ? "y" : "ies");
            }
            LookFaceTint::Hold(profile.face->jslot);
            // The look's own sculpt, read before the dispatch so the whole-face
            // detour has something to judge the built head against.
            SculptWitness::Expect(
                profile.face->jslot,
                std::filesystem::path(presetFolder
                                          ? "Data/SKSE/Plugins/CharGen/Presets"
                                          : "Data/SKSE/Plugins/CharGen/Exported") /
                    (profile.face->jslot + ".jslot"));
            const bool doubleTap =
                !g_faceAppliedThisSession.load(std::memory_order_acquire);
            const char*                          native = nullptr;
            RE::BSScript::IFunctionArguments*    args   = nullptr;
            if (presetFolder) {
                native = "LoadCharacterPresetEx";
                spdlog::info(
                    "ProfileApply: face (LoadCharacterPresetEx '{}' flags={}; the preset's hair colour is skipped, as "
                    "no scratch colour form exists)",
                             profile.face->jslot, profile.face->flags);
                args = RE::MakeFunctionArguments(
                    static_cast<RE::Actor*>(player),
                    RE::BSFixedString(profile.face->jslot),
                    static_cast<RE::BGSColorForm*>(nullptr),
                    static_cast<std::int32_t>(profile.face->flags));
            } else {
                native = "LoadCharacterEx";
                spdlog::info("ProfileApply: step 'face' (LoadCharacterEx '{}' "
                             "race '{}' flags={}).",
                             profile.face->jslot,
                             raceArg ? raceArg->GetFormEditorID() : "?",
                             profile.face->flags);
                args = RE::MakeFunctionArguments(
                    static_cast<RE::Actor*>(player),
                    static_cast<RE::TESRace*>(raceArg),
                    RE::BSFixedString(profile.face->jslot),
                    static_cast<std::int32_t>(profile.face->flags));
            }
            // The final face dispatch, carrying the real answer callback.
            auto dispatchFace = [vm, native, args, cb, owed, siblings,
                                 profile, take, player]() mutable {
                if (!VmCall::Static(vm, "CharGen", native, args, cb)) {
                    spdlog::warn("ProfileApply: {} refused; the face "
                                 "block is dropped and the siblings apply.",
                                 native);
                    if (owed) {
                        spdlog::info("ProfileApply: the face carried the race "
                                     "switch; SwitchRace to '{}' runs by "
                                     "itself.",
                                     owed->GetFormEditorID());
                        player->SwitchRace(owed, true);
                    }
                    // The callback will not fire, so the siblings run here
                    // instead, with the caller's boxes intact.
                    RunSteps(siblings, std::move(profile), take);
                }
            };
            std::function<void()> entry = dispatchFace;
            if (doubleTap) {
                RE::BSScript::IFunctionArguments* firstArgs =
                    presetFolder
                        ? RE::MakeFunctionArguments(
                              static_cast<RE::Actor*>(player),
                              RE::BSFixedString(profile.face->jslot),
                              static_cast<RE::BGSColorForm*>(nullptr),
                              static_cast<std::int32_t>(profile.face->flags))
                        : RE::MakeFunctionArguments(
                              static_cast<RE::Actor*>(player),
                              static_cast<RE::TESRace*>(raceArg),
                              RE::BSFixedString(profile.face->jslot),
                              static_cast<std::int32_t>(profile.face->flags));
                entry = [vm, native, firstArgs, dispatchFace]() mutable {
                    spdlog::info("ProfileApply: step 'face' epoch-align pass "
                                 "(first face apply since a load).");
                    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>
                        mid{ new ChainLink("epoch-align pass answered",
                                           dispatchFace) };
                    if (!VmCall::Static(vm, "CharGen", native, firstArgs,
                                        mid)) {
                        spdlog::warn("ProfileApply: the epoch-align pass "
                                     "refused; the final pass runs alone.");
                        dispatchFace();
                    }
                };
            }
            auto* const npcBase = player->GetActorBase();
            if (!npcBase) {
                entry();
                return;
            }
            EvictPlayerHeadModelCache(npcBase);
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> chain{
                new ChainLink("pre-erase answered", entry)
            };
            auto* const eraseArgs =
                RE::MakeFunctionArguments(static_cast<RE::TESNPC*>(npcBase));
            if (!VmCall::Static(vm, "CharGen", "ClearPreset", eraseArgs,
                                chain)) {
                spdlog::warn("ProfileApply: the pre-erase could not dispatch; "
                             "the face applies onto whatever map is live.");
                entry();
            }
        };
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask(std::move(work));
        } else {
            work();
        }
    }

    bool InFlight() {
        const auto until = g_inFlightUntilMs.load();
        return until != 0 && SteadyNowMs() < until;
    }

    bool SwitchSettling() {
        return g_baseWatchRunning.load(std::memory_order_acquire);
    }

    void NoteLoadBoundary() {
        g_faceAppliedThisSession.store(false, std::memory_order_release);
    }
}  // namespace OS::ProfileApply
