#include "PCH.h"

#include <ctime>  // LocalNow

#include "ApparelPreviewSignal.h"
#include "AutoPresets.h"
#include "BipedHooks.h"
#include "BuildChannel.h"
#include "CbpcArmorClass.h"
#include "Collection.h"
#include "MenuStudioCompat.h"
#include "SamCompat.h"
#include "CrashGuard.h"
#include "Diagnostics.h"
#include "DyePalette.h"
#include "DyePromotion.h"
#include "DyeRules.h"
#include "DyeSchemes.h"
#include "DyeStats.h"
#include "DirectEntry.h"  // the key that enters the editor from gameplay
#include "DyeTexture.h"  // EnsurePresent, the requip driver's per-frame source
#include "DyeTick.h"
#include "Requip.h"  // the requip transition's driver
#include "DyeUnlockCard.h"
#include "DyeWorld.h"
#include "PreviewScopes.h"
#include "SharedDyeUnlocks.h"
#include "EditorWindow.h"
#include "DefaultBody.h"
#include "DefaultLook.h"
#include "CharacterSex.h"  // Apply: the sex a look states, at the boundary the others use
#include "BipedPost.h"
#include "OverlayBaseline.h"  // Clear: the record belongs to the outgoing character
#include "NodeTransformApi.h"
#include "OverlayApi.h"
#include "SkeeHookCensus.h"    // who owns the skee entries OverlayFix detours
#include "FaceSliderHold.h"
#include "SculptWitness.h"    // its look memory turns over at the load boundary, and its checks after
#include "LookFaceTint.h"     // which look the loaded save wears, for the sculpt check
#include "OverlayReconcile.h"  // OnLoad and the fallback arm at kPostLoadGame
#include "MakeupApi.h"  // the held skin tone and the face rebake a load owes
#include "ProfileApply.h"  // the load boundary's mapped-preset erase
#include "SkinApi.h"
#include "OverlayLocations.h"
#include "RaceMenuMorphApi.h"
#include "Favorites.h"
#include "FsmpBridge.h"
#include "HeadEditorSink.h"
#include "HostGuard.h"
#include "HeadBuildHook.h"   // detour the engine hair painter
#include "Inventory3DHooks.h"  // Hide the item preview at creation
#include "ItemCardCharge.h"
#include "LoreModule.h"
#include "MenuButton.h"
#include "NpcHair.h"
#include "NpcHairSettle.h"
#include "ObodyApi.h"
#include "OutfitSession.h"
#include "LegacyFiles.h"
#include "Persistence.h"
#include "PresetStore.h"
#include "NpcLoadSink.h"
#include "RaceSwitchSink.h"
#include "RecentMods.h"
#include "RuleStore.h"
#include "SceneGuard.h"
#include "SeamstoneRecharge.h"  // Skyrim's own Charge prompt fills the stone
#include "Settings.h"
#include "SettingsUI.h"
#include "StyleCatalog.h"
#include "VersionCheck.h"
#include "WeaponHooks.h"
#include "WorldWatch.h"

#if defined(FR_BODY_STUDIO)
#include "BodyPresetStore.h"
#include "FsmpXmlOverrides.h"
#endif

#if defined(FR_BODY_STUDIO)
#include "BodyStudioProof.h"
#endif

#include <spdlog/fmt/ranges.h>

namespace {
#ifdef FR_DIAG
    constexpr auto kVersion = "2.0.0-diag1";
#else
    constexpr auto kVersion = "2.0.0";
#endif

    std::terminate_handler g_previousTerminate{ nullptr };

    [[nodiscard]] std::string NarrowOrNone(const wchar_t* a_text) {
        if (!a_text || !*a_text) {
            return "(none)";
        }
        const auto u8 = std::filesystem::path{ a_text }.u8string();
        return std::string{ reinterpret_cast<const char*>(u8.data()), u8.size() };
    }

