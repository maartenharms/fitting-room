#include "PCH.h"

#include "Persistence.h"

#include "BuildChannel.h"
#include "Collection.h"
#include "LookFaceTint.h"  // 'FTNT': the export a look's baked face lives in
#include "DefaultLook.h"  // 'DFLK': this save's default hair, eyes and brows
#include "DyeHistory.h"
#include "DyeUnlocks.h"
#include "HairColor.h"
#include "HeadEditorSink.h"  // the visit reading, dropped on revert
#include "HeadPart.h"  // 'HPBS': this save's captured pre-Fitting-Room parts
#include "NpcHair.h"
#include "JsonCodec.h"
#include "MeasuredGhosts.h"
#include "NpcAssignments.h"
#include "ObodyApi.h"
#include "OutfitDye.h"
#include "OutfitSession.h"
#include "PersistenceCodec.h"
#include "ProfileCapture.h"  // pending face waits abandon on revert
#include "CharacterSex.h"     // the sex a look states; the engine will not keep it
#include "MakeupBaseline.h"   // the player's tint list, saved the same way
#include "OverlayBaseline.h"  // the player's overlay art, saved as the look codec writes it
#include "ProfileCodec.h"
#include "RuleCodec.h"
#include "RuleStore.h"
#include "Settings.h"
#include "SharedCollection.h"
#include "SharedDyeUnlocks.h"
#include "MakeupApi.h"  // ReleaseSkinTone: the held tone must not cross into another character
#include "SkinApi.h"  // 'SKIN': the packs actors wear and the overrides written for them
#include "WorldWatch.h"

#if defined(FR_BODY_STUDIO)
#include "DefaultBody.h"
#include "FaceSliderHold.h"
#endif

#include <json/json.h>

#include <atomic>
#include <fstream>
#include <sstream>

namespace OS::Persistence {
    namespace {
        constexpr std::uint32_t kRecord   = 'LIBR';   // per-save outfit library (collections): this save's own outfits
        constexpr std::uint32_t kRecordKnown  = 'KNWN';  // appearance collection
        constexpr std::uint32_t kRecordKnownAck = 'KACK';
        constexpr std::uint32_t kRecordDyeAck = 'DACK';
        constexpr std::uint32_t kRecordActive = 'ACTV';  // active outfit name (per save)
        constexpr std::uint32_t kRecordNpc    = 'NPCO';  // per-save NPC/follower outfit assignments
        constexpr std::uint32_t kRecordBodyBase = 'BBAS';
        constexpr std::uint32_t kRecordHairBase = 'HCOL';
        constexpr std::uint32_t kRecordHeadBase = 'HPBS';
        constexpr std::uint32_t kRecordDyes = 'DYES';
        constexpr std::uint32_t kRecordDyeHistory = 'DYHI';
        constexpr std::uint32_t kRecordRule = 'RULE';
        constexpr std::uint32_t kRecordDefLook = 'DFLK';
        constexpr std::uint32_t kRecordDefBody = 'DFBD';
        constexpr std::uint32_t kRecordSkin = 'SKIN';
        constexpr std::uint32_t kRecordOvlBase = 'OVLB';
        constexpr std::uint32_t kRecordMkBase = 'MKUP';
        constexpr std::uint32_t kRecordSkinHold = 'SKTN';
        constexpr std::uint32_t kRecordSex = 'SEXF';
        constexpr std::uint32_t kRecordFaceTint = 'FTNT';
        // The engine's own face sliders, which it saves and then drops on the load of a character whose race is not the
        // base form's
        constexpr std::uint32_t kRecordFaceSliders = 'FSLD';
        constexpr std::uint32_t kCollectionVersion = 1;
        constexpr std::uint32_t kActiveVersion     = 1;
        constexpr std::uint32_t kBodyBaseVersion   = 1;
        constexpr std::uint32_t kHairBaseVersion   = 1;
        constexpr std::uint32_t kHeadBaseVersion   = 1;
        constexpr std::uint32_t kRuleVersion = 1;
        constexpr std::uint32_t kOvlBaseVersion = 1;
        constexpr std::uint32_t kMkBaseVersion  = 1;
        constexpr std::uint32_t kSkinHoldVersion = 1;
        constexpr std::uint32_t kSexVersion = 1;
        constexpr std::uint32_t kFaceTintVersion = 1;
        constexpr std::uint32_t kFaceSlidersVersion = 1;
        constexpr std::uint32_t kDefLookVersion = kDefaultLookVersion;
        constexpr std::uint32_t kDefBodyVersion = 1;
        // v2 adds the head rows; the codec names both layouts.
        constexpr std::uint32_t kSkinVersion    = kSkinLayout;

        const auto kLibraryPath = BuildChannel::DataPath("outfits.json");

        std::atomic<bool> g_savePending{ false };

        Json::Value LibraryToJson(const OutfitLibrary& a_lib) {
            Json::Value root;
            root["version"] = 1;
            Json::Value arr(Json::arrayValue);
            for (const auto& outfit : a_lib.All()) {
                arr.append(JsonCodec::OutfitToJson(outfit));
            }
            root["outfits"] = std::move(arr);
            return root;
        }

        bool JsonToLibrary(const Json::Value& a_root, OutfitLibrary& a_out) {
            if (!a_root.isObject() || a_root.get("version", 0).asInt() != 1 ||
                !a_root["outfits"].isArray()) {
                return false;
            }
            for (const auto& o : a_root["outfits"]) {
                Outfit parsed;
                if (!JsonCodec::JsonToOutfit(o, parsed)) {
                    continue;  // not an object: skip, never assert
                }
                const int idx = a_out.Create(parsed.name);
                if (idx < 0) {
                    break;  // saved-outfit cap
                }
                *a_out.At(static_cast<std::size_t>(idx)) = std::move(parsed);
            }
            return true;
        }

