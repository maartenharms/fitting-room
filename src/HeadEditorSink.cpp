#include "HeadEditorSink.h"

#include "DefaultLook.h"  // the purchases this sink is allowed to delete
#include "DyeUnlocks.h"   // the Seamstone's charge, for the door fee below
#include "EditorStyle.h"  // PlayUISound, for the coins at the door
#include "HairColor.h"
#include "HeadBuildHook.h"  // the late-rebake gate, run on this edge too
#include "HeadPart.h"
#include "MakeupApi.h"  // the look's skin tone across the editor trip
#include "MakeupBaseline.h"  // the tint-list record follows a RaceMenu visit too
#include "MenuStudioCompat.h"  // repaint the strip tile after the door fee moves the charge
#include "OutfitSession.h"
#include "OverlayBaseline.h"  // the overlay record follows a RaceMenu visit's edits
#include "PaintScrape.h"  // the paint scrape: read RaceMenu's paint lists during the trip
#include "RaceSwitchSink.h"  // the identity guard's switch counter
#include "RefreshGate.h"
#include "Settings.h"

namespace OS::HeadEditorSink {
    namespace {
        void TakeLooksMenuFee() {
            const auto& cfg = Settings::GetSingleton();
            switch (cfg.costMode) {
                case OS::CostMode::kFree:
                    return;
                case OS::CostMode::kGold: {
                    const auto price = cfg.goldPerLooksMenu;
                    if (price == 0) {
                        return;
                    }
                    auto* const player = RE::PlayerCharacter::GetSingleton();
                    auto* const gold =
                        RE::TESForm::LookupByID<RE::TESBoundObject>(0x0000000F);
                    if (!player || !gold) {
                        return;
                    }
                    // RemoveItem takes what is there and no more, so a short
                    // purse pays what it can rather than going negative.
                    player->RemoveItem(gold, static_cast<std::int32_t>(price),
                                       RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                    if (!cfg.goldSpendSound.empty()) {
                        EditorStyle::PlayUISound(cfg.goldSpendSound.c_str());
                    }
                    spdlog::info("LooksMenu: took {} gold at the door.", price);
                    return;
                }
                case OS::CostMode::kCharge: {
                    const auto price = cfg.chargePerLooksMenu;
                    if (price == 0) {
                        return;
                    }
                    // Main thread, which a MenuOpenCloseEvent already is, so With needs no marshal here
                    bool paid = false;
                    DyeUnlocks::With([&](DyeUnlockSet& a_set) {
                        paid = a_set.SpendCharge(price);
                    });
                    spdlog::info("LooksMenu: door fee of {} charge {}.", price,
                                 paid ? "taken" : "REFUSED, the stone is short; entry "
                                                  "was free this time");
                    OS::MenuStudioCompat::RefreshCharge();
                    return;
                }
            }
        }

        constexpr HeadPart::Kind kKinds[] = { HeadPart::Kind::kHair,
                                              HeadPart::Kind::kEyes,
                                              HeadPart::Kind::kBrows,
                                              HeadPart::Kind::kFacialHair };
        constexpr std::size_t    kPartCount = std::size(kKinds);

        struct OpenReading {
            bool          armed{ false };
            bool          identityReadable{ false };
            std::uint32_t race{ 0 };
            std::int32_t  sex{ -1 };
            std::uint32_t switches{ 0 };
            bool          partsReadable{ false };
            std::uint32_t part[kPartCount]{};
            std::uint32_t partWrites[kPartCount]{};
            bool          defaultAuthoredPart[kPartCount]{};
            bool          colourReadable{ false };
            std::uint32_t colour{ 0 };
            std::uint32_t colourWrites{ 0 };
            bool          defaultAuthoredColour{ false };
        };
        OpenReading g_open;

        std::uint32_t FormIdOf(RE::BGSHeadPart* a_part) {
            return a_part ? a_part->GetFormID() : 0u;
        }

        void TakeOpenReading() {
            g_open = OpenReading{};
            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;  // unarmed, and the close edge reads that as kUnarmed
            }
            const auto key            = HeadPart::OfferKeyFor(player);
            g_open.identityReadable   = key.Valid();
            g_open.race               = key.race;
            g_open.sex                = key.sex;
            g_open.switches           = RaceSwitchSink::PlayerSwitchCount();
            g_open.partsReadable      = key.Valid();
            const auto authorship     = OutfitSession::GetSingleton().DefaultAuthorship();
            const bool authoredPart[kPartCount] = { authorship.hair, authorship.eyes,
                                                    authorship.brows,
                                                    authorship.facialHair };
            for (std::size_t i = 0; i < kPartCount; ++i) {
                g_open.part[i]       = FormIdOf(HeadPart::CurrentFor(player, kKinds[i]));
                g_open.partWrites[i] = HeadPart::WriteCountFor(player, kKinds[i]);
                g_open.defaultAuthoredPart[i] = authoredPart[i];
            }
            const auto colour            = HairColor::CurrentColourFormId(player);
            g_open.colourReadable        = colour.has_value();
            g_open.colour                = colour.value_or(0u);
            g_open.colourWrites          = HairColor::WriteCountFor(player);
            g_open.defaultAuthoredColour = authorship.hairColour;
            g_open.armed                 = true;
            spdlog::debug("HeadEditorSink: visit armed. race {:08X} sex {}, hair {:08X}, "
                         "eyes {:08X}, brows {:08X}, beard {:08X}, colour {:08X}{}.",
                         g_open.race, g_open.sex, g_open.part[0], g_open.part[1],
                         g_open.part[2], g_open.part[3], g_open.colour,
                         g_open.colourReadable ? "" : " (unreadable)");
        }

