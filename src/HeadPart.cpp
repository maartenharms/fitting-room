#include "HeadPart.h"

#include "BipedPost.h"           // RestoreHeadPartPartitions: the parts[131-] restore
#include "HairColor.h"
#include "HeadPartPlan.h"
#include "OutfitDye.h"           // QueueRepaint: a head dye lives on geometry the swap replaces
#include "PreviewFilter.h"       // the scalp rule the scene resolution applies
#include "PreviewGrid.h"         // FoldPath, the subsystem's one fold
#include "PreviewSwapCapture.h"  // the TNAM capture
#include "StyleRef.h"            // Make, for the persistable half of a capture
#include "VersionCheck.h"        // IdOk: membership, not "REL gave me an address"

#include <algorithm>
#include <chrono>  // the mesh check's own budget and the ms it reports
#include <map>
#include <mutex>
#include <unordered_map>  // the extra-owner index (the extra flag is a lie)
#include <unordered_set>

namespace OS::HeadPart {
    namespace {
        std::mutex                                              g_lock;
        std::map<std::pair<RE::FormID, Slot>, RE::BGSHeadPart*> g_original;

        std::map<std::pair<RE::FormID, Slot>, std::uint32_t>    g_writes;

        // Both writers go through here, so a write can never land without being
        // counted. Called with g_lock not held.
        void CountWrite(RE::FormID a_actor, Slot a_slot) {
            std::scoped_lock l(g_lock);
            ++g_writes[{ a_actor, a_slot }];
        }

        RE::TESNPC* BaseOf(RE::Actor* a_actor) {
            return a_actor ? a_actor->GetActorBase() : nullptr;
        }

        [[nodiscard]] bool ListNamesActor(RE::BGSListForm* a_list, RE::TESRace* a_race) {
            if (!a_list || !a_race) {
                return false;
            }
            if (a_list->HasForm(a_race)) {
                return true;
            }
            auto* const armourRace = a_race->armorParentRace;
            return armourRace && armourRace != a_race && a_list->HasForm(armourRace);
        }

        // Is there any part of this type, anywhere in the load order, whose race list names this actor?
        [[nodiscard]] bool RaceListsSayNothing(RE::BGSHeadPart::HeadPartType a_wanted,
                                               RE::TESRace* a_race) {
            if (!a_race) {
                return false;  // no race to be silent about
            }
            static std::map<std::pair<std::uint32_t, RE::FormID>, bool> cache;
            const auto key = std::make_pair(static_cast<std::uint32_t>(a_wanted),
                                            a_race->GetFormID());
            if (const auto it = cache.find(key); it != cache.end()) {
                return it->second;
            }
            bool        silent = true;
            auto* const dh     = RE::TESDataHandler::GetSingleton();
            if (!dh) {
                return false;  // cannot tell, so leave the filter as it was
            }
            for (auto* part : dh->GetFormArray<RE::BGSHeadPart>()) {
                if (!part || part->type != a_wanted || !part->validRaces) {
                    continue;
                }
                if (ListNamesActor(part->validRaces, a_race)) {
                    silent = false;
                    break;
                }
            }
            cache[key] = silent;
            if (silent) {
                spdlog::debug("HeadPart: no {} part in the load order names race {:08X} or its "
                             "armour race, so the race filter is off for it.",
                             static_cast<std::uint32_t>(a_wanted), a_race->GetFormID());
            }
            return silent;
        }

        HeadPartPlan::Candidate CandidateFor(RE::BGSHeadPart* a_part,
                                             RE::BGSHeadPart::HeadPartType a_wanted,
                                             RE::TESRace* a_race) {
            using Flag = RE::BGSHeadPart::Flag;
            HeadPartPlan::Candidate c;
            c.typeMatches = a_part->type == a_wanted;
            c.playable    = a_part->flags.all(Flag::kPlayable);
            c.extraPart   = a_part->IsExtraPart();
            c.flagMale    = a_part->flags.all(Flag::kMale);
            c.flagFemale  = a_part->flags.all(Flag::kFemale);
            c.hasRaceList = a_part->validRaces != nullptr;
            c.raceListed  = c.hasRaceList && ListNamesActor(a_part->validRaces, a_race);
            c.raceListsSayNothing =
                c.hasRaceList && !c.raceListed && RaceListsSayNothing(a_wanted, a_race);
            return c;
        }

        RE::BGSHeadPart::HeadPartType EngineType(Kind a_kind) {
            using T = RE::BGSHeadPart::HeadPartType;
            switch (a_kind) {
                case Kind::kHair:       return T::kHair;
                case Kind::kEyes:       return T::kEyes;
                case Kind::kBrows:      return T::kEyebrows;
                case Kind::kFacialHair: return T::kFacialHair;
            }
            return T::kHair;
        }

