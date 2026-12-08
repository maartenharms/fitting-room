#include "PCH.h"

#include "HeadBuildHook.h"

#include "BipedPost.h"     // RestoreHeadPartPartitions: the parts[131-] restore
#include "FsmpBridge.h"    // CooperativeSkin: the settling switched head's wig binding
#include "HairColor.h"
#include "MakeupApi.h"
#include "HookSite.h"      // OwningModule, to name whoever else patched the entry
#include "NpcHair.h"       // NoteEngineHeadBuild: a follower's attached style, re-culled
#include "OutfitDye.h"     // QueueRepaint: a head dye does not survive a rebuild
#include "OutfitSession.h"
#include "ProfileApply.h"  // SwitchSettling: the window the FSMP publish is gated on
#include "LookFaceTint.h"  // the look's baked face, re-bound after every build
#include "ProfileStore.h"  // the jslot-to-race lookup the late-rebake gate needs
#include "SculptWitness.h"  // Snapshot and Report: a lost sculpt, found and put back
#include "Settings.h"
#include "SkinApi.h"       // ReapplyHead: a skin pack's head files do not survive one either
#include "VersionCheck.h"  // IdOk - membership, not "REL gave me an address"

#include <safetyhook.hpp>

#include <atomic>
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace {
    constexpr REL::RelocationID kPrepareHeadPart{ 26259, 26838 };

    SafetyHookInline           g_hook{};

    using OS::HookSite::BytesAt;
    using OS::HookSite::JmpTargetAt;

    std::atomic<std::uint32_t> g_repaints{ 0 };
    std::atomic<bool>          g_queued{ false };

    std::atomic<bool> g_saidLive{ false };
    std::atomic<bool> g_saidBail{ false };
    std::atomic<bool> g_saidStoodDown{ false };

    void SayOnce(std::atomic<bool>& a_latch, const char* a_what) {
        if (!a_latch.exchange(true, std::memory_order_acq_rel)) {
            spdlog::debug("HeadBuildHook: {}", a_what);
        }
    }

    bool RebakeIfForeignPresetTintBound(RE::PlayerCharacter* a_pc, const char* a_edge) {
        auto* const face = a_pc->GetFaceNodeSkinned();
        if (!face) {
            return false;
        }
        std::string boundFile;
        RE::BSVisit::TraverseScenegraphGeometries(
            face, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                    a_geom->GetGeometryRuntimeData()
                        .shaderProperty
                        .get());
                if (!prop || !prop->material ||
                    prop->material->GetFeature() !=
                        RE::BSShaderMaterial::Feature::kFaceGen) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto* const fg =
                    static_cast<RE::BSLightingShaderMaterialFacegen*>(prop->material);
                if (auto* const tt = fg->tintTexture.get()) {
                    if (const char* n = tt->name.c_str(); n && *n) {
                        boundFile = n;
                    }
                }
                return RE::BSVisit::BSVisitControl::kStop;
            });
        if (boundFile.empty()) {
            return false;
        }
        std::string lower = boundFile;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        const auto dir = lower.find("chargen\\exported\\");
        if (dir == std::string::npos) {
            return false;  // the live bake or another mod's business
        }
        // The stem between the folder and the extension is the jslot name the
        // face block stores ("CharGen name, no path, no extension").
        std::string stem = boundFile.substr(dir + 17);
        if (const auto dot = stem.rfind('.'); dot != std::string::npos) {
            stem.resize(dot);
        }
        const auto entry = OS::ProfileStore::GetSingleton().Snapshot();
        const RE::TESRace* lookRace = nullptr;
        bool               isOurs   = false;
        for (const auto& e : entry) {
            if (!e.profile.face || e.profile.face->jslot != stem) {
                continue;
            }
            isOurs = true;
            if (e.profile.character) {
                if (auto* const dh = RE::TESDataHandler::GetSingleton()) {
                    lookRace = dh->LookupForm<RE::TESRace>(
                        e.profile.character->race.localFormID,
                        e.profile.character->race.modName);
                }
            }
            break;
        }
        if (!isOurs || !lookRace) {
            return false;  // not our file, or a face-only look whose race is unknowable
        }
        auto* const base = a_pc->GetActorBase();
        auto* const worn = a_pc->GetRaceData().charGenRace
                               ? a_pc->GetRaceData().charGenRace
                               : (base ? base->race : nullptr);
        if (!worn || worn == lookRace) {
            return false;  // a legit look'd save: the head wears the look's race
        }
        OS::MakeupApi::RebakeFaceTint();
        spdlog::debug(
            "HeadBuildHook: a late build bound '{}' from race {:08X} onto a head wearing {:08X}, so the face was "
            "rebaked from this save's tints ({} edge)",
            boundFile, lookRace->GetFormID(), worn->GetFormID(), a_edge);
        return true;
    }

    // Runs on the main thread, off the engine's stack. Everything that needs a
    // lock or a scenegraph walk lives here and not in the detour.
    void RepaintNow() {
        g_queued.store(false, std::memory_order_release);

#ifdef FR_DIAG
        if (auto* const pc = RE::PlayerCharacter::GetSingleton()) {
            const auto& s    = OS::Settings::GetSingleton();
            auto* const cell = pc->GetParentCell();
            const char* edid = cell ? cell->GetFormEditorID() : nullptr;
            spdlog::debug(
                "FR_DIAG head build settled in '{}' ({:08X}, {}); bReassertAppearance={} bKeepColoursAfterRebuild={} "
                "bLooksRaceMenu={} bLooks={}",
                         edid && *edid ? edid : "(no editor id)",
                         cell ? cell->GetFormID() : 0u,
                         cell && cell->IsInteriorCell() ? "interior" : "exterior",
                         s.reassertAppearance, s.keepColoursAfterRebuild,
                         s.looksRaceMenu, s.pages.looks);
        }
#endif

        if (OS::ProfileApply::SwitchSettling() && OS::FsmpBridge::IsAvailable()) {
            if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
                auto* const face = player->GetFaceNodeSkinned();
                auto* const root = player->Get3D(false);
                auto* const skel = root ? root->AsNode() : nullptr;
                if (face && skel) {
                    std::vector<std::string> names;
                    for (const auto& child : face->GetChildren()) {
                        if (auto* const obj = child.get();
                            obj && obj->name.c_str() && *obj->name.c_str()) {
                            names.emplace_back(obj->name.c_str());
                        }
                    }
                    OS::FsmpBridge::CooperativeSkin(face, skel, names);
                    spdlog::debug("HeadBuildHook: FSMP publish for the settling "
                                 "switched head ({} geometry name(s)).",
                                 names.size());
                }
                OS::BipedPost::RestoreHeadPartPartitions(player, "repaint-now");
                OS::BipedPost::QueueRestoreHeadPartPartitions(player->GetHandle(),
                                                              "repaint-now-queued");
            }
        }

        if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
            OS::OutfitDye::QueueRepaint(player->GetHandle());
        }

        if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
            OS::SkinApi::ReapplyHead(player);
        }

        if (auto* const pc = RE::PlayerCharacter::GetSingleton()) {
            RebakeIfForeignPresetTintBound(pc, "queued head build");
        }
        if (auto* const ui = RE::UI::GetSingleton();
            ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            SayOnce(g_saidBail, "a head build finished with the character editor open, so "
                                "the repaint stood aside. RaceMenu owns the colour there.");
            if (auto* const pc = RE::PlayerCharacter::GetSingleton()) {
                OS::MakeupApi::DumpWorn(pc, "head build in the editor");
            }
            return;
        }
        if (auto* const pc = RE::PlayerCharacter::GetSingleton()) {
            OS::MakeupApi::ReassertSkinTone(pc);
            if (OS::LookFaceTint::Apply(pc)) {
                OS::MakeupApi::CancelFaceRebake();
            }
            OS::MakeupApi::RunOwedFaceRebake();
            OS::MakeupApi::ArmFaceRebakeAfterHeadBuild();
        }
        if (!OS::Settings::GetSingleton().keepColoursAfterRebuild) {
            SayOnce(g_saidStoodDown,
                    "a head build finished and [Compat] bKeepColoursAfterRebuild is "
                    "off, so the engine's own paint is what stays on the hair.");
            return;
        }
        // Asked here rather than in the detour because it takes the session lock, and taking a lock inside an engine
        // call the game thread is halfway through is how a deadlock gets written
        if (!OS::OutfitSession::GetSingleton().DrivesPlayerHairTint()) {
            SayOnce(g_saidBail, "a head build finished and no outfit hair colour is in "
                                "force, so there is nothing of ours to put back.");
            return;
        }
        auto* const player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }
        const auto n = OS::HairColor::Repaint(player);
        const auto count = g_repaints.fetch_add(1, std::memory_order_relaxed) + 1;
        if (count == 1) {
            spdlog::debug("HeadBuildHook: repainted the player's hair after a head build ({} material(s))",
                         n);
        } else {
            spdlog::debug("HeadBuildHook: repainted the player's hair after a head build "
                          "({} material(s), {} this session).",
                          n, count);
        }
    }

    constexpr REL::RelocationID kUpdateNPCMorphs{ 24209, 24713 };
    SafetyHookInline            g_morphsHook{};

    // The engine's whole-face morph pass on the player, which the sculpt check reads, as a load can lose a look's sculpt
    void UpdateNPCMorphsDetour(RE::TESNPC* a_npc, void* a_parts, RE::BSFaceGenNiNode* a_node) {
        g_morphsHook.call<void, RE::TESNPC*, void*, RE::BSFaceGenNiNode*>(a_npc, a_parts, a_node);
        if (auto* const pc = RE::PlayerCharacter::GetSingleton(); !pc || !a_npc || pc->GetActorBase() != a_npc) {
            return;
        }
        if (a_node) {
            OS::SculptWitness::Snapshot(a_node);
        }
        if (auto* const task = SKSE::GetTaskInterface()) {
            task->AddTask([] { OS::SculptWitness::Report("post-wholeface"); });
        }
    }

    void PrepareHeadPartForShaders(RE::BSFaceGenManager* a_this, RE::BSFaceGenNiNode* a_node,
                                   RE::BGSHeadPart* a_part, RE::TESNPC* a_npc) {
        g_hook.call<void, RE::BSFaceGenManager*, RE::BSFaceGenNiNode*, RE::BGSHeadPart*,
                    RE::TESNPC*>(a_this, a_node, a_part, a_npc);

        if (!g_saidLive.exchange(true, std::memory_order_acq_rel)) {
            spdlog::debug("HeadBuildHook: detour live (part type {}, npc {:08X})",
                         a_part ? static_cast<int>(a_part->type.get()) : -1,
                         a_npc ? a_npc->GetFormID() : 0u);
        }

        if (!a_part || !a_npc) {
            return;
        }
        const auto type = a_part->type.get();
        const bool hair = type == RE::BGSHeadPart::HeadPartType::kHair;
        const bool face = type == RE::BGSHeadPart::HeadPartType::kFace;
        if (!hair && !face) {
            return;
        }
        auto* const player = RE::PlayerCharacter::GetSingleton();
#ifdef FR_DIAG
        if (face && !(player && player->GetActorBase() == a_npc)) {
            static std::atomic<int> s_npcFaceLogged{ 0 };
            if (s_npcFaceLogged.fetch_add(1, std::memory_order_relaxed) < 600) {
                spdlog::info("FR_DIAG npc face part built for npc {:08X}.",
                             a_npc->GetFormID());
            }
        }
#endif
        if (!player || player->GetActorBase() != a_npc) {
            OS::NpcHair::NoteEngineHeadBuild();
            return;
        }

        if (g_queued.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] { RepaintNow(); });
        } else {
            g_queued.store(false, std::memory_order_release);
        }
    }
}  // namespace