        void SaveLibraryFileNow() {
            const auto  lib  = OutfitSession::GetSingleton().SnapshotLibrary();
            const auto  root = LibraryToJson(lib);
            std::error_code ec;
            std::filesystem::create_directories(BuildChannel::DataRoot(), ec);
            const std::string tmp = kLibraryPath.string() + ".tmp";
            {
                std::ofstream out(tmp, std::ios::trunc);
                if (!out) {
                    spdlog::error("Persistence: cannot write {}.", tmp);
                    return;
                }
                Json::StreamWriterBuilder wb;
                wb["indentation"] = "  ";
                out << Json::writeString(wb, root);
            }
            std::filesystem::rename(tmp, kLibraryPath, ec);
            if (ec) {  // cross-volume or locked: fall back to copy
                std::filesystem::copy_file(tmp, kLibraryPath,
                                           std::filesystem::copy_options::overwrite_existing, ec);
                std::filesystem::remove(tmp, ec);
            }
            spdlog::debug("Persistence: outfits.json saved ({} outfits).", lib.Count());
        }

        bool LoadGlobalIntoSession() {
            std::error_code ec;
            if (!std::filesystem::exists(kLibraryPath, ec)) {
                OutfitSession::GetSingleton().OnLoad(OutfitLibrary{});
                return false;
            }
            std::ifstream           in(kLibraryPath);
            Json::Value             root;
            Json::CharReaderBuilder rb;
            std::string             errs;
            if (!in || !Json::parseFromStream(rb, in, &root, &errs)) {
                spdlog::error("Persistence: outfits.json unreadable ({}).",
                              errs.empty() ? "open failed" : errs);
                return false;
            }
            OutfitLibrary lib;
            if (!JsonToLibrary(root, lib)) {
                spdlog::error("Persistence: outfits.json rejected (wrong version/shape).");
                return false;
            }
            OutfitSession::GetSingleton().OnLoad(std::move(lib));
            return true;
        }

        bool WriteRecord(SKSE::SerializationInterface* a_intf, std::uint32_t a_type,
                         std::uint32_t a_version, const std::vector<std::byte>& a_bytes,
                         const char* a_what) {
            if (a_bytes.size() > kMaxRecordBytes) {
                spdlog::error(
                    "Persistence: encoded {} bytes is over the {}-byte cap, so {} isn't saved and is lost from this "
                    "save",
                              a_bytes.size(), kMaxRecordBytes, a_what);
                return false;
            }
            if (!a_intf->OpenRecord(a_type, a_version)) {
                spdlog::error("Persistence: OpenRecord failed; {} not saved.", a_what);
                return false;
            }
            const auto len = static_cast<std::uint32_t>(a_bytes.size());
            if (!a_intf->WriteRecordData(len) ||
                (len && !a_intf->WriteRecordData(a_bytes.data(), len))) {
                spdlog::error("Persistence: WriteRecordData failed; {} not saved.", a_what);
                return false;
            }
            return true;
        }