        static_assert(
            static_cast<std::uint32_t>(RE::BGSHeadPart::HeadPartType::kTotal) ==
                HeadPartSlotPlan::kFirstCustomType,
            "the engine named a new head-part type; HeadPartSlotPlan::kFirstCustomType "
            "must follow it or that type will be treated as a discovered slot");

        std::string NameOf(RE::BGSHeadPart* a_part, std::string_view a_slotLabel) {
            if (!a_part) {
                return {};
            }
            if (const char* full = a_part->GetFullName(); full && *full) {
                return full;
            }
            if (const char* edid = a_part->GetFormEditorID(); edid && *edid) {
                return edid;
            }
            if (const char* model = a_part->GetModel(); model && *model) {
                std::string_view path{ model };
                if (const auto slash = path.find_last_of("\\/");
                    slash != std::string_view::npos) {
                    path.remove_prefix(slash + 1);
                }
                if (const auto dot = path.find_last_of('.'); dot != std::string_view::npos) {
                    path = path.substr(0, dot);
                }
                if (!path.empty()) {
                    return std::string{ path };
                }
            }
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%.*s %08X",
                          static_cast<int>(a_slotLabel.size()), a_slotLabel.data(),
                          a_part->GetFormID());
            return buf;
        }

        // The part's model plus each extra part's, one level, no recursion: chargen nests one level, and a cycle in
        // authored data must not hang the list build
        std::vector<std::string> ScenePathsOf(RE::BGSHeadPart* a_part) {
            std::vector<std::string> out;
            if (!a_part) {
                return out;
            }
            if (const char* m = a_part->GetModel(); m && *m) {
                out.emplace_back(m);
            }
            for (auto* extra : a_part->extraParts) {
                if (!extra) {
                    continue;
                }
                if (const char* m = extra->GetModel(); m && *m) {
                    if (PreviewFilter::IsScalpPath(PreviewGrid::FoldPath(m))) {
                        continue;
                    }
                    out.emplace_back(m);
                }
            }
            return out;
        }

        std::string SourceOf(RE::BGSHeadPart* a_part) {
            if (!a_part) {
                return {};
            }
            auto* const file = a_part->GetFile(0);
            if (!file) {
                return {};
            }
            return std::string{ file->GetFilename() };
        }

        constexpr REL::RelocationID kChangeActorHeadPart{ 26468, 27063 };

        bool LiveSwapAvailable() {
            static const bool s_ok = [] {
                if (OS::VersionCheck::IdOk(kChangeActorHeadPart)) {
                    return true;
                }
                spdlog::error(
                    "HeadPart: per-part swap id {} is missing from this Address Library, so head part changes fall "
                    "back to a full 3D reset",
                              kChangeActorHeadPart.id());
                return false;
            }();
            return s_ok;
        }

        void ChangeActorHeadPart(RE::Actor* a_actor, RE::BGSHeadPart* a_old,
                                 RE::BGSHeadPart* a_new) {
            using func_t = void (*)(RE::Actor*, RE::BGSHeadPart*, RE::BGSHeadPart*);
            static REL::Relocation<func_t> func{ kChangeActorHeadPart };
            func(a_actor, a_old, a_new);
        }

        const std::unordered_map<RE::BGSHeadPart*,
                                 std::vector<RE::BGSHeadPart*>>&
        ExtraOwnerIndex() {
            static const auto s_index = [] {
                std::unordered_map<RE::BGSHeadPart*,
                                   std::vector<RE::BGSHeadPart*>> index;
                if (auto* const dh = RE::TESDataHandler::GetSingleton()) {
                    for (auto* const part :
                         dh->GetFormArray<RE::BGSHeadPart>()) {
                        if (!part) {
                            continue;
                        }
                        for (auto* const extra : part->extraParts) {
                            if (extra) {
                                index[extra].push_back(part);
                            }
                        }
                    }
                }
                spdlog::debug("HeadPart: extra-owner index built, {} part(s) "
                             "are listed as somebody's extra.",
                             index.size());
                return index;
            }();
            return s_index;
        }