    void OnTerminate() {
        try {
            std::string what = "terminate was called with no active exception";
            if (const auto active = std::current_exception()) {
                try {
                    std::rethrow_exception(active);
                } catch (const std::exception& e) {
                    what = e.what() ? e.what() : "a std::exception with no message";
                } catch (...) {
                    what = "an exception that does not derive from std::exception";
                }
            }
            spdlog::critical("FAIL-FAST: {}", what);
            if (const auto logger = spdlog::default_logger()) {
                logger->flush();
            }
        } catch (...) {
        }
        if (g_previousTerminate && g_previousTerminate != &OnTerminate) {
            g_previousTerminate();
        }
        std::abort();
    }

    void OnInvalidParameter(const wchar_t* a_expression, const wchar_t* a_function,
                            const wchar_t* a_file, unsigned int a_line, std::uintptr_t) {
        try {
            spdlog::critical("FAIL-FAST: the CRT refused a parameter. expression {}, "
                             "function {}, file {}, line {}.",
                             NarrowOrNone(a_expression), NarrowOrNone(a_function),
                             NarrowOrNone(a_file), a_line);
            if (const auto logger = spdlog::default_logger()) {
                logger->flush();
            }
        } catch (...) {
        }
    }

    void InstallFaultHandlers() {
        g_previousTerminate = std::set_terminate(&OnTerminate);
        _set_invalid_parameter_handler(&OnInvalidParameter);
        spdlog::info(
            "fault handlers installed, so an uncaught exception or refused CRT parameter is logged before the process "
            "dies");
    }

    std::string LocalNow() {
        const auto now = std::time(nullptr);
        std::tm    tm{};
        localtime_s(&tm, &now);
        char buf[32]{};
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
        return buf;
    }

    spdlog::sink_ptr OpenSink(const std::filesystem::path& a_dir) {
        const auto logName     = OS::BuildChannel::LogName();
        const auto prevLogName = OS::BuildChannel::PreviousLogName();

        std::error_code mkdirEc;
        std::filesystem::create_directories(a_dir, mkdirEc);  // best effort; the open decides

        std::error_code rotateEc;
        std::filesystem::rename(a_dir / logName, a_dir / prevLogName, rotateEc);
        try {
            return std::make_shared<spdlog::sinks::basic_file_sink_mt>(
                (a_dir / logName).string(), true);
        } catch (const std::exception&) {
            return nullptr;
        }
    }

    void SetupLog() {
        // Where SKSE puts its own log, which is where anyone who has ever been
        // asked for a log already knows to look. Nowhere else.
        const auto dir = SKSE::log::log_directory();
        if (!dir) {
            return;
        }
        auto sink = OpenSink(*dir);
        if (!sink) {
            return;
        }

        auto logger = std::make_shared<spdlog::logger>("global", std::move(sink));
        // What happened, not how, unless the settings ask for the detail once they load. Flushed on warnings, as flushing every
        // line costs a write each
        logger->set_level(spdlog::level::info);
        logger->flush_on(spdlog::level::warn);

        spdlog::set_default_logger(std::move(logger));
        spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
        // First line, every run: the folder and the session's date.
        spdlog::info("log: '{}' (the SKSE log directory), session {}.", dir->string(),
                     LocalNow());
        InstallFaultHandlers();
    }

#ifdef FR_DIAG
    void SayFaceModuleCensus() {
        struct Probe {
            const wchar_t* wide;
            const char*    file;
            const char*    label;
        };
        static constexpr Probe kProbes[] = {
            { L"FaceGenFixes.dll", "FaceGenFixes.dll", "Face Discoloration Fix" },
            { L"skee64.dll", "skee64.dll", "RaceMenu (skee)" },
            { L"OverlayFix.dll", "OverlayFix.dll", "OverlayFix" },
            { L"hdtsmp64.dll", "hdtsmp64.dll", "Faster HDT-SMP" },
        };
        struct Known {
            std::uint32_t stamp;
            std::uint32_t size;
            const char*   version;
        };
        static constexpr Known kFdf[] = {
            { 0x6A9191C0u, 0x000A1000u, "1.0.4" },
        };

        for (const auto& probe : kProbes) {
            const HMODULE mod = ::GetModuleHandleW(probe.wide);
            if (!mod) {
                spdlog::info("FaceModuleCensus: {} is not in this process (no {}).",
                             probe.label, probe.file);
                continue;
            }
            const auto  base = reinterpret_cast<std::uintptr_t>(mod);
            const auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            const auto* nt =
                reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
            const auto stamp = nt->FileHeader.TimeDateStamp;
            const auto size  = nt->OptionalHeader.SizeOfImage;

            std::string named;
            if (std::string_view{ probe.file } == "FaceGenFixes.dll") {
                for (const auto& k : kFdf) {
                    if (k.stamp == stamp && k.size == size) {
                        named = fmt::format(", which is version {}", k.version);
                        break;
                    }
                }
                if (named.empty()) {
                    named = ", a build this table does not name";
                }
            }

            wchar_t     path[MAX_PATH]{};
            std::string where;
            if (::GetModuleFileNameW(mod, path, MAX_PATH) != 0) {
                where = std::filesystem::path(path).string();
            }
            spdlog::info("FaceModuleCensus: {} IS loaded at 0x{:X} (stamp 0x{:08X}, "
                         "image 0x{:X}){}. From '{}'.",
                         probe.label, base, stamp, size, named, where);
        }
    }