        void SaveCallback(SKSE::SerializationInterface* a_intf) {
            const auto lib = OutfitSession::GetSingleton().SnapshotLibrary();
            const auto libBytes = Encode(lib);
            if (WriteRecord(a_intf, kRecord, kCodecVersion, libBytes, "library")) {
                spdlog::info("Persistence: saved {} outfit(s) into the save (collection).",
                             lib.Count());
            }
            std::string activeName;
            if (const auto* active = lib.Active()) {
                activeName = active->name;
            }
            std::vector<std::byte> activeBytes(activeName.size());
            std::memcpy(activeBytes.data(), activeName.data(), activeName.size());
            if (WriteRecord(a_intf, kRecordActive, kActiveVersion, activeBytes, "active outfit")) {
                spdlog::info("Persistence: saved active outfit '{}'.",
                             activeName.empty() ? "(none)" : activeName);
            }
            if (ObodyApi::BaselineCaptured()) {
                const auto     base = ObodyApi::Baseline();
                std::vector<std::byte> baseBytes(base.size());
                std::memcpy(baseBytes.data(), base.data(), base.size());
                if (WriteRecord(a_intf, kRecordBodyBase, kBodyBaseVersion, baseBytes,
                                "OBody baseline")) {
                    spdlog::debug("Persistence: saved OBody baseline '{}'.",
                                  base.empty() ? "(none)" : base.c_str());
                }
            }
            if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
                const auto captured = HairColor::CapturedFor(player);
                if (captured.captured) {
                    const auto hairBytes =
                        EncodeHairBaseline(captured.modName, captured.localFormID);
                    if (WriteRecord(a_intf, kRecordHairBase, kHairBaseVersion, hairBytes,
                                    "hair colour baseline")) {
                        spdlog::debug("Persistence: saved hair colour baseline ('{}' {:06X}).",
                                      captured.modName, captured.localFormID);
                    }
                }
            }
            {
                std::vector<HeadPartBaselineRow> rows;
                for (const auto& c : HeadPart::SnapshotCaptures()) {
                    rows.push_back(HeadPartBaselineRow{ c.slot, c.modName, c.localFormID });
                }
                if (!rows.empty()) {
                    const auto headBytes = EncodeHeadPartBaseline(rows);
                    if (WriteRecord(a_intf, kRecordHeadBase, kHeadBaseVersion, headBytes,
                                    "head part baseline")) {
                        spdlog::debug("Persistence: saved {} head part baseline row(s).",
                                      rows.size());
                    }
                }
            }
            {
                const auto skinRows = SkinApi::Snapshot();
                if (!skinRows.empty()) {
                    const auto skinBytes = EncodeSkinRows(skinRows);
                    if (WriteRecord(a_intf, kRecordSkin, kSkinVersion, skinBytes, "skin packs")) {
                        std::size_t written = 0;
                        for (const auto& row : skinRows) {
                            written += row.skin.written.size();
                        }
                        spdlog::info("Persistence: saved skin rows for {} actor(s), {} override(s).",
                                     skinRows.size(), written);
                    }
                }
            }
            const auto known = Collection::GetSingleton().Encode();
            if (WriteRecord(a_intf, kRecordKnown, kCollectionVersion, known, "collection")) {
                spdlog::info("Persistence: saved {} bytes (appearance collection).", known.size());
            }
            {
                const auto seen = Collection::GetSingleton().EncodeAcked();
                if (WriteRecord(a_intf, kRecordKnownAck, kCollectionVersion, seen,
                                "collection seen-marks")) {
                    spdlog::debug("Persistence: saved {} bytes (collection seen-marks).",
                                  seen.size());
                }
            }
            {
                const auto looks = EncodeDefaultLooks(DefaultLook::Snapshot());
                if (WriteRecord(a_intf, kRecordDefLook, kDefLookVersion, looks,
                                "default looks")) {
                    spdlog::debug("Persistence: saved {} byte(s) of default looks.",
                                  looks.size());
                }
            }
            {
                bool female = false;
                if (CharacterSex::Held(female)) {
                    if (WriteRecord(a_intf, kRecordSex, kSexVersion,
                                    EncodeCharacterSex(female), "character sex")) {
                        spdlog::info("Persistence: saved this character's sex ({}).",
                                     female ? "female" : "male");
                    }
                }
            }
            {
                OS::FaceSliders sliders{};
                if (FaceSliderHold::Capture(RE::PlayerCharacter::GetSingleton(),
                                            sliders)) {
                    if (WriteRecord(a_intf, kRecordFaceSliders, kFaceSlidersVersion,
                                    EncodeFaceSliders(sliders), "face sliders")) {
                        spdlog::info("Persistence: saved this character's face "
                                     "sliders.");
                    }
                }
            }
            {
                std::string jslot;
                if (LookFaceTint::Held(jslot)) {
                    if (WriteRecord(a_intf, kRecordFaceTint, kFaceTintVersion,
                                    EncodeLookFaceTint(jslot), "look face tint")) {
                        spdlog::info("Persistence: saved the look's baked face '{}'.", jslot);
                    }
                }
            }
            {
                OverlayPlan::Rgb tint{};
                float            strength = 1.0f;
                if (MakeupApi::HeldSkinTone(tint, strength)) {
                    if (WriteRecord(a_intf, kRecordSkinHold, kSkinHoldVersion,
                                    EncodeSkinToneHold(tint.r, tint.g, tint.b, strength),
                                    "skin tone hold")) {
                        spdlog::info("Persistence: saved the held skin tone "
                                     "({},{},{}) at {:.3f}.",
                                     tint.r, tint.g, tint.b, strength);
                    }
                }
            }
            try {
                if (OverlayBaseline::HasAny()) {
                    ProfileCodec::Profile wrapper;
                    wrapper.name     = "overlay-baseline";
                    wrapper.overlays = OverlayBaseline::Snapshot();
                    Json::StreamWriterBuilder wb;
                    wb["indentation"] = "";  // co-save bytes, not a human-edited file
                    const auto json =
                        Json::writeString(wb, ProfileCodec::ProfileToJson(wrapper));
                    if (WriteRecord(a_intf, kRecordOvlBase, kOvlBaseVersion,
                                    EncodeOverlayBaseline(json), "overlay baseline")) {
                        spdlog::info("Persistence: saved the player's overlay art "
                                     "({} byte(s)).",
                                     json.size());
                    }
                }
            } catch (const std::exception& e) {
                spdlog::error("Persistence: overlay baseline not saved this time "
                              "({}); the previous record, if any, stands.",
                              e.what());
            } catch (...) {
                spdlog::error("Persistence: overlay baseline not saved this time "
                              "(unknown exception); the previous record, if any, "
                              "stands.");
            }
            try {
                if (MakeupBaseline::Recorded()) {
                    ProfileCodec::Profile wrapper;
                    wrapper.name   = "makeup-baseline";
                    wrapper.makeup = MakeupBaseline::Snapshot();
                    wrapper.character = MakeupBaseline::Who();
                    const auto worn   = wrapper.makeup->size();
                    Json::StreamWriterBuilder wb;
                    wb["indentation"] = "";  // co-save bytes, not a human-edited file
                    const auto json =
                        Json::writeString(wb, ProfileCodec::ProfileToJson(wrapper));
                    if (WriteRecord(a_intf, kRecordMkBase, kMkBaseVersion,
                                    EncodeOverlayBaseline(json), "makeup baseline")) {
                        spdlog::info("Persistence: saved the player's tint list "
                                     "({} byte(s), {}).",
                                     json.size(),
                                     worn == 0 ? std::string{ "a bare claim, nothing worn" }
                                               : fmt::format("{} worn entr{}", worn,
                                                             worn == 1 ? "y" : "ies"));
                    }
                }
            } catch (const std::exception& e) {
                spdlog::error("Persistence: makeup baseline not saved this time "
                              "({}); the previous record, if any, stands.",
                              e.what());
            } catch (...) {
                spdlog::error("Persistence: makeup baseline not saved this time "
                              "(unknown exception); the previous record, if any, "
                              "stands.");
            }
#if defined(FR_BODY_STUDIO)
            {
                const auto bodies = EncodeDefaultBodies(DefaultBody::Snapshot());
                if (WriteRecord(a_intf, kRecordDefBody, kDefBodyVersion, bodies,
                                "default bodies")) {
                    spdlog::debug("Persistence: saved {} byte(s) of default bodies.",
                                  bodies.size());
                }
            }
#endif
            std::vector<std::byte> dyeBytes;
            std::size_t            dyeCount  = 0;
            std::uint32_t          dyeCharge = 0;
            std::set<std::string> dyeIds;
            DyeUnlocks::With([&](DyeUnlockSet& a_set) {
                dyeBytes  = a_set.Encode();
                dyeCount  = a_set.Size();
                dyeCharge = a_set.Charge();
                dyeIds    = a_set.Ids();
            });
            const bool dyeWritten =
                WriteRecord(a_intf, kRecordDyes, kDyeUnlockVersion, dyeBytes, "dye unlocks");
            if (dyeWritten) {
                spdlog::debug("Persistence: wrote {} dye unlock(s), charge {}.", dyeCount,
                              dyeCharge);
            }
            if (dyeWritten) {
                SyncSharedDyeUnlocks("the save");
            }
            SyncSharedCollection("the save");
            {
                const auto seen = DyeUnlocks::EncodeAcked();
                if (WriteRecord(a_intf, kRecordDyeAck, kDyeUnlockVersion, seen,
                                "dye seen-marks")) {
                    spdlog::debug("Persistence: saved {} byte(s) of dye seen-marks.",
                                  seen.size());
                }
            }
            std::vector<std::byte> historyBytes;
            std::size_t            historyCount = 0;
            DyeHistory::With([&](DyeHistoryList& a_list) {
                historyCount = a_list.Size();
                if (historyCount != 0) {
                    historyBytes = a_list.Encode();
                }
            });
            if (historyCount != 0 &&
                WriteRecord(a_intf, kRecordDyeHistory, kDyeHistoryVersion, historyBytes,
                            "dye history")) {
                spdlog::debug("Persistence: wrote {} hand-picked colour(s).", historyCount);
            }
            const auto npcMap = OutfitSession::GetSingleton().SnapshotNpcAssignments();
            if (!npcMap.empty()) {
                const auto npcBytes = EncodeNpcAssignments(npcMap);
                if (WriteRecord(a_intf, kRecordNpc, kNpcRecordVersion, npcBytes,
                                "NPC assignments")) {
                    spdlog::info("Persistence: saved {} NPC assignment(s).", npcMap.size());
                }
            }
            try {
                const auto rules = RuleStore::Snapshot();
                const auto engineState = RuleStore::GetEngineState();

                RuleRecordFields fields;
                Json::StreamWriterBuilder wb;
                wb["indentation"] = "";  // compact: this is co-save bytes, not a human-edited file
                fields.rulesJson         = Json::writeString(wb, RuleCodec::RulesToJson(rules));
                fields.engineEnabled     = engineState.engineEnabled;
                fields.pinned            = engineState.pinned;
                fields.pinnedName        = engineState.pinnedName;
                fields.lastAppliedRuleId = engineState.lastAppliedRuleId;
                fields.disabledPackIds   = RuleStore::DisabledPackRuleIds();

                if (WriteRecord(a_intf, kRecordRule, kRuleVersion, EncodeRuleState(fields),
                                "rules")) {
                    spdlog::info(
                        "Persistence: saved {} rule(s) into the save ({}{}, {} pack override(s)).",
                        rules.size(), engineState.engineEnabled ? "engine on" : "engine off",
                        engineState.pinned ? ", pinned" : "", fields.disabledPackIds.size());
                }
            } catch (const std::exception& e) {
                spdlog::error("Persistence: building the rules record threw ({}); rules not "
                              "saved this time (previous co-save data kept).",
                              e.what());
            } catch (...) {
                spdlog::error(
                    "Persistence: building the rules record threw, so rules weren't saved this time and the previous "
                    "data is kept");
            }
        }

