#include "StyleCatalog.h"

#include "Collection.h"
#include "CrashGuard.h"
#include "Favorites.h"
#include "Mannequin.h"
#include "PreviewSwapCapture.h"
#include "REAugments.h"
#include "RecentMods.h"
#include "Settings.h"
#include "SlotMask.h"
#include "StyleRef.h"
#include "FUCK/FUCK_API.h"  // the reason's wording

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <utility>

namespace OS {
    namespace {
        bool ContainsCI(std::string_view a_hay, std::string_view a_needle) {
            if (a_needle.empty()) {
                return true;
            }
            const auto lower = [](char a_c) {
                return std::tolower(static_cast<unsigned char>(a_c));
            };
            const auto it = std::search(a_hay.begin(), a_hay.end(), a_needle.begin(),
                                        a_needle.end(),
                                        [&](char a, char b) { return lower(a) == lower(b); });
            return it != a_hay.end();
        }

        // WEAP and AMMO both inherit TESModelTextureSwap, but only through their
        // concrete type - hence the As<> dispatch. nullptr = not a weapon form.
        RE::TESModelTextureSwap* WeaponSwapOf(RE::TESBoundObject* a_form) {
            if (auto* weap = a_form ? a_form->As<RE::TESObjectWEAP>() : nullptr) {
                return weap;
            }
            if (auto* ammo = a_form ? a_form->As<RE::TESAmmo>() : nullptr) {
                return ammo;
            }
            return nullptr;
        }

        std::string WeaponLookKey(RE::TESModelTextureSwap* a_swap) {
            if (!a_swap) {
                return {};
            }
            const char* path = a_swap->GetModel();
            std::string key  = path ? path : "";
            std::ranges::transform(key, key.begin(), [](char a_c) {
                return static_cast<char>(std::tolower(static_cast<unsigned char>(a_c)));
            });
            if (!a_swap->alternateTextures) {
                return key;  // no swap: the bare NIF is the whole look
            }
            for (std::uint32_t i = 0; i < a_swap->numAlternateTextures; ++i) {
                const auto& alt = a_swap->alternateTextures[i];
                key += '\x1e';
                key += std::to_string(alt.textureSet ? alt.textureSet->GetFormID() : 0u);
                key += '\x1f';
                key += std::to_string(alt.index3D);
                key += '\x1f';
                key += alt.name3D.c_str() ? alt.name3D.c_str() : "";
            }
            return key;
        }
    }

    bool IsBoltAmmo(RE::TESAmmo* a_ammo) {
        return a_ammo &&
               a_ammo->GetRuntimeData().data.flags.none(RE::AMMO_DATA::Flag::kNonBolt);
    }

    std::optional<WeaponClass> ClassOfWeaponForm(RE::TESForm* a_form) {
        if (!a_form) {
            return std::nullopt;
        }
        if (auto* weap = a_form->As<RE::TESObjectWEAP>()) {
            // animType 0 (hand-to-hand) and anything unmapped come back nullopt
            // from ClassFromAnimType - a WEAP is not automatically styleable.
            return ClassFromAnimType(static_cast<std::uint8_t>(weap->GetWeaponType()));
        }
        if (auto* ammo = a_form->As<RE::TESAmmo>()) {
            return ClassForAmmo(IsBoltAmmo(ammo));
        }
        return std::nullopt;  // torch (LIGH), shield (ARMO), anything else
    }

    StyleCatalog& StyleCatalog::GetSingleton() {
        static StyleCatalog instance;
        return instance;
    }