namespace OS::HeadBuildHook {
    void Install() {
        // The whole-face morph pass, for the sculpt check. Installed on top of anyone already there, chaining into them
        if (OS::VersionCheck::IdOk(kUpdateNPCMorphs)) {
            const auto morphAddr = kUpdateNPCMorphs.address();
            g_morphsHook         = safetyhook::create_inline(reinterpret_cast<void*>(morphAddr),
                                                             reinterpret_cast<void*>(&UpdateNPCMorphsDetour));
            if (!g_morphsHook) {
                spdlog::warn("HeadBuildHook: the whole-face morph pass at 0x{:X} refused the detour, so a lost sculpt "
                             "is only caught after a load",
                             morphAddr);
            }
        } else {
            spdlog::warn("HeadBuildHook: the whole-face morph pass id {} is absent from this build's Address Library, "
                         "so a lost sculpt is only caught after a load",
                         kUpdateNPCMorphs.id());
        }

        if (!OS::VersionCheck::IdOk(kPrepareHeadPart)) {
            spdlog::error(
                "HeadBuildHook: facegen hair painter id {} is missing from this Address Library, so a head build "
                "drops the hair colour until the next reassert",
                          kPrepareHeadPart.id());
            return;
        }

        const auto addr  = kPrepareHeadPart.address();
        const auto owner = OS::HookSite::OwningModule(addr);

        if (const auto sitting = JmpTargetAt(addr); sitting != 0) {
            spdlog::debug("HeadBuildHook: the entry is already detoured into {} ([{}]), so ours chains into it",
                         OS::HookSite::OwningModule(sitting), BytesAt(addr, 8));
        } else {
            spdlog::debug("HeadBuildHook: the entry is untouched ([{}]), so nothing else has "
                         "claimed the painter yet.",
                         BytesAt(addr, 8));
        }

        g_hook = safetyhook::create_inline(reinterpret_cast<void*>(addr),
                                           reinterpret_cast<void*>(&PrepareHeadPartForShaders));
        if (!g_hook) {
            spdlog::error("HeadBuildHook: could not detour the facegen hair painter at 0x{:X} "
                          "(currently owned by {}). The re-asserts still run.",
                          addr, owner);
            return;
        }

        spdlog::debug(
            "HeadBuildHook: facegen hair painter detoured at 0x{:X} (id {}, entry owned by {} before us). Entry now "
            "[{}] -> {}",
                     addr, kPrepareHeadPart.id(), owner, BytesAt(addr, 8),
                     OS::HookSite::OwningModule(JmpTargetAt(addr)));
    }

    bool RebakeForeignPresetTintNow(const char* a_edge) {
        auto* const pc = RE::PlayerCharacter::GetSingleton();
        return pc && RebakeIfForeignPresetTintBound(pc, a_edge);
    }
}  // namespace OS::HeadBuildHook