        void LoadCallback(SKSE::SerializationInterface* a_intf) {
            LoadGlobalIntoSession();

            RuleRecordFields ruleFields;
            bool             haveRuleRecord = false;

            DefaultLook::ClearAll();
            bool haveDefLookRecord = false;
#if defined(FR_BODY_STUDIO)
            DefaultBody::ClearAll();
            bool haveDefBodyRecord = false;
#endif

            std::uint32_t type = 0, version = 0, length = 0;
            while (a_intf->GetNextRecordInfo(type, version, length)) {
                if (type != kRecord && type != kRecordKnown && type != kRecordActive &&
                    type != kRecordNpc && type != kRecordBodyBase &&
                    type != kRecordHairBase && type != kRecordHeadBase &&
                    type != kRecordDyes && type != kRecordDyeHistory &&
                    type != kRecordRule && type != kRecordDefLook &&
                    type != kRecordDefBody && type != kRecordKnownAck &&
                    type != kRecordDyeAck && type != kRecordSkin &&
                    type != kRecordOvlBase && type != kRecordMkBase &&
                    type != kRecordSkinHold && type != kRecordSex &&
                    type != kRecordFaceTint &&
                    // Named here the day it was written, because this gate
                    // has eaten three records that were not.
                    type != kRecordFaceSliders) {
                    continue;
                }
                std::uint32_t len = 0;
                if (a_intf->ReadRecordData(len) != sizeof(len) || len > kMaxRecordBytes) {
                    spdlog::error("Persistence: bad record header; skipping.");
                    continue;
                }
                std::vector<std::byte> bytes(len);
                if (len && a_intf->ReadRecordData(bytes.data(), len) != len) {
                    spdlog::error("Persistence: truncated record; skipping.");
                    continue;
                }
                if (type == kRecordKnown) {
                    if (!Collection::GetSingleton().Decode(bytes, version)) {
                        spdlog::warn("Persistence: refused collection record (version {}).", version);
                    }
                    continue;
                }
                if (type == kRecordDyeAck) {
                    if (!DyeUnlocks::DecodeAcked(bytes, version)) {
                        spdlog::warn(
                            "Persistence: refused the dye seen-marks record (version {}), so no colour is marked new "
                            "this session",
                                     version);
                    }
                    continue;
                }
                if (type == kRecordKnownAck) {
                    if (!Collection::GetSingleton().DecodeAcked(bytes, version)) {
                        spdlog::warn(
                            "Persistence: refused the collection seen-marks record (version {}), so nothing is marked "
                            "new this session",
                                     version);
                    }
                    continue;
                }
                if (type == kRecordDyeHistory) {
                    bool        ok    = false;
                    std::size_t count = 0;
                    DyeHistory::With([&](DyeHistoryList& a_list) {
                        ok    = a_list.Decode(bytes, version);
                        count = a_list.Size();
                    });
                    if (!ok) {
                        spdlog::warn("Persistence: refused dye history record "
                                     "(version {}, {} bytes).",
                                     version, bytes.size());
                    } else {
                        spdlog::debug("Persistence: loaded {} hand-picked colour(s).", count);
                    }
                    continue;
                }
                if (type == kRecordDyes) {
                    bool          ok        = false;
                    std::size_t   dyeCount  = 0;
                    std::uint32_t dyeCharge = 0;
                    DyeUnlocks::With([&](DyeUnlockSet& a_set) {
                        ok        = a_set.Decode(bytes, version);
                        dyeCount  = a_set.Size();
                        dyeCharge = a_set.Charge();
                    });
                    if (!ok) {
                        spdlog::warn("Persistence: refused dye unlock record "
                                     "(version {}, {} bytes).",
                                     version, bytes.size());
                    } else {
                        spdlog::info("Persistence: loaded {} dye unlock(s) from the "
                                     "save, charge {}.",
                                     dyeCount, dyeCharge);
                    }
                    continue;
                }
                if (type == kRecordBodyBase) {
                    if (version == kBodyBaseVersion) {
                        const std::string base(reinterpret_cast<const char*>(bytes.data()),
                                               bytes.size());
                        ObodyApi::SetBaseline(base, true);
                        spdlog::info("Persistence: OBody baseline restored ('{}').",
                                     base.empty() ? "(none)" : base.c_str());
                    }
                    continue;
                }
                if (type == kRecordDefLook) {
                    haveDefLookRecord = true;
                    if (version == 1 || version == 2 || version == 3 ||
                        version == kDefLookVersion) {
                        std::vector<DefaultLookRecord> rows;
                        if (DecodeDefaultLooks(bytes, version, rows)) {
                            DefaultLook::Restore(rows);
                        } else {
                            spdlog::error(
                                "Persistence: the default-looks record didn't decode, so this save's character "
                                "defaults are lost");
                        }
                    } else {
                        spdlog::warn("Persistence: default-looks record version {} is not {}; "
                                     "skipped.",
                                     version, kDefLookVersion);
                    }
                    continue;
                }
                if (type == kRecordDefBody) {
#if defined(FR_BODY_STUDIO)
                    haveDefBodyRecord = true;
                    if (version == kDefBodyVersion) {
                        std::vector<DefaultBodyRecord> rows;
                        if (DecodeDefaultBodies(bytes, rows)) {
                            DefaultBody::Restore(rows);
                        } else {
                            spdlog::error(
                                "Persistence: the default-bodies record didn't decode, so this save's default bodies "
                                "are lost");
                        }
                    } else {
                        spdlog::warn("Persistence: default-bodies record version {} is not {}; "
                                     "skipped.",
                                     version, kDefBodyVersion);
                    }
#else
                    spdlog::info(
                        "Persistence: this save has default bodies and this build has no Body Studio, so they're "
                        "ignored and dropped on the next save");
#endif
                    continue;
                }
                if (type == kRecordHairBase) {
                    if (version == kHairBaseVersion) {
                        HairColor::CapturedColor captured;
                        captured.captured =
                            DecodeHairBaseline(bytes, captured.modName, captured.localFormID);
                        if (captured.captured) {
                            HairColor::SeedCaptured(RE::PlayerCharacter::GetSingleton(),
                                                    captured);
                            spdlog::info("Persistence: hair colour baseline restored "
                                         "('{}' {:06X}).",
                                         captured.modName, captured.localFormID);
                        } else {
                            spdlog::warn("Persistence: malformed hair colour baseline "
                                         "record; ignoring it.");
                        }
                    }
                    continue;
                }
                if (type == kRecordFaceSliders) {
                    if (version == kFaceSlidersVersion) {
                        OS::FaceSliders sliders{};
                        if (DecodeFaceSliders(bytes, sliders)) {
                            FaceSliderHold::Hold(sliders);
                            spdlog::info("Persistence: this save states the "
                                         "character's face sliders; they go back "
                                         "on the base after the load.");
                        } else {
                            spdlog::warn("Persistence: malformed face slider "
                                         "record; ignoring it.");
                        }
                    }
                    continue;
                }
                if (type == kRecordSex) {
                    if (version == kSexVersion) {
                        bool female = false;
                        if (DecodeCharacterSex(bytes, female)) {
                            CharacterSex::Hold(female);
                            spdlog::info("Persistence: this character's look says {}; "
                                         "held for the boundary to put back.",
                                         female ? "female" : "male");
                        } else {
                            spdlog::warn("Persistence: malformed character sex record; "
                                         "ignoring it.");
                        }
                    }
                    continue;
                }
                if (type == kRecordFaceTint) {
                    if (version == kFaceTintVersion) {
                        std::string jslot;
                        if (DecodeLookFaceTint(bytes, jslot)) {
                            LookFaceTint::Hold(jslot);
                            spdlog::info("Persistence: this character's face is baked into "
                                         "'{}'; held for the head build to put back.",
                                         jslot);
                        } else {
                            spdlog::warn("Persistence: malformed look face tint record; "
                                         "ignoring it.");
                        }
                    }
                    continue;
                }
                if (type == kRecordSkinHold) {
                    if (version == kSkinHoldVersion) {
                        std::uint8_t r = 0, g = 0, b = 0;
                        float        strength = 1.0f;
                        if (DecodeSkinToneHold(bytes, r, g, b, strength)) {
                            MakeupApi::HoldSkinTone(OverlayPlan::Rgb{ r, g, b }, strength);
                            spdlog::info("Persistence: restored the held skin tone "
                                         "({},{},{}) at {:.3f}. The reassert puts it "
                                         "back after each head build.",
                                         r, g, b, strength);
                        } else {
                            spdlog::warn("Persistence: malformed skin tone hold record; "
                                         "ignoring it.");
                        }
                    }
                    continue;
                }
                if (type == kRecordOvlBase) {
                    if (version == kOvlBaseVersion) {
                        try {
                            std::string json;
                            if (!DecodeOverlayBaseline(bytes, json)) {
                                spdlog::warn("Persistence: malformed overlay baseline "
                                             "record; ignoring it.");
                            } else if (json.empty()) {
                                spdlog::info("Persistence: the overlay baseline record "
                                             "is empty, so this character has had no "
                                             "overlay written by us.");
                            } else {
                                Json::Value  root;
                                Json::Reader reader;
                                ProfileCodec::ProfileParse parsed;
                                std::string                error;
                                if (!reader.parse(json, root) ||
                                    !ProfileCodec::ParseProfile(root, parsed, error)) {
                                    spdlog::warn("Persistence: the overlay baseline "
                                                 "record did not parse ({}); ignoring "
                                                 "it.",
                                                 error.empty() ? "bad JSON" : error);
                                } else if (!parsed.profile.overlays) {
                                    spdlog::warn("Persistence: the overlay baseline "
                                                 "record parsed with no overlays block; "
                                                 "ignoring it.");
                                } else {
                                    std::size_t layers = 0;
                                    for (const auto& entries :
                                         parsed.profile.overlays->byLocation) {
                                        layers += entries.size();
                                    }
                                    OverlayBaseline::Restore(*parsed.profile.overlays);
                                    spdlog::info(
                                        "Persistence: restored the player's overlay art ({} layer(s)), reasserted "
                                        "once skee restores its own",
                                        layers);
                                }
                            }
                        } catch (const std::exception& e) {
                            spdlog::error("Persistence: the overlay baseline record threw "
                                          "({}); ignoring it.",
                                          e.what());
                        } catch (...) {
                            spdlog::error("Persistence: the overlay baseline record threw; "
                                          "ignoring it.");
                        }
                    }
                    continue;
                }
                if (type == kRecordMkBase) {
                    if (version == kMkBaseVersion) {
                        try {
                            std::string json;
                            if (!DecodeOverlayBaseline(bytes, json)) {
                                spdlog::warn("Persistence: malformed makeup baseline "
                                             "record; ignoring it.");
                            } else if (json.empty()) {
                                spdlog::info("Persistence: the makeup baseline record "
                                             "is empty, so this character has had no "
                                             "tint written by us.");
                            } else {
                                Json::Value  root;
                                Json::Reader reader;
                                ProfileCodec::ProfileParse parsed;
                                std::string                error;
                                if (!reader.parse(json, root) ||
                                    !ProfileCodec::ParseProfile(root, parsed, error)) {
                                    spdlog::warn("Persistence: the makeup baseline "
                                                 "record did not parse ({}); ignoring "
                                                 "it.",
                                                 error.empty() ? "bad JSON" : error);
                                } else if (!parsed.profile.makeup) {
                                    MakeupBaseline::Restore({}, parsed.profile.character);
                                    spdlog::info(
                                        "Persistence: restored the player's tint list as a bare claim (nothing worn, "
                                        "{})",
                                        parsed.profile.character
                                            ? "stamped with its character"
                                            : "unstamped");
                                } else {
                                    MakeupBaseline::Restore(*parsed.profile.makeup,
                                                            parsed.profile.character);
                                    spdlog::info(
                                        "Persistence: restored the player's tint list "
                                        "({} worn entr{}, {}). It is re-asserted after "
                                        "skee restores its own copy.",
                                        parsed.profile.makeup->size(),
                                        parsed.profile.makeup->size() == 1 ? "y"
                                                                           : "ies",
                                        parsed.profile.character
                                            ? "stamped with its character"
                                            : "unstamped, an older build's record");
                                }
                            }
                        } catch (const std::exception& e) {
                            spdlog::error("Persistence: the makeup baseline record threw "
                                          "({}); ignoring it.",
                                          e.what());
                        } catch (...) {
                            spdlog::error("Persistence: the makeup baseline record threw; "
                                          "ignoring it.");
                        }
                    }
                    continue;
                }
                if (type == kRecordHeadBase) {
                    if (version == kHeadBaseVersion) {
                        std::vector<HeadPartBaselineRow> rows;
                        if (DecodeHeadPartBaseline(bytes, rows)) {
                            std::vector<HeadPart::Capture> captures;
                            captures.reserve(rows.size());
                            for (const auto& row : rows) {
                                captures.push_back(
                                    HeadPart::Capture{ row.slot, row.modName, row.localFormID });
                            }
                            HeadPart::AdoptCaptures(captures);
                        } else {
                            spdlog::warn(
                                "Persistence: malformed head part baseline record, so it's ignored and Base gear has "
                                "nothing to restore");
                        }
                    }
                    continue;
                }
                if (type == kRecordSkin) {
                    if (version <= kSkinVersion) {
                        std::vector<SkinRow> rows;
                        if (DecodeSkinRows(bytes, rows, version)) {
                            std::size_t written = 0, head = 0, bare = 0;
                            for (const auto& row : rows) {
                                written += row.skin.written.size();
                                head += row.skin.head.size();
                                bare += row.skin.bare.size();
                            }
                            spdlog::info(
                                "Persistence: loaded skin rows for {} actor(s), {} armour override(s), {} head "
                                "override(s), {} bare skin override(s) (v{})",
                                         rows.size(), written, head, bare, version);
                            SkinApi::Restore(std::move(rows));
                        } else {
                            spdlog::warn(
                                "Persistence: malformed skin record, so it's ignored and Default may leave some skin "
                                "overrides on");
                        }
                    } else {
                        spdlog::warn("Persistence: skin record v{} is newer than this build's "
                                     "v{}; ignoring it.",
                                     version, kSkinVersion);
                    }
                    continue;
                }
                if (type == kRecordActive) {
                    if (version == kActiveVersion) {
                        const std::string name(reinterpret_cast<const char*>(bytes.data()),
                                               bytes.size());
                        OutfitSession::GetSingleton().ActivateByName(name);
                    }
                    continue;
                }
                if (type == kRecordRule) {
                    if (version == kRuleVersion) {
                        RuleRecordFields parsed;
                        if (DecodeRuleState(bytes, parsed)) {
                            ruleFields     = std::move(parsed);
                            haveRuleRecord = true;
                        } else {
                            spdlog::warn("Persistence: refused rules record (malformed); this "
                                         "save's rules start empty and unpinned.");
                        }
                    } else {
                        spdlog::warn("Persistence: refused rules record (version {}, expected "
                                     "{}); this save's rules start empty and unpinned.",
                                     version, kRuleVersion);
                    }
                    continue;
                }
                if (type == kRecordNpc) {
                    NpcAssignmentMap npcMap;
                    if (DecodeNpcAssignments(bytes, version, npcMap)) {
                        spdlog::info("Persistence: loaded {} NPC assignment(s) from the save.",
                                     npcMap.size());
                        std::size_t outfits = 0;
                        std::size_t tinted  = 0;
                        for (const auto& [npcKey, rec] : npcMap) {
                            for (const auto& outfit : rec.library.All()) {
                                ++outfits;
                                if (outfit.hairTint.set) {
                                    ++tinted;
                                }
                            }
                        }
                        spdlog::info("Persistence: NPC payload carries {} outfit(s), {} with a "
                                     "hair colour (NPCO v{} -> LIBR v{}).",
                                     outfits, tinted, version, NpcoInnerLibrVersion(version));
                        OutfitSession::GetSingleton().OnNpcLoad(std::move(npcMap));
                    } else {
                        spdlog::warn(
                            "Persistence: refused NPC assignment record (version {}, {} bytes).",
                            version, len);
                    }
                    continue;
                }
                OutfitLibrary lib;
                if (!Decode(bytes, version, lib)) {
                    spdlog::warn("Persistence: refused library record (version {}, {} bytes).",
                                 version, len);
                    continue;
                }
                spdlog::info("Persistence: loaded {} outfit(s) from the save (collection).",
                             lib.All().size());
                std::size_t tinted = 0;
                for (const auto& outfit : lib.All()) {
                    if (outfit.hairTint.set) {
                        ++tinted;
                    }
                }
                if (const auto* active = lib.Active()) {
                    spdlog::info("Persistence: {} of them carry a hair colour; the active "
                                 "one is '{}' and it {}.",
                                 tinted, active->name,
                                 active->hairTint.set
                                     ? "carries one"
                                     : "does NOT, so a load-time reassert has nothing "
                                       "to put back");
                } else {
                    spdlog::debug(
                        "Persistence: {} of them carry a hair colour and no outfit is active, so the load reassert "
                        "has nothing to put back",
                                 tinted);
                }
                OutfitSession::GetSingleton().OnLoad(std::move(lib));
            }

            if (!haveDefLookRecord) {
                if (const auto n = DefaultLook::ImportLegacyFile(); n > 0) {
                    spdlog::info("Persistence: took {} default look(s) into this save from the "
                                 "old global file. They are this save's now.",
                                 n);
                }
            }
#if defined(FR_BODY_STUDIO)
            if (!haveDefBodyRecord) {
                if (const auto n = DefaultBody::ImportLegacyFile(); n > 0) {
                    spdlog::info("Persistence: took {} default body/bodies into this save from "
                                 "the old global file. They are this save's now.",
                                 n);
                }
            }
#endif

            Rules::RuleSet parsedRules;
            if (haveRuleRecord && !ruleFields.rulesJson.empty()) {
                try {
                    Json::Value              rulesRoot;
                    Json::CharReaderBuilder  rb;
                    std::string              jsonErrs;
                    std::istringstream       jsonIn(ruleFields.rulesJson);
                    std::string              parseError;
                    std::vector<std::string> warnings;
                    if (Json::parseFromStream(rb, jsonIn, &rulesRoot, &jsonErrs) &&
                        RuleCodec::JsonToRules(rulesRoot, parsedRules, parseError, &warnings)) {
                        for (const auto& w : warnings) {
                            spdlog::warn("Persistence: 'RULE' record: {}", w);
                        }
                        spdlog::info("Persistence: loaded {} rule(s) from the save.",
                                     parsedRules.size());
                    } else {
                        spdlog::warn(
                            "Persistence: 'RULE' record's rule set rejected ({}); this save's "
                            "rules start empty.",
                            parseError.empty() ? jsonErrs : parseError);
                        parsedRules.clear();
                    }
                } catch (const std::exception& e) {
                    spdlog::warn(
                        "Persistence: 'RULE' record's rule set threw while parsing ({}); this "
                        "save's rules start empty.",
                        e.what());
                    parsedRules.clear();
                } catch (...) {
                    spdlog::warn("Persistence: 'RULE' record's rule set threw a non-standard "
                                 "exception while parsing; this save's rules start empty.");
                    parsedRules.clear();
                }
            }
            RuleStore::OnSaveLoaded(std::move(parsedRules));

            RuleStore::EngineState engineState;
            if (haveRuleRecord) {
                engineState.engineEnabled     = ruleFields.engineEnabled;
                engineState.pinned            = ruleFields.pinned;
                engineState.pinnedName        = ruleFields.pinnedName;
                engineState.lastAppliedRuleId = ruleFields.lastAppliedRuleId;
            }
            RuleStore::SetEngineState(engineState);
            if (haveRuleRecord) {
                for (const auto& id : ruleFields.disabledPackIds) {
                    RuleStore::SetPackRuleEnabled(id, false);
                }
            }

            const auto npcSnapshot = OutfitSession::GetSingleton().RenderSnapshot();
            if (npcSnapshot && !npcSnapshot->empty()) {
                if (auto* task = SKSE::GetTaskInterface()) {
                    task->AddTask([npcSnapshot] {
                        try {
                            auto* processLists = RE::ProcessLists::GetSingleton();
                            if (!processLists) {
                                return;
                            }
                            std::size_t high    = 0;
                            std::size_t matched = 0;
                            processLists->ForEachHighActor(
                                [&](RE::Actor* a_actorPtr) -> RE::BSContainer::ForEachResult {
                                    if (!a_actorPtr) {
                                        return RE::BSContainer::ForEachResult::kContinue;
                                    }
                                    auto& a_actor = *a_actorPtr;
                                    ++high;
                                    if (const auto* base = a_actor.GetActorBase();
                                        base && npcSnapshot->contains(base->GetFormID())) {
                                        ++matched;
                                        spdlog::info(
                                            "Persistence: deferred NPC refresh queued for '{}' "
                                            "0x{:08X} (base 0x{:08X}).",
                                            a_actor.GetName(), a_actor.GetFormID(),
                                            base->GetFormID());
                                        OutfitSession::RequestRefreshActor(a_actor.GetHandle());
                                    }
                                    return RE::BSContainer::ForEachResult::kContinue;
                                });
                            spdlog::info(
                                "Persistence: deferred NPC refresh walked {} actor(s), matched {} of {} assigned",
                                high, matched, npcSnapshot->size());
                        } catch (const std::exception& e) {
                            spdlog::error("Persistence: deferred NPC refresh walk threw: {}",
                                          e.what());
                        } catch (...) {
                            spdlog::error(
                                "Persistence: deferred NPC refresh walk threw a non-standard "
                                "exception.");
                        }
                    });
                }
            }
            // Instruments: the list and the base's saved layers as our records
            // finish reading, before any converge.
            if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
                MakeupApi::DumpWorn(player, "load, after the records");
                MakeupApi::DumpSavedLayers(player, "load, after the records");
            }
        }

        void RevertCallback(SKSE::SerializationInterface*) {
            if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
                MakeupApi::DumpWorn(player, "revert, before the load");
                MakeupApi::DumpSavedLayers(player, "revert, before the load");
            }
            OverlayBaseline::Clear();
            MakeupBaseline::Clear();
            CharacterSex::RestoreBaseline(RE::PlayerCharacter::GetSingleton());
            CharacterSex::Clear();
            FaceSliderHold::RestoreBaseline(RE::PlayerCharacter::GetSingleton());
            FaceSliderHold::Clear();
            LookFaceTint::Clear();
            if (!Settings::GetSingleton().outfitsShared) {
                OutfitSession::GetSingleton().OnLoad(OutfitLibrary{});
                spdlog::info(
                    "Persistence: revert, so the outfit library resets to empty ([General] bOutfitsShared is off)");
            }
            OutfitSession::GetSingleton().OnRevert();
            OutfitSession::GetSingleton().OnNpcRevert();
            Collection::GetSingleton().Revert();
            DyeUnlocks::With([](DyeUnlockSet& a_set) { a_set.Clear(); });
            DyeUnlocks::ClearAcked();
            DyeHistory::With([](DyeHistoryList& a_list) { a_list.Clear(); });
            DefaultLook::ClearAll();