        const char* PartNameFor(std::size_t a_i) {
            return DefaultLook::PartName(DefaultLook::PartFor(kKinds[a_i]));
        }

        void CloseTheVisit() {
            const OpenReading open = g_open;
            g_open = OpenReading{};

            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }
            RefreshGate::EditorVisit visit;
            visit.armed            = open.armed;
            const auto key         = HeadPart::OfferKeyFor(player);
            visit.identityReadable = open.identityReadable && key.Valid();
            visit.identityChanged  = key.race != open.race || key.sex != open.sex;
            visit.identitySwitched = RaceSwitchSink::PlayerSwitchCount() != open.switches;

            RefreshGate::LookDimension dims[kPartCount];
            for (std::size_t i = 0; i < kPartCount; ++i) {
                auto& d           = dims[i];
                d.hasDefault      = DefaultLook::Has(player, DefaultLook::PartFor(kKinds[i]));
                d.defaultAuthored = open.defaultAuthoredPart[i];
                d.readable        = open.partsReadable && key.Valid();
                d.weWrote = HeadPart::WriteCountFor(player, kKinds[i]) != open.partWrites[i];
                d.before  = open.part[i];
                d.after   = FormIdOf(HeadPart::CurrentFor(player, kKinds[i]));
            }
            RefreshGate::LookDimension colourDim;
            const auto                 colourNow = HairColor::CurrentColourFormId(player);
            colourDim.hasDefault      = DefaultLook::HasHairColour(player);
            colourDim.defaultAuthored = open.defaultAuthoredColour;
            colourDim.readable        = open.colourReadable && colourNow.has_value();
            colourDim.weWrote = HairColor::WriteCountFor(player) != open.colourWrites;
            colourDim.before  = open.colour;
            colourDim.after   = colourNow.value_or(0u);

            visit.hair       = dims[0];
            visit.eyes       = dims[1];
            visit.brows      = dims[2];
            visit.facialHair = dims[3];
            visit.hairColour = colourDim;

            const auto outcome = RefreshGate::ClassifyEditorVisit(visit);
            const RefreshGate::DefaultVerdict partVerdicts[kPartCount] = {
                outcome.hair, outcome.eyes, outcome.brows, outcome.facialHair
            };
            const RefreshGate::BaselineRepair partRepairs[kPartCount] = {
                outcome.repairHair, outcome.repairEyes, outcome.repairBrows,
                outcome.repairFacialHair
            };

            for (std::size_t i = 0; i < kPartCount; ++i) {
                if (partRepairs[i] == RefreshGate::BaselineRepair::kReseed) {
                    HeadPart::ReseedCapture(player, kKinds[i]);
                }
            }
            if (outcome.repairHairColour == RefreshGate::BaselineRepair::kReseed) {
                HairColor::ReseedCaptured(player);
            }

            std::string cleared;
            for (std::size_t i = 0; i < kPartCount; ++i) {
                spdlog::debug("HeadEditorSink: default {} - {}. (before {:08X}, after "
                             "{:08X}, ours={}, stored={}, authoring={})",
                             PartNameFor(i), RefreshGate::VerdictName(partVerdicts[i]),
                             dims[i].before, dims[i].after, dims[i].weWrote,
                             dims[i].hasDefault, dims[i].defaultAuthored);
                if (partVerdicts[i] != RefreshGate::DefaultVerdict::kClear) {
                    continue;
                }
                DefaultLook::Clear(player, DefaultLook::PartFor(kKinds[i]));
                cleared = PartNameFor(i);
            }
            spdlog::debug("HeadEditorSink: default hair colour - {}. (before {:08X}, after "
                         "{:08X}, ours={}, stored={}, authoring={})",
                         RefreshGate::VerdictName(outcome.hairColour), colourDim.before,
                         colourDim.after, colourDim.weWrote, colourDim.hasDefault,
                         colourDim.defaultAuthored);
            if (outcome.hairColour == RefreshGate::DefaultVerdict::kClear) {
                DefaultLook::SetHairColour(player, HairTint{});
                cleared = "hair colour";
            }