    void StyleCatalog::Build() {
        items_.clear();
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh) {
            spdlog::error("StyleCatalog: no TESDataHandler.");
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* skin   = player ? REAug::GetActorSkin(player) : nullptr;

        // Hygiene filter: a style must fit at least one playable race
        std::vector<RE::TESRace*> playableRaces;
        for (auto* race : dh->GetFormArray<RE::TESRace>()) {
            if (race && race->data.flags.any(RE::RACE_DATA::Flag::kPlayable)) {
                playableRaces.push_back(race);
            }
        }

        const std::string& diag      = Settings::GetSingleton().diagnosePlugin;
        const auto          diagMatch = [&](RE::TESObjectARMO* a_armo, const char* a_name) {
            if (diag.empty() || !a_armo) {
                return false;
            }
            if (a_name && ContainsCI(a_name, diag)) {
                return true;
            }
            auto* f = a_armo->GetFile(0);
            return f && ContainsCI(f->GetFilename(), diag);
        };
        const auto diagFate = [](RE::TESObjectARMO* a_armo, const char* a_name,
                                 const char* a_fate) {
            auto* f = a_armo ? a_armo->GetFile(0) : nullptr;
            spdlog::debug("[diag/catalog] {:08X} '{}' [{}] slot=0x{:X} type={} -> {}",
                         a_armo ? a_armo->GetFormID() : 0u, a_name ? a_name : "",
                         f ? f->GetFilename() : "?",
                         a_armo ? a_armo->GetSlotMask().underlying() : 0u,
                         a_armo ? static_cast<int>(a_armo->GetArmorType()) : -1, a_fate);
        };

        std::size_t raceRejected = 0;
        for (auto* armo : dh->GetFormArray<RE::TESObjectARMO>()) {
            if (!armo) {
                continue;
            }
            const char* name = armo->GetName();
            const bool  dhit = diagMatch(armo, name);
            if (!armo->GetPlayable()) {
                if (dhit) diagFate(armo, name, "DROP: not playable");
                continue;
            }
            if (!name || !*name) {
                if (dhit) diagFate(armo, name, "DROP: no display name");
                continue;
            }
            if (armo->armorAddons.empty()) {
                if (dhit) diagFate(armo, name, "DROP: no armor addons");
                continue;
            }
            if (armo == skin) {
                if (dhit) diagFate(armo, name, "DROP: is the player skin");
                continue;  // the naked body is not a style
            }
            const auto mask = armo->GetSlotMask().underlying();
            if (mask == 0 || (mask & ~kNeverStyleMask) == 0) {
                if (dhit) diagFate(armo, name, "DROP: no styleable slot");
                continue;
            }
            // A style must be able to render on some possible player: at least one addon must fit a playable race (the
            // engine's own check, armor-parent chain included)
            if (!playableRaces.empty()) {
                bool fits = false;
                for (auto* arma : armo->armorAddons) {
                    if (!arma) {
                        continue;
                    }
                    for (auto* race : playableRaces) {
                        if (arma->IsValidRace(race)) {
                            fits = true;
                            break;
                        }
                    }
                    if (fits) {
                        break;
                    }
                }
                if (!fits) {
                    ++raceRejected;
                    if (dhit) diagFate(armo, name, "DROP: no playable-race armature (IsValidRace)");
                    continue;
                }
            }
            StyleItem item;
            if (!StyleRef::Make(armo, item.key)) {
                if (dhit) diagFate(armo, name, "DROP: StyleRef::Make failed (no defining file)");
                continue;
            }
            item.form       = armo;
            item.name       = name;
            item.source     = item.key.modName;
            item.slotMask   = mask;
            item.primaryBit = PrimaryBitFor(mask);
            item.armorType  = static_cast<std::uint8_t>(armo->GetArmorType());
            if (const char* ed = armo->GetFormEditorID(); ed && *ed) {
                item.edid = ed;  // best-effort; a corroborating stem for set detection
            }
            if (dhit) diagFate(armo, name, "KEPT (entered catalog, pre-collapse)");
            items_.push_back(std::move(item));
        }

        const auto diagFormFate = [&](RE::TESBoundObject* a_form, const char* a_name,
                                      const char* a_fate) {
            if (diag.empty() || !a_form) {
                return;
            }
            auto* f = a_form->GetFile(0);
            if (!(a_name && ContainsCI(a_name, diag)) && !(f && ContainsCI(f->GetFilename(), diag))) {
                return;
            }
            spdlog::debug("[diag/catalog] {:08X} '{}' [{}] -> {}", a_form->GetFormID(),
                         a_name ? a_name : "", f ? f->GetFilename() : "?", a_fate);
        };

        // Shared tail for both weapon form types: everything past the
        // type-specific playable/class checks is identical.
        const auto addWeaponStyle = [&](RE::TESBoundObject* a_form, const char* a_name,
                                        WeaponClass a_class) {
            if (!a_name || !*a_name) {
                diagFormFate(a_form, a_name, "DROP: no display name");
                return;
            }
            auto*       swap  = WeaponSwapOf(a_form);
            const char* model = swap ? swap->GetModel() : nullptr;
            if (!model || !*model) {
                diagFormFate(a_form, a_name, "DROP: no model path");
                return;
            }
            StyleItem item;
            if (!StyleRef::Make(a_form, item.key)) {
                diagFormFate(a_form, a_name, "DROP: StyleRef::Make failed (no defining file)");
                return;
            }
            item.form        = a_form;
            item.name        = a_name;
            item.source      = item.key.modName;
            item.weaponClass = a_class;
            item.modelPaths.push_back(model);
            if (auto captured = PreviewSwapCapture::FromModel(*swap);
                !captured.empty()) {
                item.swaps.push_back(std::move(captured));
            }
            if (const char* ed = a_form->GetFormEditorID(); ed && *ed) {
                item.edid = ed;
            }
            diagFormFate(a_form, a_name, "KEPT (entered catalog, pre-collapse)");
            items_.push_back(std::move(item));
        };

        for (auto* weap : dh->GetFormArray<RE::TESObjectWEAP>()) {
            if (!weap) {
                continue;
            }
            const char* name = weap->GetName();
            if (!weap->GetPlayable()) {
                diagFormFate(weap, name, "DROP: not playable");
                continue;
            }
            const auto cls =
                ClassFromAnimType(static_cast<std::uint8_t>(weap->GetWeaponType()));
            if (!cls) {
                diagFormFate(weap, name, "DROP: no styleable weapon class (hand-to-hand?)");
                continue;
            }
            addWeaponStyle(weap, name, *cls);
        }

        for (auto* ammo : dh->GetFormArray<RE::TESAmmo>()) {
            if (!ammo) {
                continue;
            }
            const char* name = ammo->GetName();
            if (!ammo->GetPlayable()) {
                diagFormFate(ammo, name, "DROP: not playable");
                continue;
            }
            addWeaponStyle(ammo, name, ClassForAmmo(IsBoltAmmo(ammo)));
        }

        std::ranges::sort(items_, [](const StyleItem& a, const StyleItem& b) {
            return a.form->GetFormID() < b.form->GetFormID();
        });
        const auto addonKey = [](const StyleItem& it) {
            std::vector<RE::TESObjectARMA*> addons(it.Armo()->armorAddons.begin(),
                                                   it.Armo()->armorAddons.end());
            std::ranges::sort(addons);
            return addons;
        };
        std::vector<StyleItem>                                     unique;
        std::map<std::vector<RE::TESObjectARMA*>, std::size_t>     seen;
        std::map<std::pair<WeaponClass, std::string>, std::size_t> seenWeapon;  // (class, look)
        std::size_t                                                armorCollapsed  = 0;
        std::size_t                                                weaponCollapsed = 0;
        for (auto& it : items_) {
            // Two maps with unrelated iterator types, so the branch resolves
            // to (kept index, fresh?) rather than to an iterator.
            std::size_t keptAt = 0;
            bool        fresh  = false;
            if (it.IsWeapon()) {
                const auto [pos, ins] = seenWeapon.emplace(
                    std::pair{ *it.weaponClass, WeaponLookKey(WeaponSwapOf(it.form)) },
                    unique.size());
                keptAt = pos->second;
                fresh  = ins;
            } else {
                const auto [pos, ins] = seen.emplace(addonKey(it), unique.size());
                keptAt = pos->second;
                fresh  = ins;
            }
            if (fresh) {
                unique.push_back(std::move(it));
                continue;
            }
            unique[keptAt].variantIds.push_back(it.form->GetFormID());
            if (it.IsWeapon()) {
                ++weaponCollapsed;
            } else {
                ++armorCollapsed;
            }
            if (!diag.empty() && (ContainsCI(it.name, diag) || ContainsCI(it.source, diag))) {
                spdlog::debug("[diag/catalog] {:08X} '{}' [{}] -> drop: variant-collapsed "
                             "(same {} as a kept, lower-FormID style)",
                             it.form->GetFormID(), it.name, it.source,
                             it.IsWeapon() ? "class + look (model + texture swap)" : "addon set");
            }
        }
        items_ = std::move(unique);
        std::size_t armorKept  = 0;
        std::size_t weaponKept = 0;
        std::size_t ammoKept   = 0;
        for (const auto& it : items_) {
            if (!it.IsWeapon()) {
                ++armorKept;
            } else if (*it.weaponClass == WeaponClass::Arrows ||
                       *it.weaponClass == WeaponClass::Bolts) {
                ++ammoKept;
            } else {
                ++weaponKept;
            }
        }
        // Two collapse counts, not one: they answer different questions (a
        // shared addon set vs. a shared look).
        spdlog::info("StyleCatalog: indexed {} armor, {} weapon, {} ammo styles ({} armor "
                     "variants collapsed, {} weapon/ammo variants collapsed, {} fit no "
                     "playable race).",
                     armorKept, weaponKept, ammoKept, armorCollapsed, weaponCollapsed,
                     raceRejected);
        std::size_t weaponPaths = 0;
        for (const auto& it : items_) {
            if (it.IsWeapon() && it.HasPreviewScene()) {
                ++weaponPaths;
            }
        }
        spdlog::info("StyleCatalog: {} weapon/ammo style(s) carry a model path for the "
                     "preview grid.",
                     weaponPaths);

        lookIndex_.clear();
        lookIndex_.reserve(items_.size() + armorCollapsed + weaponCollapsed);
        for (std::size_t i = 0; i < items_.size(); ++i) {
            lookIndex_.emplace(items_[i].form->GetFormID(), i);
            for (const auto id : items_[i].variantIds) {
                lookIndex_.emplace(id, i);
            }
        }

        std::vector<std::string> sources;
        sources.reserve(items_.size());
        for (auto& it : items_) {
            it.isRecent = RecentMods::IsNewPlugin(it.source);
            sources.push_back(it.source);
        }
        RecentMods::CommitSeen(sources);
    }