#if defined(FR_BODY_STUDIO)
            DefaultBody::ClearAll();
#endif
            RuleStore::OnRevert();
            WorldWatch::OnRevert();
            // The baseline belongs to the character, so it must not survive into another save
            ObodyApi::SetBaseline({}, false);
            HairColor::Clear();
            HeadPart::Clear();
            ProfileCapture::OnRevert();
            OutfitDye::Clear();
            NpcHair::Clear();
            HeadEditorSink::Forget();
            SkinApi::Revert();
            MeasuredGhosts::Clear();
            MakeupApi::ReleaseSkinTone();
        }
    }

    void Register() {
        const auto* ser = SKSE::GetSerializationInterface();
        ser->SetUniqueID(BuildChannel::kSerializationUniqueId);
        ser->SetSaveCallback(SaveCallback);
        ser->SetLoadCallback(LoadCallback);
        ser->SetRevertCallback(RevertCallback);
        spdlog::info("Persistence registered.");
    }

    void LoadLibraryFileAtStartup() {
        std::error_code ec;
        if (!std::filesystem::exists(kLibraryPath, ec)) {
            spdlog::info("Persistence: no outfits.json yet (fresh install).");
            return;
        }
        if (LoadGlobalIntoSession()) {
            spdlog::info("Persistence: global library loaded ({} outfits).",
                         OutfitSession::GetSingleton().SnapshotLibrary().Count());
        } else {
            spdlog::warn("Persistence: outfits.json present but not loaded (bad/empty); "
                         "it will not be overwritten until an outfit changes.");
        }
    }

    void QueueLibrarySave(bool a_pairRules) {
        if (g_savePending.exchange(true, std::memory_order_acq_rel)) {
            return;  // one save already queued
        }
        if (a_pairRules) {
            RuleStore::QueueMirrorSave(false);
        }

        auto* task = SKSE::GetTaskInterface();
        if (!task) {
            g_savePending.store(false, std::memory_order_release);
            SaveLibraryFileNow();  // startup edge: save inline
            return;
        }
        task->AddTask([] {
            g_savePending.store(false, std::memory_order_release);
            // Defensive: a background file save must never take the game down.
            try {
                SaveLibraryFileNow();
            } catch (const std::exception& e) {
                spdlog::error("SaveLibraryFileNow threw: {}", e.what());
            } catch (...) {
                spdlog::error("SaveLibraryFileNow threw a non-standard exception.");
            }
        });
    }

    void SyncSharedDyeUnlocks(const char* a_reason, bool a_publish) {
        if (!Settings::GetSingleton().dyeUnlocksShared) {
            spdlog::info("Dye unlocks: sharing is off ([General] bDyeUnlocksShared), so {} keeps its own colours",
                         a_reason);
            return;
        }
        const auto shared = SharedDyeUnlocks::Load();
        if (!shared) {
            spdlog::error("Dye unlocks: the shared file didn't read, so {} left it alone. Repair or delete {}",
                          a_reason, SharedDyeUnlocks::kFileName);
            return;
        }

        // ---- take -------------------------------------------------------
        SharedDyeUnlocks::MergeReport report;
        std::size_t                   held = 0;
        std::set<std::string>         mine;
        DyeUnlocks::With([&](DyeUnlockSet& a_set) {
            report = SharedDyeUnlocks::MergeInto(*shared, a_set);
            held   = a_set.Size();
            mine = a_set.Ids();
        });
        if (report.refused > 0) {
            // At this count the only reachable cause is the per-character cap.
            // Silence here would look exactly like a merge with nothing to add.
            spdlog::warn(
                "Dye unlocks: {} shared colour(s) refused, as this character's unlock set is full. They stay in the "
                "shared file",
                         report.refused);
        }

        auto       merged = *shared;
        if (a_publish) {
            merged.insert(mine.begin(), mine.end());
        }
        const auto added  = merged.size() - shared->size();
        if (added == 0 && report.gained == 0) {
            spdlog::info("Dye unlocks: shared file and this character already agree "
                         "({} colour(s) each way, {} held) at {}.",
                         shared->size(), held, a_reason);
            return;
        }
        if (added > 0 && !SharedDyeUnlocks::Save(merged)) {
            spdlog::error("Dye unlocks: couldn't write the shared file at {}. Colours are safe in the co-save",
                          a_reason);
            return;
        }
        spdlog::info("Dye unlocks: {} took {} colour(s) from the shared file and put {} "
                     "into it. This character holds {}; the file holds {}.",
                     a_reason, report.gained, added, held, merged.size());
    }

    void SyncSharedCollection(const char* a_reason, bool a_publish) {
        if (!Settings::GetSingleton().collectionShared) {
            spdlog::info("Collection: sharing is off ([General] bCollectionShared), so {} keeps its own looks",
                         a_reason);
            return;
        }
        const auto shared = SharedCollection::Load();
        if (!shared) {
            spdlog::error("Collection: the shared file didn't read, so {} left it alone. Repair or delete {}",
                          a_reason, SharedCollection::kFileName);
            return;
        }

        auto&      collection = Collection::GetSingleton();
        const auto gained     = collection.MergeSharedIds(*shared);

        auto merged = *shared;
        if (a_publish) {
            const auto mine = collection.SharedIds();
            merged.insert(mine.begin(), mine.end());
        }
        const auto added  = merged.size() - shared->size();
        if (added == 0 && gained == 0) {
            spdlog::info("Collection: shared file and this character already agree ({} "
                         "look(s) each way) at {}.",
                         shared->size(), a_reason);
            return;
        }
        if (added > 0 && !SharedCollection::Save(merged)) {
            spdlog::error("Collection: couldn't write the shared file at {}. Looks are safe in the co-save",
                          a_reason);
            return;
        }
        spdlog::info("Collection: {} took {} look(s) from the shared file and put {} into "
                     "it. This character knows {}; the file holds {}.",
                     a_reason, gained, added, collection.Size(), merged.size());
    }
}  // namespace OS::Persistence