            const int cleanup = outcome.ClearedCount();
            spdlog::debug("HeadEditorSink: the visit cleared {} default(s) and re-pointed "
                         "{} baseline(s).",
                         cleanup, outcome.ReseededCount());
            if (cleanup == 1) {
                RE::SendHUDMessage::ShowHUDMessage(
                    ("Fitting Room let this character's default " + cleared +
                     " go, so the look you just made stays.")
                        .c_str());
            } else if (cleanup > 1) {
                RE::SendHUDMessage::ShowHUDMessage(
                    ("Fitting Room let " + std::to_string(cleanup) +
                     " of this character's defaults go, so the look you just made stays.")
                        .c_str());
            }
        }

        // The actual work, split out of ProcessEvent so the sink's try/catch
        // stays a one-line wrapper around it (mirrors RaceSwitchSink).
        void Handle(const RE::MenuOpenCloseEvent* a_event) {
            if (!a_event) {
                return;
            }
            const bool isHeadEditor =
                std::string_view{ a_event->menuName.c_str() } == RE::RaceSexMenu::MENU_NAME;
            // Queried before the pure decision, and only reached for the right menu: DrivesPlayerHairTint takes the
            // session lock, and this sink runs on every menu transition in the game
            if (!isHeadEditor) {
                return;
            }
            if (a_event->opening) {
                TakeLooksMenuFee();
            }

            // ---- the paint scrape: read RaceMenu's own paint lists --------
            if (a_event->opening) {
                PaintScrape::OnRaceMenuOpened();
            }

            if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
                const char* const edge = a_event->opening ? "editor-open" : "editor-close";
                MakeupApi::DumpWorn(player, edge);
                MakeupApi::DumpSavedLayers(player, edge);
            }
            if (a_event->opening) {
                MakeupApi::NoteEditorOpened();
            }

            if (a_event->opening) {
                OS::HeadBuildHook::RebakeForeignPresetTintNow("editor open");
            }

            auto& session = OutfitSession::GetSingleton();

            if (!a_event->opening) {
                CloseTheVisit();
            }

            switch (RefreshGate::ClassifyHeadPartHandoff(
                isHeadEditor, a_event->opening, session.DrivesPlayerHeadParts())) {
                case RefreshGate::HeadEditorHandoff::kStandDown:
                    spdlog::debug("HeadEditorSink: character editor opening with outfit "
                                 "eyes or brows active - handing the face back.");
                    session.StandDownPlayerHeadParts();
                    break;
                case RefreshGate::HeadEditorHandoff::kReassert:
                    spdlog::debug("HeadEditorSink: character editor closed - taking the "
                                 "outfit's eyes and brows back over.");
                    session.ReassertPlayerHeadParts();
                    break;
                case RefreshGate::HeadEditorHandoff::kNone:
                    break;
            }

            if (a_event->opening) {
                TakeOpenReading();
            }

            if (RefreshGate::ShouldReassertAfterHeadEditor(
                    isHeadEditor, a_event->opening, session.DrivesPlayerHairTint())) {
                spdlog::debug("HeadEditorSink: head editor closed with an outfit hair "
                              "colour active - re-asserting.");
                session.ReassertPlayerHairColor();
            }

            if (!a_event->opening) {
                if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
                    MakeupApi::NoteHeadEditorClosed(player);
                }
            }

            if (!a_event->opening) {
                if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
                    OverlayBaseline::SyncFromStore(player);
                    MakeupBaseline::SyncFromList(player);
                    MakeupApi::SyncSavedLayers(player, true);
                    MakeupApi::DumpSavedLayers(player, "editor-close, after the mirror");
                    MakeupApi::NoteEditorClosed(player);
                }
            }

            if (!a_event->opening) {
                PaintScrape::OnRaceMenuClosed();
            }
        }

        struct Sink : RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent*               a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                // BSTEventSink contract: never throw into the engine.
                try {
                    Handle(a_event);
                } catch (const std::exception& e) {
                    spdlog::error("HeadEditorSink threw: {}", e.what());
                } catch (...) {
                    spdlog::error("HeadEditorSink threw a non-standard exception.");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        Sink g_sink;
    }  // namespace

    void Register() {
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&g_sink);
            spdlog::debug("HeadEditorSink: registered (re-assert hair colour after the "
                         "character editor repaints it).");
        }
    }

    void Forget() {
        g_open = OpenReading{};
    }
}  // namespace OS::HeadEditorSink