    namespace {
        bool LookCollected(const StyleItem& a_it, const Collection& a_collection) {
            if (a_collection.Knows(a_it.form->GetFormID())) {
                return true;  // the common case: the representative itself
            }
            return std::ranges::any_of(a_it.variantIds, [&](RE::FormID a_id) {
                return a_collection.Knows(a_id);
            });
        }
    }

    bool LookIsNew(const StyleItem& a_item) {
        auto& collection = Collection::GetSingleton();
        if (!LookCollected(a_item, collection)) {
            return false;  // never owned: absent, not new
        }
        const auto acknowledged = [&](RE::FormID a_id) {
            return collection.Knows(a_id) && !collection.IsNew(a_id);
        };
        if (acknowledged(a_item.form->GetFormID())) {
            return false;
        }
        return !std::ranges::any_of(a_item.variantIds, acknowledged);
    }

    void AcknowledgeLook(const StyleItem& a_item) {
        auto& collection = Collection::GetSingleton();
        // Acknowledge ignores an id the collection does not know, so this is a
        // walk rather than a filtered walk.
        collection.Acknowledge(a_item.form->GetFormID());
        for (const auto id : a_item.variantIds) {
            collection.Acknowledge(id);
        }
    }

    bool StyleCatalog::IsLookCollected(RE::FormID a_formID) const {
        auto& collection = Collection::GetSingleton();
        if (const auto it = lookIndex_.find(a_formID); it != lookIndex_.end()) {
            return LookCollected(items_[it->second], collection);
        }
        // Not indexed (dropped by a Build() filter, or not a style form at
        // all): the record is all we can speak for.
        return collection.Knows(a_formID);
    }