    struct PlayerCellSink : RE::BSTEventSink<RE::BGSActorCellEvent> {
        RE::BSEventNotifyControl ProcessEvent(
            const RE::BGSActorCellEvent*               a_event,
            RE::BSTEventSource<RE::BGSActorCellEvent>*) override {
            // BSTEventSink contract: never throw into the engine.
            try {
                if (a_event) {
                    auto* const cell =
                        RE::TESForm::LookupByID<RE::TESObjectCELL>(a_event->cellID);
                    const char* edid = cell ? cell->GetFormEditorID() : nullptr;
                    const bool  enter =
                        a_event->flags.get() == RE::BGSActorCellEvent::CellFlag::kEnter;
                    spdlog::info("FR_DIAG player cell {}: '{}' ({:08X}, {}).",
                                 enter ? "ENTER" : "LEAVE",
                                 edid && *edid ? edid : "(no editor id)", a_event->cellID,
                                 cell ? (cell->IsInteriorCell() ? "interior" : "exterior")
                                      : "unresolved");
                }
            } catch (...) {
                spdlog::error("FR_DIAG player cell sink threw.");
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };
    PlayerCellSink g_playerCellSink;
#endif

    void RunDyePromotion() {
        const auto checked = OS::DyeRules::SnapshotChecked();
        if (!checked.healthy) {
            spdlog::warn(
                "Dye unlocks: promotion skipped this load, as the rules didn't all load. See the dye rules errors "
                "above");
            return;
        }
        const auto& rules = checked.rules;
        const auto world =
            OS::DyeWorld::Gather(rules, OS::DyeUnlocks::Snapshot());

        std::vector<OS::DyePromotable> palette;
        for (const auto& dye : OS::DyePalette::Snapshot()) {
            palette.push_back({ dye.id, dye.rarity });
        }

        OS::PromotionResult result;
        std::size_t         held = 0;
        OS::DyeUnlocks::With([&](OS::DyeUnlockSet& a_set) {
            result = OS::Promote(palette, rules, world, a_set);
            held   = a_set.Size();
        });
        // A line either way, so a pass that ran and earned nothing reads
        // differently from a pass that never ran at all.
        if (result.gained.empty()) {
            spdlog::info("Dye unlocks: promotion ran, nothing newly earned, {} "
                         "held.",
                         held);
        } else {
            std::string named;
            for (const auto& id : result.gained) {
                if (!named.empty()) {
                    named += ", ";
                }
                named += id;
            }
            spdlog::info("Dye unlocks: {} newly earned, {} held: {}.",
                         result.gained.size(), held, named);
        }
        OS::DyeUnlockCard::Announce(result.gained);
        if (!result.unmatchedRarities.empty()) {
            std::string named;
            for (const auto& [rarity, count] : result.unmatchedRarities) {
                if (!named.empty()) {
                    named += ", ";
                }
                named += "\"" + rarity + "\" (" + std::to_string(count) +
                         " dye(s))";
            }
            spdlog::warn(
                "Dye unlocks: no rule or tier matched {}, so those dyes are free. Rarity names must match the tier "
                "names in FUCKs/Fitting Room/Unlocks exactly",
                         named);
        }
        if (!result.unmatchedDyeRules.empty()) {
            constexpr std::size_t kMaxNamedKeys = 20;
            std::string           named;
            const auto&           keys = result.unmatchedDyeRules;
            for (std::size_t i = 0; i < keys.size() && i < kMaxNamedKeys; ++i) {
                if (!named.empty()) {
                    named += ", ";
                }
                named += "\"" + keys[i] + "\"";
            }
            if (keys.size() > kMaxNamedKeys) {
                named += ", and " +
                         std::to_string(keys.size() - kMaxNamedKeys) + " more";
            }
            spdlog::warn(
                "Dye unlocks: {} rule(s) name dye ids no installed colour claims: {}. Expected if a colour pack isn't "
                "installed; a typo otherwise",
                         keys.size(), named);
        }
    }

    void RequestDyeStats() {
        const auto checked = OS::DyeRules::SnapshotChecked();
        if (!checked.healthy) {
            return;
        }
        const auto names = checked.rules.StatNames();
        // The tracked stats worth a poke are exactly the ones asked for here,
        // so the filter is set where the list is made and follows a reload.
        OS::DyeTick::SetStatFilter(names);
        if (names.empty()) {
            return;
        }
        OS::DyeStats::Request(names, []() {
            // Main thread. DyeStats marshals this through SKSE's task interface
            // precisely so this line may do what it does.
            spdlog::info("Dye stats: answers are in, so promotion runs again");
            RunDyePromotion();
        });
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_msg) {
        if (!a_msg) {
            return;
        }
        switch (a_msg->type) {
            case SKSE::MessagingInterface::kPostLoad: {
                if (::GetModuleHandleW(L"ApparelPreview.dll") == nullptr) {
                    spdlog::info("Apparel Preview not present - worn-mask shim stays fully "
                                 "active. Normal unless you run both mods.");
                } else if (auto* const messaging = SKSE::GetMessagingInterface()) {
                    const bool ok = messaging->RegisterListener(
                        "ApparelPreview", [](SKSE::MessagingInterface::Message* a_m) {
                            if (!a_m) {
                                return;
                            }
                            if (a_m->type == OS::kPreviewSlotsMsg) {
                                OS::SetApparelPreviewSlots(a_m->data, a_m->dataLen);
                            } else if (a_m->type == OS::kPreviewStateMsg) {
                                OS::SetApparelPreviewActive(a_m->data, a_m->dataLen);
                            }
                        });
                    if (!ok) {
                        spdlog::info("Apparel Preview not present - worn-mask shim stays fully "
                                     "active. Normal unless you run both mods.");
                    }
                }
                break;
            }
            case SKSE::MessagingInterface::kDataLoaded:
                OS::HeadBuildHook::Install();
                OS::SkeeHookCensus::Run();
#ifdef FR_DIAG
                SayFaceModuleCensus();
                if (auto* const pc = RE::PlayerCharacter::GetSingleton()) {
                    pc->AsBGSActorCellEventSource()->AddEventSink(&g_playerCellSink);
                    spdlog::info("FR_DIAG: the player cell sink is registered on the "
                                 "player's own BGSActorCellEvent source.");
                }
#endif
                OS::SettingsUI::Register();
                OS::Settings::GetSingleton().Load();
                if (OS::Settings::GetSingleton().debugLog) {
                    spdlog::set_level(spdlog::level::debug);
                    spdlog::flush_on(spdlog::level::debug);
                }
                OS::OutfitSession::GetSingleton().SetBlocklist(
                    OS::Settings::GetSingleton().slotBlocklist);
#if defined(FR_BODY_STUDIO)
                // Resolve custom outfit references before loading the library
                // can queue its first actor refresh.
                OS::BodyPresetStore::GetSingleton().Load();
                OS::FsmpXmlOverrides::Load();
#endif
                // Global outfit library (persists across saves), before any
                // save load so legacy co-save migration sees the right state.
                OS::Persistence::LoadLibraryFileAtStartup();
                // Before the catalog: promote any style whose preview crashed
                // last session to the crashers list so Build/RefreshFit flag it.
                OS::CrashGuard::LoadAtStartup();
                OS::FsmpBridge::Init();
                OS::CbpcArmorClass::Install();
                OS::NpcHair::LoadUnsupportedAtStartup();
                // Starred looks (global, load-order independent), read before
                // the editor can open; the browser filter reads this set.
                OS::Favorites::LoadAtStartup();
                OS::RecentMods::LoadAtStartup();
                OS::StyleCatalog::GetSingleton().Build();
                OS::PresetStore::GetSingleton().Load();
                OS::DyeSchemes::Load();
                {
                    const auto report =
                        OS::DyePalette::Load(OS::Settings::GetSingleton().dyeCost);
                    for (const auto& skip : report.fileSkips) {
                        spdlog::warn("DyePalette: skip {}.", skip);
                    }
                    spdlog::info("DyePalette: {} dye(s) loaded from {} file(s) scanned.",
                                 report.dyesAccepted, report.filesScanned);
                    if (report.entriesRejected > 0) {
                        spdlog::warn("DyePalette: {} entrie(s) rejected as malformed "
                                     "(bad id, name, or hex).",
                                     report.entriesRejected);
                    }
                    if (report.idCollisions > 0) {
                        spdlog::warn(
                            "DyePalette: {} dye id collision(s) refused; the first pack by file name keeps the id",
                                     report.idCollisions);
                    }
                    if (report.raritiesDropped > 0) {
                        spdlog::warn(
                            "DyePalette: {} dye(s) have a non-string \"rarity\", so it was dropped and those dyes are "
                            "free",
                                     report.raritiesDropped);
                    }
                }
                static_cast<void>(OS::PreviewScopes::Load());
                {
                    const auto table = OS::OverlayLocations::Load();
                    if (table.loaded) {
                        spdlog::info("OverlayLocations: {}", table.diagnostic);
                    } else {
                        spdlog::info("OverlayLocations: {} The Overlays picker will offer "
                                     "every texture on every location unless a file name "
                                     "places it.",
                                     table.diagnostic);
                    }
                }
                {
                    const auto dyeRules = OS::DyeRules::Load();
                    if (dyeRules.filesScanned == 0 && dyeRules.filesFailed > 0) {
                        spdlog::error(
                            "Dye rules: couldn't read the Unlocks directory, so nothing loaded. See the errors below");
                    } else if (dyeRules.filesScanned == 0) {
                        spdlog::info("Dye rules: no rules files found, so no "
                                     "dye has a requirement and every colour "
                                     "is free.");
                    } else {
                        spdlog::info("Dye rules: {} file(s) scanned.",
                                     dyeRules.filesScanned);
                    }
                    if (dyeRules.rulesRejected > 0) {
                        spdlog::warn("Dye rules: {} rule(s) rejected and locked: {}",
                                     dyeRules.rulesRejected,
                                     fmt::join(dyeRules.rejectedKeys, ", "));
                    }
                    for (const auto& note : dyeRules.notes) {
                        spdlog::info("Dye rules: {}", note);
                    }
                    for (const auto& failure : dyeRules.failures) {
                        spdlog::error("Dye rules: {}", failure);
                    }
                    if (dyeRules.filesFailed > 0) {
                        spdlog::error(
                            "Dye rules: {} file(s) failed to load, so dye unlocks are frozen this session. Fix them "
                            "and reload",
                                      dyeRules.filesFailed);
                    }
                }
                OS::Diagnostics::WarnOnConflicts();
                OS::Collection::GetSingleton().Register();
                OS::MenuButton::Register();
                OS::LoreModule::Init();
                OS::Requip::ResolveForms();
                OS::SeamstoneRecharge::Install();
                OS::ItemCardCharge::Install();
                OS::SceneGuard::Init();
                // Race-switch suspension (vampire lord, werewolf, etc.): the
                // player path and the per-actor NPC path.
                OS::RaceSwitchSink::Register();
                OS::NpcLoadSink::Register();
                OS::HeadEditorSink::Register();
                // The editor as a FUCK IWindow, after SettingsUI::Register
                // connected to FLICK.
                OS::EditorWindow::Register();
                OS::DyeUnlockCard::Register();
                OS::NpcHairSettle::Register();
                OS::DyeTick::SetPass([] {
                    RunDyePromotion();
                    RequestDyeStats();
                });
                OS::DyeTick::InstallEventSinks();
                // Mod-event bridge: OutfitSlots_Open/_Close/_Toggle (the SAM
                // addon and any mod can open the editor via SendModEvent).
                OS::SamCompat::Register();
                OS::MenuStudioCompat::Register();
                OS::HostGuard::Register();
                OS::DirectEntry::Register();
                OS::OverlayApi::RegisterInstallCallback();
                OS::RuleStore::ScanPacks();
                OS::WorldWatch::Init();
                break;
            case SKSE::MessagingInterface::kPreLoadGame:
                OS::HostGuard::OnPreLoadGame();
                OS::Requip::Stop();
                OS::NpcHair::OnPreLoadGame();
                OS::DyeStats::Forget();
                OS::DyeUnlockCard::Forget();
                OS::DyeTick::Stop();
#if defined(FR_BODY_STUDIO)
                OS::BodyStudioProof::ForgetSession();
#endif
                OS::ObodyApi::ForgetPlayerBaseline();
                break;
            case SKSE::MessagingInterface::kPostPostLoad:
                OS::RaceMenuMorphApi::Request();
                OS::NodeTransformApi::Request();
                OS::OverlayApi::Request();
                OS::SkinApi::Request();
                OS::ObodyApi::Request();
                break;
            case SKSE::MessagingInterface::kNewGame:
                OS::RuleStore::OnNewGame();
                if (!OS::Settings::GetSingleton().outfitsShared) {
                    OS::OutfitSession::GetSingleton().OnLoad(OS::OutfitLibrary{});
                    spdlog::info(
                        "Persistence: new game, so the outfit library starts empty. Set [General] bOutfitsShared to "
                        "seed it from outfits.json");
                } else {
                    spdlog::info("Persistence: new game seeded from outfits.json "
                                 "([General] bOutfitsShared is on).");
                }
#if defined(FR_BODY_STUDIO)
                OS::BodyStudioProof::ForgetSession();
#endif
                OS::ObodyApi::ForgetPlayerBaseline();
                [[fallthrough]];
            case SKSE::MessagingInterface::kPostLoadGame:
                // Instruments: the list and the base's saved layers once the
                // engine has settled the load.
                if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
                    OS::MakeupApi::DumpWorn(player, "post-load");
                    OS::MakeupApi::DumpSavedLayers(player, "post-load");
                }
                OS::MakeupApi::ArmFaceRebake();
                OS::ProfileApply::NoteLoadBoundary();
                OS::SculptWitness::NoteLoadBoundary();
                if (std::string worn; OS::LookFaceTint::Held(worn)) {
                    OS::SculptWitness::ExpectAfterLoad(worn);
                }
                OS::SculptWitness::ArmAfterLoadChecks();
                {
                    const bool wasArmed = OS::FsmpBridge::IsAvailable();
                    if (OS::FsmpBridge::ProveRoute() && !wasArmed) {
                        OS::NpcHair::ClearFsmpAbsentDeclines();
                    }
                }
                OS::Collection::GetSingleton().SeedFromPlayerInventory();
                OS::Collection::GetSingleton().TakeAckBaselineIfOwed();
                OS::StyleCatalog::GetSingleton().EnsureFitCurrent();
                OS::AutoPresets::GetSingleton().Generate();
                OS::LoreModule::OnPostLoadGame();
                OS::OverlayReconcile::OnLoad();
                OS::CharacterSex::Apply(RE::PlayerCharacter::GetSingleton());
                OS::FaceSliderHold::Apply(RE::PlayerCharacter::GetSingleton());
                OS::OutfitSession::GetSingleton().ReassertPlayerHeadParts();
                OS::OutfitSession::GetSingleton().ReassertPlayerHairColor(
                    /*a_atLoadBoundary=*/true);
                OS::OverlayReconcile::ArmAfterLoadRefresh();
                if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
                    OS::BipedPost::ArmHeadPartitionSettle(player->GetHandle());
                }
                OS::Persistence::SyncSharedDyeUnlocks("this load");
                if (const auto adopted = OS::DyeUnlocks::TakeAckBaselineIfOwed();
                    adopted > 0) {
                    spdlog::info(
                        "Dye unlocks: no seen-marks record in this save, so its {} earned colour(s) count as seen",
                                 adopted);
                }
                OS::Persistence::SyncSharedCollection("this load");
                OS::DyeUnlockCard::Forget();
                RunDyePromotion();
                RequestDyeStats();
                OS::DyeTick::Start();
                OS::Requip::Start();
                OS::DyeTexture::EnsurePresent();
                OS::WorldWatch::OnSaveLoaded();
                break;
            default:
                break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse) {
    SetupLog();
    spdlog::info("{} v{} loading (channel={}, bodyStudio={}, build={})...",
                 OS::BuildChannel::Label(), kVersion,
                 OS::BuildChannel::kBodyStudioDev ? "body-studio-dev" : "release",
                 OS::BuildChannel::kBodyStudio ? "on" : "off",
                 OS::BuildChannel::kBuildId);
#ifdef FR_DIAG
    spdlog::warn(
        "Diagnostic build: the appearance watch is forced on and the face-module census prints. Don't release it");
#endif

    {
        HMODULE self = nullptr;
        if (::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                     GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                 reinterpret_cast<LPCWSTR>(&kVersion), &self) &&
            self) {
            wchar_t path[MAX_PATH]{};
            if (const auto n = ::GetModuleFileNameW(self, path, MAX_PATH); n > 0) {
                std::string               built = "unknown";
                WIN32_FILE_ATTRIBUTE_DATA fad{};
                SYSTEMTIME                st{};
                if (::GetFileAttributesExW(path, GetFileExInfoStandard, &fad) &&
                    ::FileTimeToSystemTime(&fad.ftLastWriteTime, &st)) {
                    built = fmt::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}Z", st.wYear,
                                        st.wMonth, st.wDay, st.wHour, st.wMinute,
                                        st.wSecond);
                }
                spdlog::info("  this DLL is '{}', built {}.",
                             std::filesystem::path(path).string(), built);
            }
        }
    }

    const auto ver = a_skse->RuntimeVersion();
    if (ver != SKSE::RUNTIME_SSE_1_5_97 && ver < REL::Version(1, 6, 317, 0)) {
        spdlog::error("Unsupported Skyrim runtime {}. Fitting Room needs SE 1.5.97 or AE "
                      "1.6.317 and later; not loading.", ver.string());
        return false;
    }

    OS::VersionCheck::Run();
    if (!OS::VersionCheck::CriticalOk()) {
        spdlog::error(
            "Address self-check failed on runtime {}, so the biped hooks can't install and Fitting Room won't load. "
            "Please send FittingRoom.log to the author", ver.string());
        return false;
    }

    if constexpr (!OS::BuildChannel::kBodyStudioDev) {
        const std::filesystem::path oldRoot{ "Data/SKSE/Plugins/FittingRoom" };
        if (const auto r = OS::LegacyFiles::CopyOnce(oldRoot, OS::BuildChannel::DataRoot()); r.ran) {
            spdlog::info("Copied {} file(s) from 1.x's '{}', kept {} already here, {} failed.", r.copied,
                         oldRoot.generic_string(), r.kept, r.failed);
        }
    }

    SKSE::Init(a_skse, { .log = false, .trampoline = true, .trampolineSize = 512 });

    // Install the two biped-rebuild hooks. Trampoline must be allocated first.
    OS::BipedHooks::Install();

    OS::WeaponHooks::Install();

    OS::Inventory3DHooks::Install();

    // Co-save (de)serialization must be registered before kDataLoaded.
    OS::Persistence::Register();

    auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging || !messaging->RegisterListener(OnMessage)) {
        spdlog::error("Failed to register SKSE messaging listener; aborting load.");
        return false;
    }

    spdlog::info("{} loaded.", OS::BuildChannel::Label());
    return true;
}