        std::uint32_t PruneOrphanedExtras(RE::Actor* a_actor) {
            auto* const npc = a_actor ? a_actor->GetActorBase() : nullptr;
            if (!npc || !npc->headParts || npc->numHeadParts <= 0) {
                return 0;
            }
            const auto& owners = ExtraOwnerIndex();
            std::vector<RE::BGSHeadPart*> list(npc->headParts,
                                               npc->headParts + npc->numHeadParts);
            // Extra-like = flagged or listed in anybody's extraParts.
            const auto extraLike = [&owners](RE::BGSHeadPart* a_part) {
                return a_part->IsExtraPart() || owners.contains(a_part);
            };
            std::vector<RE::BGSHeadPart*> mains;
            for (auto* const part : list) {
                if (part && !extraLike(part)) {
                    mains.push_back(part);
                }
            }
            const auto inList = [&list](RE::BGSHeadPart* a_part) {
                for (auto* const part : list) {
                    if (part == a_part) {
                        return true;
                    }
                }
                return false;
            };
            const auto legit = [&](RE::BGSHeadPart* a_extra) {
                if (const auto it = owners.find(a_extra); it != owners.end()) {
                    for (auto* const owner : it->second) {
                        if (inList(owner)) {
                            return true;
                        }
                    }
                    return false;
                }
                for (auto* const main : mains) {
                    for (auto* const extra : main->extraParts) {
                        if (extra == a_extra) {
                            return true;
                        }
                    }
                }
                return false;
            };
            std::uint32_t pruned = 0;
            for (auto* const part : list) {
                if (!part || !extraLike(part) || legit(part)) {
                    continue;
                }
                std::int8_t w = 0;
                for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
                    if (npc->headParts[i] != part) {
                        npc->headParts[w++] = npc->headParts[i];
                    }
                }
                npc->numHeadParts = w;
                if (LiveSwapAvailable() && a_actor->GetFaceNodeSkinned()) {
                    ChangeActorHeadPart(a_actor, part, nullptr);
                }
                ++pruned;
                spdlog::debug("HeadPart: pruned orphaned extra '{}' ({:08X}) left behind "
                             "by a replaced main.",
                             part->GetFormEditorID() ? part->GetFormEditorID()
                                                     : "(no edid)",
                             part->GetFormID());
            }
            return pruned;
        }

        void QueueRebuildAndRepaint(RE::Actor* a_actor, RE::BGSHeadPart* a_old,
                                    RE::BGSHeadPart* a_new) {
            if (!a_actor) {
                return;
            }
            const auto handle = a_actor->GetHandle();
            const auto work = [handle, a_old, a_new]() {
                auto  ptr   = handle.get();
                auto* actor = ptr.get();
                if (!actor) {
                    return;
                }
                if (LiveSwapAvailable() && actor->GetFaceNodeSkinned()) {
                    const auto t0 = std::chrono::steady_clock::now();
                    ChangeActorHeadPart(actor, a_old, a_new);
                    const auto ms =
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
                    spdlog::debug("HeadPart: actor {:08X} swapped part {:08X} -> {:08X} on the "
                                 "live face node in {:.1f} ms (no 3D reset).",
                                 actor->GetFormID(), a_old ? a_old->GetFormID() : 0u,
                                 a_new ? a_new->GetFormID() : 0u, ms);
                } else {
                    actor->DoReset3D(false);
                }
                PruneOrphanedExtras(actor);
                HairColor::Repaint(actor);
                OutfitDye::QueueRepaint(actor->GetHandle());
                BipedPost::RestoreHeadPartPartitions(actor, "swap-sync");
                BipedPost::QueueRestoreHeadPartPartitions(actor->GetHandle(),
                                                          "swap-queued");
                BipedPost::ArmHeadPartitionSettle(actor->GetHandle());
            };
            if (auto* task = SKSE::GetTaskInterface()) {
                task->AddTask(work);
            } else {
                work();  // no task interface (tests, early load): better than nothing
            }
        }
    }  // namespace

    const char* KindName(Kind a_kind) {
        switch (a_kind) {
            case Kind::kHair:       return "hair";
            case Kind::kEyes:       return "eyes";
            case Kind::kBrows:      return "brows";
            case Kind::kFacialHair: return "facial hair";
        }
        return "head part";
    }

    bool CanEdit(RE::Actor* a_actor) {
        return a_actor && a_actor->IsPlayerRef();
    }

    OfferKey OfferKeyFor(RE::Actor* a_actor) {
        OfferKey key;
        auto* const base = BaseOf(a_actor);
        if (!base) {
            return key;  // invalid, and Valid() says so
        }
        key.actor = a_actor->GetFormID();
        if (auto* const race = base->GetRace()) {
            key.race = race->GetFormID();
        }
        key.sex = static_cast<std::int32_t>(base->GetSex());
        return key;
    }

    std::optional<HeadPartPlan::Reject> WhyNotFor(RE::Actor* a_actor, Kind a_kind,
                                                  RE::BGSHeadPart* a_part) {
        auto* const base = BaseOf(a_actor);
        if (!base || !a_part) {
            return std::nullopt;
        }
        // The base's race, not Actor::GetRace(), for OfferKeyFor's reason: they are two answers and one can lag the
        // other
        return HeadPartPlan::Judge(
            CandidateFor(a_part, EngineType(a_kind), base->GetRace()),
            base->GetSex() == RE::SEX::kFemale);
    }

    Slot SlotOf(Kind a_kind) {
        return static_cast<Slot>(EngineType(a_kind));
    }

    const std::vector<HeadPartSlotPlan::Slot>& DiscoveredSlots() {
        static const std::vector<HeadPartSlotPlan::Slot> slots = [] {
            std::vector<HeadPartSlotPlan::Slot> out;
            auto* const                         dh = RE::TESDataHandler::GetSingleton();
            if (!dh) {
                return out;
            }
            std::map<Slot, std::size_t> at;
            for (auto* part : dh->GetFormArray<RE::BGSHeadPart>()) {
                if (!part) {
                    continue;
                }
                const auto type = static_cast<Slot>(part->type.get());
                if (!HeadPartSlotPlan::IsCustomType(type)) {
                    continue;
                }
                auto it = at.find(type);
                if (it == at.end()) {
                    it = at.emplace(type, out.size()).first;
                    out.push_back(HeadPartSlotPlan::Slot{ type, 0, {}, {} });
                }
                auto& slot = out[it->second];
                ++slot.parts;
                if (slot.plugin.empty() && !part->IsExtraPart()) {
                    slot.plugin = SourceOf(part);
                }
            }
            for (auto& slot : out) {
                slot.label = HeadPartSlotPlan::LabelFor(slot.type, {}, slot.plugin);
            }
            HeadPartSlotPlan::SortForDisplay(out);
            if (out.empty()) {
                spdlog::debug("HeadPart: no custom head-part slots in this load order.");
            } else {
                spdlog::debug("HeadPart: {} custom head-part slot(s) discovered.",
                             out.size());
                for (const auto& slot : out) {
                    spdlog::debug("HeadPart:   type {:>5}: {} part(s), '{}' from {}",
                                 slot.type, slot.parts, slot.label,
                                 slot.plugin.empty() ? "(no plugin)" : slot.plugin);
                }
            }
            return out;
        }();
        return slots;
    }

    std::string SlotName(Slot a_slot) {
        if (a_slot == SlotOf(Kind::kHair)) {
            return KindName(Kind::kHair);
        }
        if (a_slot == SlotOf(Kind::kEyes)) {
            return KindName(Kind::kEyes);
        }
        if (a_slot == SlotOf(Kind::kBrows)) {
            return KindName(Kind::kBrows);
        }
        if (a_slot == SlotOf(Kind::kFacialHair)) {
            return KindName(Kind::kFacialHair);
        }
        for (const auto& slot : DiscoveredSlots()) {
            if (slot.type == a_slot) {
                return slot.label;
            }
        }
        return HeadPartSlotPlan::LabelFor(a_slot, {}, {});
    }

    std::optional<HeadPartPlan::Reject> WhyNotForSlot(RE::Actor* a_actor, Slot a_slot,
                                                      RE::BGSHeadPart* a_part) {
        auto* const base = BaseOf(a_actor);
        if (!base || !a_part) {
            return std::nullopt;
        }
        return HeadPartPlan::Judge(
            CandidateFor(a_part, static_cast<RE::BGSHeadPart::HeadPartType>(a_slot),
                         base->GetRace()),
            base->GetSex() == RE::SEX::kFemale);
    }

    bool IsValidForSlot(RE::Actor* a_actor, Slot a_slot, RE::BGSHeadPart* a_part) {
        // An unreadable character answers false, as on the Kind route: this
        // gates a write, so "I could not tell" has to mean "do not".
        const auto why = WhyNotForSlot(a_actor, a_slot, a_part);
        return why && *why == HeadPartPlan::Reject::kNone;
    }

    bool IsValidFor(RE::Actor* a_actor, Kind a_kind, RE::BGSHeadPart* a_part) {
        const auto why = WhyNotFor(a_actor, a_kind, a_part);
        return why && *why == HeadPartPlan::Reject::kNone;
    }

    namespace {
        std::size_t g_resolveCalls = 0;    // cache misses, i.e. real work
        std::size_t g_resolveOpens = 0;    // stream constructions attempted
        std::size_t g_resolveSecond = 0;   // answered only by the second spelling
        std::size_t g_resolveSkipped = 0;  // offered unchecked, budget spent
        double      g_resolveMs = 0.0;

        [[nodiscard]] bool ModelResolves(std::string_view a_model, double& a_budgetMs) {
            static std::unordered_map<std::string, bool> cache;
            std::string key{ a_model };
            if (const auto it = cache.find(key); it != cache.end()) {
                return it->second;
            }
            if (a_budgetMs <= 0.0) {
                ++g_resolveSkipped;
                return true;
            }
            const auto start = std::chrono::steady_clock::now();
            const auto tryOpen = [](const std::string& a_path) {
                ++g_resolveOpens;
                RE::BSResourceNiBinaryStream s{ a_path.c_str() };
                return s.good();
            };
            const bool prefixed = key.size() >= 7 &&
                                  _strnicmp(key.c_str(), "meshes", 6) == 0 &&
                                  (key[6] == '\\' || key[6] == '/');
            bool ok = tryOpen(prefixed ? key : "meshes\\" + key);
            if (!ok) {
                ++g_resolveSecond;
                ok = tryOpen(prefixed ? key.substr(7) : key);
            }
            const double ms = std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - start)
                                  .count();
            a_budgetMs -= ms;
            g_resolveMs += ms;
            ++g_resolveCalls;
            cache.emplace(std::move(key), ok);
            return ok;
        }

        constexpr double kResolveBudgetMs = 20.0;
    }  // namespace

    std::vector<Entry> AvailableForSlot(RE::Actor* a_actor, Slot a_slot) {
        std::vector<Entry> out;
        auto* const        base = BaseOf(a_actor);
        if (!base) {
            return out;
        }
        auto* const dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            return out;
        }
        const auto  slotLabel = SlotName(a_slot);
        auto* const race      = base->GetRace();
        const bool  isFemale  = base->GetSex() == RE::SEX::kFemale;
        const auto  wanted = static_cast<RE::BGSHeadPart::HeadPartType>(a_slot);

        std::map<HeadPartPlan::Reject, std::size_t> rejected;
        std::size_t missingModel = 0;

        double budgetMs = kResolveBudgetMs;
        const auto callsBefore   = g_resolveCalls;
        const auto opensBefore   = g_resolveOpens;
        const auto secondBefore  = g_resolveSecond;
        const auto skippedBefore = g_resolveSkipped;
        const auto msBefore      = g_resolveMs;

        std::unordered_set<RE::FormID> seen;
        for (auto* part : dh->GetFormArray<RE::BGSHeadPart>()) {
            if (!part) {
                continue;
            }
            const auto c = CandidateFor(part, wanted, race);

            if (const auto why = HeadPartPlan::Judge(c, isFemale);
                why != HeadPartPlan::Reject::kNone) {
                if (why != HeadPartPlan::Reject::kWrongType) {
                    ++rejected[why];
                }
                continue;
            }
            if (!seen.insert(part->GetFormID()).second) {
                continue;
            }
            if (const char* m = part->GetModel(); m && *m && !ModelResolves(m, budgetMs)) {
                ++missingModel;
                continue;
            }
            Entry e{ part, NameOf(part, slotLabel), SourceOf(part),
                     ScenePathsOf(part) };
            if (const char* m = part->GetModel();
                m && *m && !e.modelPaths.empty()) {
                if (auto tnam = PreviewSwapCapture::FromTextureSet(part->textureSet);
                    !tnam.empty()) {
                    e.swaps.resize(e.modelPaths.size());
                    e.swaps[0] = std::move(tnam);
                }
            }
            out.push_back(std::move(e));
        }

        std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
            if (a.name != b.name) {
                return a.name < b.name;
            }
            return a.part->GetFormID() < b.part->GetFormID();
        });

        std::map<std::string, std::size_t> bySource;
        for (const auto& e : out) {
            ++bySource[e.source.empty() ? "(no plugin)" : e.source];
        }
        spdlog::debug("HeadPart: {} {} part(s) offered for actor {:08X}, from {} plugin(s).",
                     out.size(), slotLabel,
                     a_actor ? a_actor->GetFormID() : 0, bySource.size());
        for (const auto& [src, n] : bySource) {
            spdlog::debug("HeadPart:   {:>5} from {}", n, src);
        }
        for (const auto& [why, n] : rejected) {
            spdlog::debug("HeadPart:   {:>5} rejected, {}", n,
                         HeadPartPlan::ReasonName(why));
        }
        if (missingModel > 0) {
            spdlog::debug("HeadPart:   {:>5} rejected, model file not found", missingModel);
        }
        if (const auto calls = g_resolveCalls - callsBefore; calls > 0) {
            spdlog::debug(
                "HeadPart:   mesh check for {}: resolved {} mesh(es) in {:.1f} ms ({} open(s), {} on the second "
                "spelling), {} unchecked past the {:.0f} ms budget",
                         slotLabel, calls, g_resolveMs - msBefore,
                         g_resolveOpens - opensBefore, g_resolveSecond - secondBefore,
                         g_resolveSkipped - skippedBefore, kResolveBudgetMs);
        }
        return out;
    }

    RE::BGSHeadPart* CurrentForSlot(RE::Actor* a_actor, Slot a_slot) {
        auto* const base = BaseOf(a_actor);
        if (!base) {
            return nullptr;
        }
        return base->GetCurrentHeadPartByType(
            static_cast<RE::BGSHeadPart::HeadPartType>(a_slot));
    }

    bool ApplySlot(RE::Actor* a_actor, Slot a_slot, RE::BGSHeadPart* a_part) {
        auto* const base = BaseOf(a_actor);
        if (!base || !a_part) {
            return false;
        }
        const auto slotLabel = SlotName(a_slot);
        if (!CanEdit(a_actor)) {
            spdlog::warn(
                "HeadPart: won't change {} on actor {:08X}, as rebuilding a named NPC's head replaces their "
                "complexion. Followers use NpcHair's attach",
                         slotLabel, a_actor->GetFormID());
            return false;
        }
        auto* const current = CurrentForSlot(a_actor, a_slot);
        if (current == a_part) {
            return false;  // already wearing it; a rebuild would be pure cost
        }

        {
            std::scoped_lock l(g_lock);
            g_original.try_emplace({ a_actor->GetFormID(), a_slot }, current);
        }

        base->ChangeHeadPart(a_part);
        CountWrite(a_actor->GetFormID(), a_slot);

        QueueRebuildAndRepaint(a_actor, current, a_part);

        spdlog::debug("HeadPart: actor {:08X} {} '{}' -> '{}' ({:08X}), swap queued.",
                     a_actor->GetFormID(), slotLabel, NameOf(current, slotLabel),
                     NameOf(a_part, slotLabel), a_part->GetFormID());
        {
            const auto* const tri = a_part->morphs;
            const auto        name = [](const RE::TESModelTri& m) {
                return (m.model.empty()) ? "-" : m.model.c_str();
            };
            spdlog::debug("HeadPart:   morphs race='{}' default='{}' chargen='{}', model='{}'",
                         name(tri[RE::BGSHeadPart::MorphIndices::kRaceMorph]),
                         name(tri[RE::BGSHeadPart::MorphIndices::kDefaultMorph]),
                         name(tri[RE::BGSHeadPart::MorphIndices::kChargenMorph]),
                         a_part->GetModel() ? a_part->GetModel() : "");
        }
        return true;
    }

    RE::BGSHeadPart* PlaceholderForSlot(RE::Actor* a_actor, Slot a_slot) {
        auto* const base = BaseOf(a_actor);
        if (!base) {
            return nullptr;
        }
        auto* const dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            return nullptr;
        }
        auto* const race     = base->GetRace();
        const bool  isFemale = base->GetSex() == RE::SEX::kFemale;
        const auto  wanted   = static_cast<RE::BGSHeadPart::HeadPartType>(a_slot);
        RE::BGSHeadPart* best = nullptr;
        std::string      bestName;
        const auto       slotLabel = SlotName(a_slot);
        for (auto* part : dh->GetFormArray<RE::BGSHeadPart>()) {
            if (!part) {
                continue;
            }
            if (const char* m = part->GetModel(); m && *m) {
                continue;  // names a mesh, so it is a part rather than an absence
            }
            if (HeadPartPlan::Judge(CandidateFor(part, wanted, race), isFemale) !=
                HeadPartPlan::Reject::kNone) {
                continue;
            }
            auto name = NameOf(part, slotLabel);
            if (!best || name < bestName ||
                (name == bestName && part->GetFormID() < best->GetFormID())) {
                best     = part;
                bestName = std::move(name);
            }
        }
        return best;
    }

    bool RestoreSlot(RE::Actor* a_actor, Slot a_slot) {
        auto* const base = BaseOf(a_actor);
        if (!base) {
            return false;
        }
        const auto slotLabel = SlotName(a_slot);
        RE::BGSHeadPart* original = nullptr;
        {
            std::scoped_lock l(g_lock);
            const auto       it = g_original.find({ a_actor->GetFormID(), a_slot });
            if (it == g_original.end()) {
                return false;  // never touched this actor's part of this kind
            }
            original = it->second;
            g_original.erase(it);
        }
        if (!original) {
            if (auto* const none = PlaceholderForSlot(a_actor, a_slot)) {
                auto* const worn = CurrentForSlot(a_actor, a_slot);
                if (worn == none) {
                    return false;  // already wearing the absence
                }
                base->ChangeHeadPart(none);
                CountWrite(a_actor->GetFormID(), a_slot);
                QueueRebuildAndRepaint(a_actor, worn, none);
                spdlog::debug("HeadPart: actor {:08X} had NO {} part originally; wearing the "
                             "slot's placeholder '{}' ({:08X}) to say so, swap queued.",
                             a_actor->GetFormID(), slotLabel, NameOf(none, slotLabel),
                             none->GetFormID());
                return true;
            }
            spdlog::warn(
                "HeadPart: actor {:08X} had no {} part and the slot has no placeholder, so the current one stays",
                         a_actor->GetFormID(), slotLabel);
            return false;
        }
        if (!IsValidForSlot(a_actor, a_slot, original)) {
            spdlog::debug(
                "HeadPart: actor {:08X} wore '{}' before we changed their {}, but it's no longer offered, so it's "
                "dropped",
                         a_actor->GetFormID(), NameOf(original, slotLabel),
                         slotLabel);
            return false;
        }
        auto* const worn = CurrentForSlot(a_actor, a_slot);
        if (worn == original) {
            return false;  // already wearing it, same as ApplySlot's early return
        }
        base->ChangeHeadPart(original);
        CountWrite(a_actor->GetFormID(), a_slot);
        QueueRebuildAndRepaint(a_actor, worn, original);
        spdlog::debug("HeadPart: actor {:08X} {} restored to '{}' ({:08X}), swap queued.",
                     a_actor->GetFormID(), slotLabel,
                     NameOf(original, slotLabel), original->GetFormID());
        return true;
    }

    std::optional<Entry> CapturedFor(RE::Actor* a_actor, Kind a_kind) {
        if (!a_actor) {
            return std::nullopt;
        }
        std::scoped_lock l(g_lock);
        const auto       it = g_original.find({ a_actor->GetFormID(), SlotOf(a_kind) });
        if (it == g_original.end()) {
            return std::nullopt;
        }
        return Entry{ it->second, NameOf(it->second, KindName(a_kind)), SourceOf(it->second) };
    }

    bool HasCaptureSlot(RE::Actor* a_actor, Slot a_slot) {
        if (!a_actor) {
            return false;
        }
        std::scoped_lock l(g_lock);
        return g_original.contains({ a_actor->GetFormID(), a_slot });
    }

    bool HasCapture(RE::Actor* a_actor, Kind a_kind) {
        return HasCaptureSlot(a_actor, SlotOf(a_kind));
    }

    std::uint32_t WriteCountForSlot(RE::Actor* a_actor, Slot a_slot) {
        if (!a_actor) {
            return 0;
        }
        std::scoped_lock l(g_lock);
        const auto       it = g_writes.find({ a_actor->GetFormID(), a_slot });
        return it == g_writes.end() ? 0u : it->second;
    }

    void ReseedCaptureSlot(RE::Actor* a_actor, Slot a_slot) {
        auto* const base = BaseOf(a_actor);
        if (!base) {
            return;
        }
        // Read the actor outside the lock, exactly as ApplySlot does: g_lock guards the map and nothing in this module
        // holds it across engine work
        auto* const now = CurrentForSlot(a_actor, a_slot);

        const auto slotLabel = SlotName(a_slot);
        std::scoped_lock l(g_lock);
        const auto       it = g_original.find({ a_actor->GetFormID(), a_slot });
        if (it == g_original.end()) {
            return;
        }
        if (it->second == now) {
            return;
        }
        spdlog::debug("HeadPart: actor {:08X} {} baseline re-pointed at '{}' ({:08X}); "
                     "what they had before was '{}'.",
                     a_actor->GetFormID(), slotLabel, NameOf(now, slotLabel),
                     now ? now->GetFormID() : 0, NameOf(it->second, slotLabel));
        it->second = now;
    }

    std::vector<Entry> AvailableFor(RE::Actor* a_actor, Kind a_kind) {
        return AvailableForSlot(a_actor, SlotOf(a_kind));
    }

    RE::BGSHeadPart* CurrentFor(RE::Actor* a_actor, Kind a_kind) {
        return CurrentForSlot(a_actor, SlotOf(a_kind));
    }

    bool Apply(RE::Actor* a_actor, Kind a_kind, RE::BGSHeadPart* a_part) {
        return ApplySlot(a_actor, SlotOf(a_kind), a_part);
    }

    bool Restore(RE::Actor* a_actor, Kind a_kind) {
        return RestoreSlot(a_actor, SlotOf(a_kind));
    }

    std::uint32_t WriteCountFor(RE::Actor* a_actor, Kind a_kind) {
        return WriteCountForSlot(a_actor, SlotOf(a_kind));
    }

    void ReseedCapture(RE::Actor* a_actor, Kind a_kind) {
        ReseedCaptureSlot(a_actor, SlotOf(a_kind));
    }

    void Clear() {
        std::scoped_lock l(g_lock);
        g_original.clear();
        // The counts describe the character being torn down, and the sink that
        // reads them keys on the player's form id, which is 0x14 in every save.
        g_writes.clear();
    }

    std::vector<Capture> SnapshotCaptures() {
        auto* const player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return {};
        }
        const RE::FormID  id = player->GetFormID();
        std::vector<Capture> out;
        std::scoped_lock  l(g_lock);
        for (const auto& [key, part] : g_original) {
            if (key.first != id) {
                continue;
            }
            if (!part) {
                out.push_back(Capture{ key.second, std::string{}, 0u });
                continue;
            }
            StyleRefKey ref;
            if (!StyleRef::Make(part, ref)) {
                continue;
            }
            out.push_back(Capture{ key.second, std::move(ref.modName), ref.localFormID });
        }
        return out;
    }

    void AdoptCaptures(const std::vector<Capture>& a_rows) {
        auto* const player = RE::PlayerCharacter::GetSingleton();
        auto* const dh     = RE::TESDataHandler::GetSingleton();
        if (!player || !dh) {
            return;
        }
        const RE::FormID id = player->GetFormID();
        std::scoped_lock l(g_lock);
        for (const auto& row : a_rows) {
            if (row.modName.empty() && row.localFormID == 0) {
                g_original.insert_or_assign({ id, row.slot }, nullptr);
                continue;
            }
            auto* const part = dh->LookupForm<RE::BGSHeadPart>(row.localFormID, row.modName);
            if (!part) {
                spdlog::warn(
                    "HeadPart: this save's baseline for slot {} names '{}'|{:06X}, which no longer resolves, so it's "
                    "dropped",
                             row.slot, row.modName, row.localFormID);
                continue;
            }
            g_original.insert_or_assign({ id, row.slot }, part);
        }
        spdlog::debug("HeadPart: adopted {} baseline row(s) from this save.", a_rows.size());
    }

    SwitchSwapReport SwapSwitchedParts(
        RE::Actor* a_actor, const std::vector<RE::BGSHeadPart*>& a_preSwitchParts) {
        SwitchSwapReport report{};
        auto* const npc = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!npc || a_actor != RE::PlayerCharacter::GetSingleton()) {
            return report;
        }
        if (!LiveSwapAvailable() || !a_actor->GetFaceNodeSkinned() ||
            a_preSwitchParts.empty()) {
            return report;
        }
        report.available = true;
        std::vector<std::string> nodeNames;
        if (auto* const faceNode = a_actor->GetFaceNodeSkinned()) {
            for (const auto& child : faceNode->GetChildren()) {
                if (auto* const obj = child.get(); obj && obj->name.c_str()) {
                    nodeNames.emplace_back(obj->name.c_str());
                }
            }
        }
        const auto onNode = [&nodeNames](RE::BGSHeadPart* a_part) {
            const char* const edid = a_part ? a_part->GetFormEditorID() : nullptr;
            if (!edid || !*edid) {
                return false;
            }
            for (const auto& name : nodeNames) {
                if (_stricmp(name.c_str(), edid) == 0) {
                    return true;
                }
            }
            return false;
        };
        const auto& ownerIndex = ExtraOwnerIndex();
        const auto  isMainPart = [&ownerIndex](RE::BGSHeadPart* a_part) {
            return a_part && !a_part->IsExtraPart() &&
                   !ownerIndex.contains(a_part);
        };
        std::vector<RE::BGSHeadPart*> newMains;
        for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
            auto* const part = npc->headParts[i];
            if (isMainPart(part)) {
                newMains.push_back(part);
            }
        }
        std::vector<RE::BGSHeadPart*> oldMains;
        for (auto* const part : a_preSwitchParts) {
            if (isMainPart(part)) {
                oldMains.push_back(part);
            }
        }
        std::vector<bool> claimed(oldMains.size(), false);
        for (auto* const newPart : newMains) {
            RE::BGSHeadPart* old = nullptr;
            for (std::size_t j = 0; j < oldMains.size(); ++j) {
                if (!claimed[j] &&
                    oldMains[j]->type.underlying() == newPart->type.underlying()) {
                    claimed[j] = true;
                    old        = oldMains[j];
                    break;
                }
            }
            if (old == newPart || onNode(newPart)) {
                ++report.kept;
                continue;
            }
            ChangeActorHeadPart(a_actor, onNode(old) ? old : nullptr, newPart);
            ++report.swapped;
            // The swap owes a name: "1 swapped" alone could not say which
            // feature the switched head traded.
            spdlog::debug("HeadPart: switch swap {} '{}' -> '{}' (type {}).",
                         old && onNode(old) ? "replaced" : "added",
                         old ? old->GetFormEditorID() : "(nothing)",
                         newPart->GetFormEditorID(),
                         newPart->type.underlying());
        }
        for (std::size_t j = 0; j < oldMains.size(); ++j) {
            if (!claimed[j] && onNode(oldMains[j])) {
                ChangeActorHeadPart(a_actor, oldMains[j], nullptr);
                ++report.removed;
                spdlog::debug("HeadPart: switch removal '{}' (type {}).",
                             oldMains[j]->GetFormEditorID(),
                             oldMains[j]->type.underlying());
            }
        }
        report.removed += static_cast<int>(PruneOrphanedExtras(a_actor));
        return report;
    }
}  // namespace OS::HeadPart