    namespace {
        int PlayerSexIdx() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return StyleCatalog::SexIdxOf(player ? player->GetActorBase() : nullptr);
        }
        const char* RaceEdid(RE::TESRace* a_race) {
            if (!a_race) {
                return "(none)";
            }
            const char* edid = a_race->GetFormEditorID();
            return edid && *edid ? edid : "(unnamed)";
        }
        const RE::TESModelTextureSwap* EffectiveBipedModel(RE::TESObjectARMA* a_arma,
                                                           int a_sexIdx) {
            if (!a_arma) {
                return nullptr;
            }
            const auto& own     = a_arma->bipedModels[a_sexIdx];
            const char* ownPath = own.GetModel();
            if (ownPath && *ownPath) {
                return &own;
            }
            if (a_sexIdx == RE::SEXES::kFemale) {
                const auto& male     = a_arma->bipedModels[RE::SEXES::kMale];
                const char* malePath = male.GetModel();
                if (malePath && *malePath) {
                    return &male;
                }
            }
            return nullptr;
        }
    }

    int StyleCatalog::SexIdxOf(RE::TESNPC* a_npc) {
        return (a_npc && a_npc->GetSex() == RE::SEXES::kFemale) ? RE::SEXES::kFemale
                                                                 : RE::SEXES::kMale;
    }

    FitReason StyleCatalog::EvaluateFitFor(RE::TESObjectARMO* a_armo, RE::TESRace* a_race,
                                            int a_sexIdx) {
        if (!a_armo || !a_race) {
            return FitReason::kFits;  // fail open - never a false red
        }
        // The armour race counts too, and asking only about the literal race was wrong by four styles in ten
        RE::TESRace* const armorRace = a_race->armorParentRace;
        const auto         validFor  = [&](RE::TESObjectARMA* a_arma) {
            return a_arma->IsValidRace(a_race) ||
                   (armorRace && armorRace != a_race && a_arma->IsValidRace(armorRace));
        };
        bool anyRaceValid = false;
        for (auto* arma : a_armo->armorAddons) {
            if (!arma || !validFor(arma)) {
                continue;
            }
            anyRaceValid = true;
            if (EffectiveBipedModel(arma, a_sexIdx)) {
                return FitReason::kFits;  // the engine has a model to wear
            }
        }
        // A race-valid armature with no model the engine would fall back to is exclusive to the other sex - trying it
        // on renders nothing
        return anyRaceValid ? FitReason::kNoSex : FitReason::kNoRace;
    }

    FitReason StyleCatalog::EvaluateFit(RE::TESObjectARMO* a_armo) {
        auto* player = RE::PlayerCharacter::GetSingleton();
        return EvaluateFitFor(a_armo, player ? player->GetRace() : nullptr, PlayerSexIdx());
    }

    void StyleCatalog::CollectArmourPaths(
        RE::TESObjectARMO* a_armo, RE::TESRace* a_race, int a_sexIdx,
        std::vector<std::string>& a_out,
        std::vector<std::vector<PreviewGrid::TextureSwapEntry>>& a_swaps) {
        a_out.clear();
        a_swaps.clear();
        if (!a_armo || !a_race) {
            return;
        }
        RE::TESRace* const armorRace = a_race->armorParentRace;
        bool               anySwap   = false;
        for (auto* arma : a_armo->armorAddons) {
            if (!arma) {
                continue;
            }
            const bool raceValid =
                arma->IsValidRace(a_race) ||
                (armorRace && armorRace != a_race && arma->IsValidRace(armorRace));
            if (!raceValid) {
                continue;
            }
            if (const auto* model = EffectiveBipedModel(arma, a_sexIdx)) {
                a_out.emplace_back(model->GetModel());
                a_swaps.push_back(PreviewSwapCapture::FromModel(*model));
                anySwap = anySwap || !a_swaps.back().empty();
            }
        }
        // Absent-when-empty: a scene with no swap anywhere must not carry a sized vector, so the disk key cannot grow a
        // stray suffix and the byte-identity pin holds structurally
        if (!anySwap) {
            a_swaps.clear();
        }
    }

    std::string StyleCatalog::FitReasonText(FitReason a_reason) {
        switch (a_reason) {
            case FitReason::kNoSex:
                return GetSingleton().fitSexIdx_ == RE::SEXES::kFemale ? "$MFR_FitNoFemale"_T : "$MFR_FitNoMale"_T;
            case FitReason::kCrashed:
                return "$MFR_FitCrashed"_T;
            default:  // kNoRace (and kFits, which never shows a tooltip)
                {
                    char buf[256]{};
                    std::snprintf(buf, sizeof(buf), "$MFR_FitNoRace"_T, GetSingleton().FitRaceName());
                    return buf;
                }
        }
    }

    void StyleCatalog::RefreshFitFor(RE::TESRace* a_race, int a_sexIdx) {
        fitRace_   = a_race;
        fitSexIdx_ = a_sexIdx;
        auto* player        = RE::PlayerCharacter::GetSingleton();
        fitSubjectIsPlayer_ = player && a_race == player->GetRace() && a_sexIdx == PlayerSexIdx();
        if (!a_race) {
            Mannequin::Clear();
            return;
        }
        Mannequin::Refresh(fitSubjectIsPlayer_ && player ? REAug::GetActorSkin(player)
                                                         : a_race->skin,
                           a_race, a_sexIdx);
        std::size_t unfit     = 0;
        std::size_t noSex     = 0;
        std::size_t armorSeen = 0;
        for (auto& it : items_) {
            // A weapon has no armature to walk - it can only ever be kFits here.
            it.fitReason = it.IsWeapon() ? FitReason::kFits : EvaluateFitFor(it.Armo(), a_race, a_sexIdx);
            if (CrashGuard::IsCrasher(it.key)) {
                it.fitReason = FitReason::kCrashed;
            }
            it.fitsBody = it.fitReason == FitReason::kFits;
            if (!it.IsWeapon()) {
                if (it.fitReason == FitReason::kFits) {
                    CollectArmourPaths(it.Armo(), a_race, a_sexIdx, it.modelPaths,
                                       it.swaps);
                } else {
                    it.modelPaths.clear();
                    it.swaps.clear();
                }
            }
            // Counted over armor only, both sides of the ratio: this line reports the race/sex fit check, which weapons
            // do not take part in, and including them would dilute it toward zero as the catalog grows
            if (it.IsWeapon()) {
                continue;
            }
            ++armorSeen;
            if (!it.fitsBody) {
                ++unfit;
                if (it.fitReason == FitReason::kNoSex) {
                    ++noSex;
                }
            }
        }
        const char* edid = a_race->GetFormEditorID();
        auto* const armorRace = a_race->armorParentRace;
        const char* armorEdid = armorRace ? armorRace->GetFormEditorID() : nullptr;
        spdlog::info(
            "StyleCatalog: fit check vs race '{}' \"{}\" ({:08X}), armour race '{}', sex {}: {} of {} armour styles "
            "may not fit ({} wrong sex)",
                     edid && *edid ? edid : "?", a_race->GetName(), a_race->GetFormID(),
                     armorEdid && *armorEdid ? armorEdid
                     : armorRace             ? "(unnamed)"
                                             : "(none)",
                     a_sexIdx == RE::SEXES::kFemale ? "F" : "M", unfit, armorSeen, noSex);
        std::size_t armourPaths = 0;
        for (const auto& it : items_) {
            if (!it.IsWeapon() && it.HasPreviewScene()) {
                ++armourPaths;
            }
        }
        spdlog::info("StyleCatalog: {} armour style(s) carry a preview scene for this "
                     "target.",
                     armourPaths);
    }

    void StyleCatalog::RefreshFit() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        RefreshFitFor(player ? player->GetRace() : nullptr, PlayerSexIdx());
        // The skin identifies the body system independently of the race - a body mod can ride on custom races
        // (UBE_AllRace) or on a skin override; the pair answers which one this character uses
        if (player) {
            auto* skin = REAug::GetActorSkin(player);
            spdlog::info("StyleCatalog: player skin {:08X} '{}'.", skin ? skin->GetFormID() : 0,
                         skin && skin->GetFormEditorID() ? skin->GetFormEditorID() : "?");
        }
    }

    void StyleCatalog::EnsureFitCurrent() {
        // Only self-heals the PLAYER's cache after a live race change (RaceMenu)
        if (!fitSubjectIsPlayer_) {
            spdlog::info("StyleCatalog: fit cache check skipped, as the subject isn't the player (cached '{}')",
                         RaceEdid(fitRace_));
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* race   = player ? player->GetRace() : nullptr;
        const int sex = PlayerSexIdx();
        // Two sources for the race, and they are printed separately on purpose
        auto* const baseRace = player && player->GetActorBase()
                                   ? player->GetActorBase()->GetRace()
                                   : nullptr;
        const bool  stale    = race && (race != fitRace_ || sex != fitSexIdx_);
        spdlog::debug(
            "StyleCatalog: fit cache check: actor race '{}' ({:08X}), base race '{}' ({:08X}), sex {}; cached race "
            "'{}', sex {} -> {}",
                     RaceEdid(race), race ? race->GetFormID() : 0, RaceEdid(baseRace),
                     baseRace ? baseRace->GetFormID() : 0,
                     sex == RE::SEXES::kFemale ? "F" : "M", RaceEdid(fitRace_),
                     fitSexIdx_ == RE::SEXES::kFemale ? "F" : "M",
                     stale ? "REBUILDING" : "unchanged");
        if (stale) {
            RefreshFit();
        }
    }

    const char* StyleCatalog::FitRaceName() const {
        if (!fitRace_) {
            return "your race";
        }
        if (const char* full = fitRace_->GetName(); full && *full) {
            return full;
        }
        const char* edid = fitRace_->GetFormEditorID();
        return edid && *edid ? edid : "your race";
    }

    namespace {
        bool Matches(const StyleItem& a_it, std::string_view a_search, bool a_collectedOnly,
                     int a_armorType, bool a_favoritesOnly, const Collection& a_collection) {
            if (a_collectedOnly && !LookCollected(a_it, a_collection)) {
                return false;
            }
            if (a_favoritesOnly && !Favorites::IsFavorite(a_it.key)) {
                return false;
            }
            if (!a_it.IsWeapon() && a_armorType >= 0 &&
                a_it.armorType != static_cast<std::uint8_t>(a_armorType)) {
                return false;
            }
            return ContainsCI(a_it.name, a_search) || ContainsCI(a_it.source, a_search);
        }
    }

    std::vector<const StyleItem*> StyleCatalog::Query(std::uint32_t a_bit,
                                                      std::string_view a_search,
                                                      bool a_collectedOnly, int a_armorType,
                                                      bool a_favoritesOnly,
                                                      std::optional<WeaponClass> a_weaponClass) const {
        std::vector<const StyleItem*> out;
        auto&                         collection = Collection::GetSingleton();
        for (const auto& it : items_) {
            // A weapon query wants exactly its class; an armor query wants the
            // armor items on that slot bit. Neither dimension leaks.
            const bool dimension = a_weaponClass ? it.weaponClass == a_weaponClass
                                                 : (!it.IsWeapon() && it.primaryBit == a_bit);
            if (dimension &&
                Matches(it, a_search, a_collectedOnly, a_armorType, a_favoritesOnly, collection)) {
                out.push_back(&it);
            }
        }
        // Newly-added-plugin styles float to the top, then name-ascending.
        std::ranges::sort(out, [](const StyleItem* a, const StyleItem* b) {
            if (a->isRecent != b->isRecent) {
                return a->isRecent;
            }
            return a->name < b->name;
        });
        return out;
    }

    std::uint32_t StyleCatalog::MatchMask(std::string_view a_search, bool a_collectedOnly,
                                          int a_armorType, bool a_favoritesOnly,
                                          bool a_hideUnfit) const {
        std::uint32_t mask       = 0;
        auto&         collection = Collection::GetSingleton();
        for (const auto& it : items_) {
            // A weapon has no slot bit (primaryBit stays 0) - without this every
            // weapon would light bit 0 in the slot list.
            if (it.IsWeapon() || ((mask >> it.primaryBit) & 1u)) {
                continue;
            }
            if (a_hideUnfit && !it.fitsBody) {
                continue;
            }
            if (Matches(it, a_search, a_collectedOnly, a_armorType, a_favoritesOnly, collection)) {
                mask |= 1u << it.primaryBit;
            }
        }
        return mask;
    }

    std::uint32_t StyleCatalog::WeaponMatchMask(bool a_collectedOnly) const {
        std::uint32_t mask       = 0;
        auto&         collection = Collection::GetSingleton();
        for (const auto& it : items_) {
            if (!it.IsWeapon()) {
                continue;
            }
            const auto bit = static_cast<std::uint32_t>(*it.weaponClass);
            if (((mask >> bit) & 1u) == 0 && Matches(it, "", a_collectedOnly, -1, false, collection)) {
                mask |= 1u << bit;
            }
        }
        return mask;
    }
}  // namespace OS
