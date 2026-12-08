#include "SkinApi.h"

#include "MakeupApi.h"
#include "NpcIdentity.h"
#include "OverlayPlan.h"
#include "SkinPacks.h"
#include "SkinPlan.h"
#include "SkinRivals.h"  // kicked from the fit walk: the only place the paths exist

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../extern/RaceMenu/IPluginInterface.h"

#include <Windows.h>

namespace OS::SkinApi {
    namespace {
        IOverrideInterface*  g_override{ nullptr };
        IActorUpdateManager* g_updates{ nullptr };
        Status               g_status{ Status::kNotRequested };

        std::mutex                                                          g_lock;
        std::unordered_map<NpcKey, SkinPlan::ActorSkin, NpcKeyHash>         g_store;

        constexpr std::uint16_t kKeyTexture = 9;
        constexpr std::uint8_t  kSlotCount  = 8;
        constexpr std::uint8_t kSlotFaceTintComposite = 6;

        [[nodiscard]] TESObjectREFR* AsRaceMenuRef(RE::Actor* a_actor) {
            return reinterpret_cast<TESObjectREFR*>(a_actor);
        }
        [[nodiscard]] TESObjectARMO* AsRaceMenuArmor(RE::TESObjectARMO* a_armor) {
            return reinterpret_cast<TESObjectARMO*>(a_armor);
        }
        [[nodiscard]] TESObjectARMA* AsRaceMenuAddon(RE::TESObjectARMA* a_addon) {
            return reinterpret_cast<TESObjectARMA*>(a_addon);
        }
        [[nodiscard]] NiAVObject* AsRaceMenuObject(RE::NiAVObject* a_object) {
            return reinterpret_cast<NiAVObject*>(a_object);
        }

        [[nodiscard]] bool IsFemaleActor(RE::Actor* a_actor) {
            auto* const base = a_actor ? a_actor->GetActorBase() : nullptr;
            return base && base->IsFemale();
        }

        class SetString final : public IOverrideInterface::SetVariant {
        public:
            explicit SetString(std::string a_value) : m_value(std::move(a_value)) {}
            Type        GetType() override { return Type::String; }
            const char* String() override { return m_value.c_str(); }

        private:
            std::string m_value;
        };

        struct FormRef {
            std::string   mod;
            std::uint32_t local{ 0 };
        };

        [[nodiscard]] std::optional<FormRef> Describe(RE::TESForm* a_form) {
            if (!a_form) {
                return std::nullopt;
            }
            auto* const file = a_form->GetFile(0);
            if (!file) {
                return std::nullopt;
            }
            return FormRef{ std::string{ file->GetFilename() }, a_form->GetLocalFormID() };
        }

        template <class T>
        [[nodiscard]] T* Resolve(const std::string& a_mod, std::uint32_t a_local) {
            if (a_mod.empty()) {
                return nullptr;
            }
            auto* dh = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupForm<T>(a_local, a_mod) : nullptr;
        }

        // ---- the geometry walk ------------------------------------------------

        struct SkinShape {
            RE::BSGeometry*                   geometry{ nullptr };
            RE::BSLightingShaderMaterialBase* material{ nullptr };
        };

        void Walk(RE::NiAVObject* a_object, std::size_t& a_realCount,
                  std::vector<SkinShape>& a_out, bool a_skinFamilyOnly) {
            if (!a_object) {
                return;
            }
            if (auto* const geom = a_object->AsGeometry()) {
                const char* name = geom->name.c_str();
                if (!SkinPlan::IsOverlayNode(name ? name : "")) {
                    ++a_realCount;
                }
                auto* const lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(
                    geom->GetGeometryRuntimeData()
                        .shaderProperty
                        .get());
                auto* const material =
                    lighting ? static_cast<RE::BSLightingShaderMaterialBase*>(lighting->material)
                             : nullptr;
                const bool family =
                    !a_skinFamilyOnly ||
                    (material &&
                     material->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint);
                if (material && family && material->textureSet) {
                    a_out.push_back(SkinShape{ geom, material });
                }
                return;
            }
            if (auto* const node = a_object->AsNode()) {
                for (const auto& child : node->GetChildren()) {
                    Walk(child.get(), a_realCount, a_out, a_skinFamilyOnly);
                }
            }
        }

        template <class Rows>
        [[nodiscard]] std::string SlotList(const Rows& a_rows) {
            std::vector<std::uint8_t> slots;
            for (const auto& row : a_rows) {
                if (std::find(slots.begin(), slots.end(), row.slot) == slots.end()) {
                    slots.push_back(row.slot);
                }
            }
            std::sort(slots.begin(), slots.end());
            if (slots.empty()) {
                return "none";
            }
            std::string out;
            for (const auto slot : slots) {
                if (!out.empty()) {
                    out += ",";
                }
                out += std::to_string(static_cast<unsigned>(slot));
            }
            return out;
        }

        // ---- the one painter --------------------------------------------------

        std::size_t PaintAddon(RE::Actor* a_actor, const NpcKey& a_key,
                               const SkinPlan::Pack& a_pack, RE::TESObjectARMO* a_armor,
                               RE::TESObjectARMA* a_addon, RE::NiAVObject* a_object) {
            const auto armorRef = Describe(a_armor);
            const auto addonRef = Describe(a_addon);
            if (!armorRef || !addonRef) {
                return 0;  // a runtime armour cannot be remembered, so it is not written
            }

            std::size_t            realCount = 0;
            std::vector<SkinShape> shapes;
            Walk(a_object, realCount, shapes, false);
            if (shapes.empty()) {
                return 0;
            }

            auto* const refr   = AsRaceMenuRef(a_actor);
            const bool  female = IsFemaleActor(a_actor);
            auto* const armor  = AsRaceMenuArmor(a_armor);
            auto* const addon  = AsRaceMenuAddon(a_addon);

            std::size_t                    added = 0;
            std::vector<SkinPlan::Written> fresh;
            for (const auto& shape : shapes) {
                const char* geomName = shape.geometry->name.c_str();
                const auto  keys     = SkinPlan::NodeKeys(geomName ? geomName : "", realCount);
                for (std::uint8_t slot = 0; slot < kSlotCount; ++slot) {
                    if (!SkinPlan::IsSkinSlot(slot)) {
                        continue;
                    }
                    const char* current = shape.material->textureSet->GetTexturePath(
                        static_cast<RE::BSTextureSet::Texture>(slot));
                    if (!current || !*current) {
                        continue;
                    }
                    const auto match = SkinPlan::OwedMatch(a_pack, current);
                    if (match.empty()) {
                        continue;
                    }
                    for (const auto& key : keys) {
                        if (g_override->HasArmorOverride(refr, female, armor, addon,
                                                         key.c_str(), kKeyTexture, slot)) {
                            continue;
                        }
                        SetString value{ match };
                        g_override->AddArmorOverride(refr, female, armor, addon, key.c_str(),
                                                     kKeyTexture, slot, value);
                        ++added;
                        fresh.push_back(SkinPlan::Written{ armorRef->mod, armorRef->local,
                                                           addonRef->mod, addonRef->local, key,
                                                           slot, std::string{ current } });
                    }
                }
            }
            if (added == 0) {
                return 0;
            }

            {
                std::scoped_lock l(g_lock);
                auto&            row = g_store[a_key];
                for (auto& w : fresh) {
                    if (!SkinPlan::FindKey(row.written, w)) {
                        row.written.push_back(std::move(w));
                    }
                }
            }

            g_override->ApplyArmorOverrides(refr, armor, addon, AsRaceMenuObject(a_object), false);
            return added;
        }

        [[nodiscard]] RE::BSFaceGenNiNode* FaceNodeOf(RE::Actor* a_actor) {
            auto* const proc = a_actor ? a_actor->GetActorRuntimeData().currentProcess : nullptr;
            auto* const mid  = proc ? proc->middleHigh : nullptr;
            return mid ? mid->faceNodeSkinned : nullptr;
        }

        void WalkHead(RE::NiAVObject* a_object, std::vector<SkinShape>& a_out) {
            if (!a_object) {
                return;
            }
            if (auto* const geom = a_object->AsGeometry()) {
                const char* name     = geom->name.c_str();
                auto* const lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(
                    geom->GetGeometryRuntimeData()
                        .shaderProperty
                        .get());
                auto* const material =
                    lighting ? static_cast<RE::BSLightingShaderMaterialBase*>(lighting->material)
                             : nullptr;
                if (name && *name && material && material->textureSet) {
                    a_out.push_back(SkinShape{ geom, material });
                }
                return;
            }
            if (auto* const node = a_object->AsNode()) {
                for (const auto& child : node->GetChildren()) {
                    WalkHead(child.get(), a_out);
                }
            }
        }

        [[nodiscard]] std::string TruePathOf(std::string_view a_path);

        // The face's skin, not the eyes, brows, mouth or hairline beside it
        [[nodiscard]] bool IsFaceSkin(const SkinShape& a_shape) {
            const auto feature = a_shape.material->GetFeature();
            return feature == RE::BSShaderMaterial::Feature::kFaceGen ||
                   feature == RE::BSShaderMaterial::Feature::kFaceGenRGBTint;
        }

        // A face slot still showing one of our files that the current pack doesn't own and no row names: an older
        // pack's leftover. A slot with a row is the row's to put back, as the live slot lags a frame behind it
        std::size_t RepairHead(RE::Actor* a_actor, const SkinPlan::Pack* a_pack,
                               const std::vector<SkinPlan::HeadWritten>& a_rows) {
            std::vector<SkinShape> shapes;
            WalkHead(FaceNodeOf(a_actor), shapes);
            auto* const refr     = AsRaceMenuRef(a_actor);
            const bool  female   = IsFemaleActor(a_actor);
            std::size_t repaired = 0;
            for (const auto& shape : shapes) {
                const std::string        name = shape.geometry->name.c_str();
                std::vector<std::string> ownFiles;
                for (std::uint8_t slot = 0; slot < kSlotCount; ++slot) {
                    const char* path = shape.material->textureSet->GetTexturePath(
                        static_cast<RE::BSTextureSet::Texture>(slot));
                    if (path && *path && !SkinPlan::IsOwnFile(path)) {
                        ownFiles.emplace_back(path);
                    }
                }
                for (std::uint8_t slot = 0; slot < kSlotCount; ++slot) {
                    const char* current = shape.material->textureSet->GetTexturePath(
                        static_cast<RE::BSTextureSet::Texture>(slot));
                    // By what the pack carries, as a slot just painted still shows the old pack for a frame
                    if (!current || !SkinPlan::IsLeftover(a_pack, slot, IsFaceSkin(shape), current) ||
                        std::any_of(a_rows.begin(), a_rows.end(), [&](const SkinPlan::HeadWritten& a_row) {
                            return a_row.slot == slot && a_row.node == name;
                        })) {
                        continue;
                    }
                    auto restore = TruePathOf(current);
                    if (!restore.empty() && !SkinPlan::SitsBeside(restore, ownFiles)) {
                        restore.clear();
                    }
                    if (restore.empty()) {
                        spdlog::warn("SkinApi: '{}' slot {} keeps '{}', as its own game file can't be told",
                                     name, slot, current);
                        continue;
                    }
                    g_override->RemoveNodeOverride(refr, female, name.c_str(), kKeyTexture, slot);
                    SetString value{ restore };
                    g_override->SetNodeProperty(refr, false, name.c_str(), kKeyTexture, slot, value, false);
                    ++repaired;
                }
            }
            if (repaired != 0) {
                spdlog::info("SkinApi: '{}' face: {} slot(s) given back their game file",
                             a_actor->GetName() ? a_actor->GetName() : "(unnamed)", repaired);
            }
            return repaired;
        }

        std::size_t PaintHead(RE::Actor* a_actor, const NpcKey& a_key,
                              const SkinPlan::Pack& a_pack, std::size_t* a_added) {
            auto* const face = FaceNodeOf(a_actor);
            if (!face) {
                return 0;
            }
            std::vector<SkinShape> shapes;
            WalkHead(face, shapes);
            if (shapes.empty()) {
                return 0;
            }

            auto* const refr   = AsRaceMenuRef(a_actor);
            const bool  female = IsFemaleActor(a_actor);

            std::size_t                        added = 0, painted = 0;
            std::vector<SkinPlan::HeadWritten> fresh;
            std::string                        unmatchedDiffuse;
            for (const auto& shape : shapes) {
                if (!IsFaceSkin(shape)) {
                    continue;
                }
                const std::string name = shape.geometry->name.c_str();
                for (std::uint8_t slot = 0; slot < kSlotCount; ++slot) {
                    if (!SkinPlan::IsSkinSlot(slot)) {
                        continue;
                    }
                    const char* current = shape.material->textureSet->GetTexturePath(
                        static_cast<RE::BSTextureSet::Texture>(slot));
                    if (!current || !*current) {
                        continue;
                    }
                    const auto match = SkinPlan::Match(a_pack, current);
                    if (match.empty()) {
                        if (slot == 0 && unmatchedDiffuse.size() < 300) {
                            if (!unmatchedDiffuse.empty()) {
                                unmatchedDiffuse += "; ";
                            }
                            unmatchedDiffuse += "'" + name + "' reads '" + current + "'";
                        }
                        continue;
                    }
                    if (!g_override->HasNodeOverride(refr, female, name.c_str(), kKeyTexture,
                                                     slot)) {
                        ++added;
                        fresh.push_back(SkinPlan::HeadWritten{ name, slot, TruePathOf(current) });
                    }
                    SetString value{ match };
                    g_override->AddNodeOverride(refr, female, name.c_str(), kKeyTexture,
                                                slot, value);
                    SetString paint{ match };
                    g_override->SetNodeProperty(refr, false, name.c_str(), kKeyTexture, slot,
                                                paint, false);
                    ++painted;
                }
            }
            if (!fresh.empty()) {
                std::scoped_lock l(g_lock);
                auto&            row = g_store[a_key];
                for (auto& h : fresh) {
                    if (!SkinPlan::FindKey(row.head, h)) {
                        row.head.push_back(std::move(h));
                    }
                }
            }
            if (!unmatchedDiffuse.empty()) {
                spdlog::info(
                    "SkinApi: pack '{}' has no file named for {} face diffuse slot(s), which keep what they had: {}",
                             a_pack.id, std::count(unmatchedDiffuse.begin(),
                                                   unmatchedDiffuse.end(), ';') + 1,
                             unmatchedDiffuse);
            }
            if (a_added) {
                *a_added = added;
            }
            return painted;
        }

        void WalkBare(RE::NiAVObject*                                  a_object,
                      const std::unordered_set<const RE::NiAVObject*>& a_skip,
                      std::vector<SkinShape>&                          a_out) {
            if (!a_object || a_skip.contains(a_object)) {
                return;
            }
            if (auto* const geom = a_object->AsGeometry()) {
                const char* name = geom->name.c_str();
                if (!name || !*name || SkinPlan::IsOverlayNode(name)) {
                    return;
                }
                auto* const lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(
                    geom->GetGeometryRuntimeData()
                        .shaderProperty
                        .get());
                auto* const material =
                    lighting ? static_cast<RE::BSLightingShaderMaterialBase*>(lighting->material)
                             : nullptr;
                if (material &&
                    material->GetFeature() == RE::BSShaderMaterial::Feature::kFaceGenRGBTint &&
                    material->textureSet) {
                    a_out.push_back(SkinShape{ geom, material });
                }
                return;
            }
            if (auto* const node = a_object->AsNode()) {
                for (const auto& child : node->GetChildren()) {
                    WalkBare(child.get(), a_skip, a_out);
                }
            }
        }

        std::size_t PaintBareSkin(RE::Actor* a_actor, const NpcKey& a_key,
                                  const SkinPlan::Pack& a_pack, std::size_t* a_added,
                                  std::size_t* a_shapes) {
            std::unordered_set<const RE::NiAVObject*> skip;
            for (int person = 0; person < 2; ++person) {
                auto* const biped = a_actor->GetBiped1(person == 1).get();
                if (!biped) {
                    continue;
                }
                for (std::uint32_t bit = 0; bit < 32; ++bit) {
                    if (auto* const clone = biped->objects[bit].partClone.get()) {
                        skip.insert(clone);
                    }
                }
            }
            if (auto* const face = FaceNodeOf(a_actor)) {
                skip.insert(face);
            }

            std::vector<SkinShape>          shapes;
            std::unordered_set<std::string> seenNames;
            for (int person = 0; person < 2; ++person) {
                std::vector<SkinShape> found;
                WalkBare(a_actor->Get3D(person == 1), skip, found);
                for (const auto& shape : found) {
                    const char* name = shape.geometry->name.c_str();
                    if (name && *name && seenNames.insert(name).second) {
                        shapes.push_back(shape);
                    }
                }
            }
            if (a_shapes) {
                *a_shapes = shapes.size();
            }
            if (shapes.empty()) {
                return 0;
            }

            auto* const refr   = AsRaceMenuRef(a_actor);
            const bool  female = IsFemaleActor(a_actor);

            std::size_t                        added = 0, painted = 0;
            std::vector<SkinPlan::HeadWritten> fresh;
            for (const auto& shape : shapes) {
                const std::string name = shape.geometry->name.c_str();
                for (std::uint8_t slot = 0; slot < kSlotCount; ++slot) {
                    if (!SkinPlan::IsSkinSlot(slot)) {
                        continue;
                    }
                    const char* current = shape.material->textureSet->GetTexturePath(
                        static_cast<RE::BSTextureSet::Texture>(slot));
                    if (!current || !*current) {
                        continue;
                    }
                    const auto match = SkinPlan::Match(a_pack, current);
                    if (match.empty()) {
                        continue;
                    }
                    if (!g_override->HasNodeOverride(refr, female, name.c_str(), kKeyTexture,
                                                     slot)) {
                        ++added;
                        fresh.push_back(SkinPlan::HeadWritten{ name, slot, TruePathOf(current) });
                    }
                    SetString value{ match };
                    g_override->AddNodeOverride(refr, female, name.c_str(), kKeyTexture,
                                                slot, value);
                    SetString paint{ match };
                    g_override->SetNodeProperty(refr, false, name.c_str(), kKeyTexture, slot,
                                                paint, false);
                    ++painted;
                }
            }
            if (!fresh.empty()) {
                std::scoped_lock l(g_lock);
                auto&            row = g_store[a_key];
                for (auto& b : fresh) {
                    if (!SkinPlan::FindKey(row.bare, b)) {
                        row.bare.push_back(std::move(b));
                    }
                }
            }
            if (a_added) {
                *a_added = added;
            }
            return painted;
        }

        // ---- the observer -----------------------------------------------------

        // Whether a stored row names this armour and this addon.
        [[nodiscard]] bool RowNames(const SkinPlan::Written& a_row, const FormRef& a_armor,
                                    const FormRef& a_addon) {
            return a_row.armorMod == a_armor.mod && a_row.armorLocal == a_armor.local &&
                   a_row.addonMod == a_addon.mod && a_row.addonLocal == a_addon.local;
        }

        class Observer final : public IAddonAttachmentInterface {
        public:
            void OnAttach(TESObjectREFR* a_refr, TESObjectARMO* a_armor, TESObjectARMA* a_addon,
                          NiAVObject* a_object, bool /*a_isFirstPerson*/, NiNode* /*a_skeleton*/,
                          NiNode* /*a_root*/) override {
                if (!a_refr || !a_armor || !a_addon || !a_object || !g_override) {
                    return;
                }
                auto* const ref   = reinterpret_cast<RE::TESObjectREFR*>(a_refr);
                auto* const actor = ref->As<RE::Actor>();
                if (!actor) {
                    return;
                }
                const auto key = NpcKeyFor(actor->GetActorBase());
                if (!key) {
                    return;
                }
                std::string packId;
                bool        holding = false;
                {
                    std::scoped_lock l(g_lock);
                    const auto       it = g_store.find(*key);
                    if (it == g_store.end()) {
                        return;
                    }
                    packId  = it->second.pack;
                    holding = !it->second.written.empty();
                    if (packId.empty() && !holding) {
                        return;
                    }
                }
                if (packId.empty()) {
                    const auto armorRef = Describe(reinterpret_cast<RE::TESObjectARMO*>(a_armor));
                    const auto addonRef = Describe(reinterpret_cast<RE::TESObjectARMA*>(a_addon));
                    if (!armorRef || !addonRef) {
                        return;
                    }
                    std::vector<SkinPlan::Written> owed;
                    {
                        std::scoped_lock l(g_lock);
                        auto&            rows = g_store[*key].written;
                        for (const auto& w : rows) {
                            if (RowNames(w, *armorRef, *addonRef)) {
                                owed.push_back(w);
                            }
                        }
                        std::erase_if(rows, [&](const SkinPlan::Written& a_w) {
                            return RowNames(a_w, *armorRef, *addonRef);
                        });
                    }
                    if (owed.empty()) {
                        return;
                    }
                    auto* const refr   = AsRaceMenuRef(actor);
                    auto* const armor  = AsRaceMenuArmor(
                        reinterpret_cast<RE::TESObjectARMO*>(a_armor));
                    auto* const addon  = AsRaceMenuAddon(
                        reinterpret_cast<RE::TESObjectARMA*>(a_addon));
                    const bool  female = IsFemaleActor(actor);
                    for (const auto& w : owed) {
                        if (w.original.empty()) {
                            continue;
                        }
                        g_override->RemoveArmorOverride(refr, female, armor, addon, w.node.c_str(),
                                                        kKeyTexture, w.slot);
                        SetString original{ w.original };
                        g_override->SetArmorProperty(refr, false, armor, addon, w.node.c_str(),
                                                     kKeyTexture, w.slot, original, false);
                        g_override->SetArmorProperty(refr, true, armor, addon, w.node.c_str(),
                                                     kKeyTexture, w.slot, original, false);
                    }
                    spdlog::debug(
                        "SkinApi: '{}' attach of {:08X}/{:08X}: {} slot(s) restored to their file from before a skin "
                        "was cleared",
                                 actor->GetName() ? actor->GetName() : "(unnamed)",
                                 reinterpret_cast<RE::TESObjectARMO*>(a_armor)->GetFormID(),
                                 reinterpret_cast<RE::TESObjectARMA*>(a_addon)->GetFormID(),
                                 owed.size());
                    return;
                }
                const auto  snap = SkinPacks::Get();
                const auto* pack = SkinPacks::Find(*snap, packId);
                if (!pack) {
                    return;
                }
                const auto added = PaintAddon(actor, *key,
                                              *pack, reinterpret_cast<RE::TESObjectARMO*>(a_armor),
                                              reinterpret_cast<RE::TESObjectARMA*>(a_addon),
                                              reinterpret_cast<RE::NiAVObject*>(a_object));
                if (added != 0) {
                    spdlog::info("SkinApi: '{}' attach of {:08X}/{:08X}: {} slot(s) written from "
                                 "pack '{}'.",
                                 actor->GetName() ? actor->GetName() : "(unnamed)",
                                 reinterpret_cast<RE::TESObjectARMO*>(a_armor)->GetFormID(),
                                 reinterpret_cast<RE::TESObjectARMA*>(a_addon)->GetFormID(),
                                 added, packId);
                }
            }
        };

        Observer g_observer;
        bool     g_observing{ false };

        // ---- what is on the actor this second ----------------------------------

        [[nodiscard]] std::uint64_t PairKey(RE::TESObjectARMO* a_armor,
                                            RE::TESObjectARMA* a_addon) {
            return (static_cast<std::uint64_t>(a_armor->GetFormID()) << 32) | a_addon->GetFormID();
        }

        [[nodiscard]] std::unordered_set<std::uint64_t> WornPairs(RE::Actor* a_actor) {
            std::unordered_set<std::uint64_t> worn;
            for (int person = 0; person < 2; ++person) {
                auto* const biped = a_actor->GetBiped1(person == 1).get();
                if (!biped) {
                    continue;
                }
                for (std::uint32_t bit = 0; bit < 32; ++bit) {
                    const auto& obj   = biped->objects[bit];
                    auto* const armor = obj.item ? obj.item->As<RE::TESObjectARMO>() : nullptr;
                    if (!obj.partClone.get() || !armor || !obj.addon) {
                        continue;
                    }
                    worn.insert(PairKey(armor, obj.addon));
                }
            }
            return worn;
        }

        [[nodiscard]] std::unordered_set<std::string> LiveNodeNames(RE::Actor* a_actor) {
            std::unordered_set<std::string> names;
            const auto take = [&](const std::vector<SkinShape>& a_shapes) {
                for (const auto& shape : a_shapes) {
                    const char* name = shape.geometry->name.c_str();
                    if (name && *name) {
                        names.insert(name);
                    }
                }
            };
            std::unordered_set<const RE::NiAVObject*> skip;
            for (int person = 0; person < 2; ++person) {
                if (auto* const biped = a_actor->GetBiped1(person == 1).get()) {
                    for (std::uint32_t bit = 0; bit < 32; ++bit) {
                        if (auto* const clone = biped->objects[bit].partClone.get()) {
                            skip.insert(clone);
                        }
                    }
                }
            }
            if (auto* const face = FaceNodeOf(a_actor)) {
                std::vector<SkinShape> shapes;
                WalkHead(face, shapes);
                take(shapes);
                skip.insert(face);
            }
            for (int person = 0; person < 2; ++person) {
                std::vector<SkinShape> found;
                WalkBare(a_actor->Get3D(person == 1), skip, found);
                take(found);
            }
            return names;
        }

        // ---- Apply's game-thread body ------------------------------------------

        void ApplyOnGameThread(RE::Actor* a_actor, const std::string& a_packId) {
            {
                OverlayPlan::Rgb held{};
                float            strength = 0.0f;
                const bool       holds    = MakeupApi::HeldSkinTone(held, strength);
                const auto* const base    = a_actor->GetActorBase();
                if (base) {
                    spdlog::info(
                        "skin tone probe: pack '{}', head hold {} ({},{},{}) strength "
                        "{:.2f}, body bodyTintColor ({},{},{}).",
                        a_packId.empty() ? "(clearing)" : a_packId,
                        holds ? "HELD" : "none", held.r, held.g, held.b, strength,
                        base->bodyTintColor.red, base->bodyTintColor.green,
                        base->bodyTintColor.blue);
                }
            }
            const auto key = NpcKeyFor(a_actor->GetActorBase());
            if (!key) {
                spdlog::warn("SkinApi: '{}' has no persistable identity; skin not changed.",
                             a_actor->GetName() ? a_actor->GetName() : "(unnamed)");
                return;
            }
            const auto  snap = a_packId.empty() ? SkinPacks::Get() : SkinPacks::EnsureScanned();
            const auto* pack = a_packId.empty() ? nullptr : SkinPacks::Find(*snap, a_packId);
            if (!a_packId.empty() && !pack) {
                spdlog::warn(
                    "SkinApi: pack '{}' isn't installed, so the skin is unchanged ({} pack(s) from {} file(s) "
                    "scanned)",
                             a_packId, snap->packs.size(), snap->filesSeen);
                return;
            }

            auto* const refr   = AsRaceMenuRef(a_actor);
            const bool  female = IsFemaleActor(a_actor);

            std::vector<SkinPlan::Written> rows;
            std::string                    was;
            {
                std::scoped_lock l(g_lock);
                auto&            row = g_store[*key];
                was                  = row.pack;
                row.pack             = a_packId;
                rows                 = row.written;
            }
            const auto worn = WornPairs(a_actor);
            std::size_t moved = 0, removed = 0, held = 0, unresolved = 0;
            std::vector<SkinPlan::Written> kept;
            for (const auto& w : rows) {
                auto* const armorForm = Resolve<RE::TESObjectARMO>(w.armorMod, w.armorLocal);
                auto* const addonForm = Resolve<RE::TESObjectARMA>(w.addonMod, w.addonLocal);
                if (!armorForm || !addonForm) {
                    ++unresolved;
                    continue;
                }
                auto* const armor = AsRaceMenuArmor(armorForm);
                auto* const addon = AsRaceMenuAddon(addonForm);
                const auto  fate = SkinPlan::FateOf(SkinPlan::IsSkinSlot(w.slot) ? pack : nullptr, w,
                                                    worn.contains(PairKey(armorForm, addonForm)));
                if (fate == SkinPlan::RowFate::Move) {
                    SetString value{ SkinPlan::Match(*pack, w.original) };
                    g_override->AddArmorOverride(refr, female, armor, addon, w.node.c_str(),
                                                 kKeyTexture, w.slot, value);
                    kept.push_back(w);
                    ++moved;
                    continue;
                }
                g_override->RemoveArmorOverride(refr, female, armor, addon, w.node.c_str(),
                                                kKeyTexture, w.slot);
                if (fate == SkinPlan::RowFate::Hold) {
                    kept.push_back(w);
                    ++held;
                    continue;
                }
                ++removed;
                if (!w.original.empty()) {
                    SetString original{ w.original };
                    g_override->SetArmorProperty(refr, false, armor, addon, w.node.c_str(),
                                                 kKeyTexture, w.slot, original, false);
                    g_override->SetArmorProperty(refr, true, armor, addon, w.node.c_str(),
                                                 kKeyTexture, w.slot, original, false);
                }
            }
            const auto liveNames = LiveNodeNames(a_actor);
            const auto moveNodeRows = [&](std::vector<SkinPlan::HeadWritten> a_rows,
                                          std::size_t& a_moved, std::size_t& a_removed,
                                          std::size_t& a_held) {
                std::vector<SkinPlan::HeadWritten> kept_;
                for (const auto& h : a_rows) {
                    const auto fate = SkinPlan::FateOf(SkinPlan::IsSkinSlot(h.slot) ? pack : nullptr,
                                                       h.original, liveNames.contains(h.node));
                    if (fate == SkinPlan::RowFate::Move) {
                        SetString value{ SkinPlan::Match(*pack, h.original) };
                        g_override->AddNodeOverride(refr, female, h.node.c_str(), kKeyTexture,
                                                    h.slot, value);
                        SetString paint{ SkinPlan::Match(*pack, h.original) };
                        g_override->SetNodeProperty(refr, false, h.node.c_str(), kKeyTexture,
                                                    h.slot, paint, false);
                        kept_.push_back(h);
                        ++a_moved;
                        continue;
                    }
                    g_override->RemoveNodeOverride(refr, female, h.node.c_str(), kKeyTexture,
                                                   h.slot);
                    if (fate == SkinPlan::RowFate::Hold) {
                        kept_.push_back(h);
                        ++a_held;
                        continue;
                    }
                    ++a_removed;
                    if (const auto restore = TruePathOf(h.original); !restore.empty()) {
                        SetString original{ restore };
                        g_override->SetNodeProperty(refr, false, h.node.c_str(), kKeyTexture,
                                                    h.slot, original, false);
                    }
                }
                return kept_;
            };

            std::vector<SkinPlan::HeadWritten> headRows, bareRows;
            {
                std::scoped_lock l(g_lock);
                headRows = g_store[*key].head;
                bareRows = g_store[*key].bare;
            }
            std::size_t headMoved = 0, headRemoved = 0, headHeld = 0;
            std::size_t bareMoved = 0, bareRemoved = 0, bareHeld = 0;
            std::vector<SkinPlan::HeadWritten> knownRows = headRows;
            knownRows.insert(knownRows.end(), bareRows.begin(), bareRows.end());
            auto headKept = moveNodeRows(std::move(headRows), headMoved, headRemoved, headHeld);
            auto bareKept = moveNodeRows(std::move(bareRows), bareMoved, bareRemoved, bareHeld);
            {
                std::scoped_lock l(g_lock);
                auto&            row = g_store[*key];
                row.written          = std::move(kept);
                row.head             = std::move(headKept);
                row.bare             = std::move(bareKept);
            }
            // Push every stored armour override the actor has onto what is
            // worn, which is how the moved ones land.
            if (moved != 0) {
                g_override->SetArmorProperties(refr, false);
            }

            std::size_t added = 0, bodyCandidates = 0;
            if (pack) {
                std::unordered_set<std::uintptr_t> seen;
                for (int person = 0; person < 2; ++person) {
                    auto* const biped = a_actor->GetBiped1(person == 1).get();
                    if (!biped) {
                        continue;
                    }
                    for (std::uint32_t bit = 0; bit < 32; ++bit) {
                        const auto& obj    = biped->objects[bit];
                        auto* const object = obj.partClone.get();
                        auto* const armor  = obj.item ? obj.item->As<RE::TESObjectARMO>() : nullptr;
                        auto* const addon  = obj.addon;
                        if (!object || !armor || !addon) {
                            continue;
                        }
                        ++bodyCandidates;
                        if (!seen.insert(reinterpret_cast<std::uintptr_t>(object)).second) {
                            continue;
                        }
                        added += PaintAddon(a_actor, *key, *pack, armor, addon, object);
                    }
                }
            }
            std::size_t headAdded = 0, headPainted = 0;
            if (pack) {
                headPainted = PaintHead(a_actor, *key, *pack, &headAdded);
            }
            std::size_t bareAdded = 0, barePainted = 0, bareShapes = 0;
            if (pack) {
                barePainted = PaintBareSkin(a_actor, *key, *pack, &bareAdded, &bareShapes);
            }

            std::string bodySlots, headSlots;
            {
                std::scoped_lock l(g_lock);
                auto&            row = g_store[*key];
                bodySlots            = SlotList(row.written);
                headSlots            = SlotList(row.head);
            }
            spdlog::info("SkinApi: '{}' skin '{}' -> '{}': {} moved, {} removed, {} held for a "
                         "detached addon, {} added over {} worn addon(s), {} unresolvable row(s) "
                         "dropped; head {} moved, {} removed, {} held for absent geometry, "
                         "{} added, {} painted. Body slots {}, head slots {} "
                         "(0 diffuse, 1 normal, 2 subsurface, 3 detail).",
                         a_actor->GetName() ? a_actor->GetName() : "(unnamed)",
                         was.empty() ? "(default)" : was.c_str(),
                         a_packId.empty() ? "(default)" : a_packId.c_str(), moved, removed, held,
                         added, bodyCandidates, unresolved, headMoved, headRemoved, headHeld,
                         headAdded, headPainted, bodySlots, headSlots);
            if (pack && (bareMoved || bareRemoved || bareHeld || bareAdded || barePainted ||
                         bareShapes)) {
                spdlog::debug(
                    "SkinApi: bare skin: {} moved, {} removed, {} held for absent geometry, {} added, {} painted over "
                    "{} shape(s)",
                             bareMoved, bareRemoved, bareHeld, bareAdded, barePainted, bareShapes);
            }
            if (pack && bodyCandidates == 0 && moved == 0 && barePainted == 0 && bareMoved == 0) {
                spdlog::debug(
                    "SkinApi: the body kept its skin; nothing worn to paint, {} skin-tint shape(s) outside the worn "
                    "clones and face",
                    bareShapes);
            }
            {
                std::scoped_lock l(g_lock);
                const auto&      row = g_store[*key];
                knownRows.insert(knownRows.end(), row.head.begin(), row.head.end());
                knownRows.insert(knownRows.end(), row.bare.begin(), row.bare.end());
            }
            RepairHead(a_actor, pack, knownRows);
        }

        // ---- what fits, and what the default is called ------------------------

        std::unordered_map<NpcKey, FitInfo, NpcKeyHash> g_fit;  // under g_lock

        [[nodiscard]] std::string ToOpenable(std::string_view a_slotPath) {
            const auto low = SkinPlan::Lower(a_slotPath);
            if (low.rfind("data\\", 0) == 0) {
                return std::string{ a_slotPath };
            }
            if (low.rfind("textures\\", 0) == 0) {
                return "data\\" + std::string{ a_slotPath };
            }
            return "data\\textures\\" + std::string{ a_slotPath };
        }

        [[nodiscard]] std::string ResolveRealPath(const std::string& a_openable,
                                                  bool a_directory) {
            const std::filesystem::path wide{
                std::u8string_view{ reinterpret_cast<const char8_t*>(a_openable.data()),
                                    a_openable.size() }
            };
            HANDLE h = ::CreateFileW(wide.c_str(), GENERIC_READ,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr, OPEN_EXISTING,
                                     a_directory ? FILE_FLAG_BACKUP_SEMANTICS
                                                 : FILE_ATTRIBUTE_NORMAL,
                                     nullptr);
            if (h == INVALID_HANDLE_VALUE) {
                return {};
            }
            wchar_t    buf[1024]{};
            const auto n = ::GetFinalPathNameByHandleW(h, buf, static_cast<DWORD>(std::size(buf)),
                                                       FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            ::CloseHandle(h);
            if (n == 0 || n >= std::size(buf)) {
                return {};
            }
            std::wstring_view real{ buf, n };
            if (real.rfind(L"\\\\?\\", 0) == 0) {
                real.remove_prefix(4);
            }
            const auto u8 = std::filesystem::path{ real }.u8string();
            return std::string{ reinterpret_cast<const char*>(u8.data()), u8.size() };
        }

        // The game's own file behind a path: itself, or for one of our files the file it mirrors, when that exists
        [[nodiscard]] std::string TruePathOf(std::string_view a_path) {
            if (!SkinPlan::IsOwnFile(a_path)) {
                return std::string{ a_path };
            }
            const auto mirrored = SkinPlan::MirroredOriginal(a_path);
            if (mirrored.empty() || ResolveRealPath(ToOpenable(mirrored), false).empty()) {
                return {};
            }
            return mirrored;
        }

        void MeasureFitOnGameThread(RE::Actor* a_actor) {
            const auto key = NpcKeyFor(a_actor->GetActorBase());
            if (!key) {
                return;
            }
            FitInfo info;
            info.measured = true;
            std::unordered_set<std::string> seen;
            std::unordered_set<std::string> seenPaths;
            std::string                     bodyDiffuse;
            const auto take = [&](const std::vector<SkinShape>& a_shapes, bool a_body) {
                for (const auto& shape : a_shapes) {
                    for (std::uint8_t slot = 0; slot < kSlotCount; ++slot) {
                        if (!SkinPlan::IsSkinSlot(slot)) {
                            continue;
                        }
                        const char* path = shape.material->textureSet->GetTexturePath(
                            static_cast<RE::BSTextureSet::Texture>(slot));
                        if (!path || !*path) {
                            continue;
                        }
                        if (a_body && slot == 0 && bodyDiffuse.empty()) {
                            bodyDiffuse = path;
                        }
                        const auto name = SkinPlan::FileName(path);
                        if (!name.empty() && seen.insert(name).second) {
                            info.names.push_back(name);
                        }
                        if (seenPaths.insert(path).second) {
                            info.paths.emplace_back(path);
                        }
                    }
                }
            };
            if (auto* const biped = a_actor->GetBiped1(false).get()) {
                // Biped index 2 is the body slot (32); the rest in order.
                for (const std::uint32_t bit : { 2u, 3u, 7u, 0u, 1u, 4u, 5u, 6u, 8u, 9u,
                                                 10u, 11u, 12u, 13u, 14u, 15u, 16u, 17u, 18u,
                                                 19u, 20u, 21u, 22u, 23u, 24u, 25u, 26u, 27u,
                                                 28u, 29u, 30u, 31u }) {
                    auto* const object = biped->objects[bit].partClone.get();
                    if (!object) {
                        continue;
                    }
                    std::size_t            realCount = 0;
                    std::vector<SkinShape> shapes;
                    Walk(object, realCount, shapes, true);
                    take(shapes, bit == 2u);
                }
            }
            if (auto* const face = FaceNodeOf(a_actor)) {
                std::vector<SkinShape> shapes;
                WalkHead(face, shapes);
                // The face's skin alone: brows and eyes share names across bodies
                std::erase_if(shapes, [](const SkinShape& a_shape) { return !IsFaceSkin(a_shape); });
                take(shapes, false);
            }

            std::string virtualPath = bodyDiffuse;
            {
                std::scoped_lock l(g_lock);
                if (const auto it = g_store.find(*key); it != g_store.end()) {
                    for (const auto& w : it->second.written) {
                        if (w.slot == 0 && !w.original.empty() &&
                            !SkinPlan::IsOwnFile(w.original)) {
                            virtualPath = w.original;
                            break;
                        }
                    }
                    for (const auto& w : it->second.written) {
                        if (w.original.empty()) {
                            continue;
                        }
                        if (seenPaths.insert(w.original).second) {
                            info.paths.push_back(w.original);
                        }
                    }
                    for (const auto& w : it->second.head) {
                        if (w.original.empty()) {
                            continue;
                        }
                        if (seenPaths.insert(w.original).second) {
                            info.paths.push_back(w.original);
                        }
                    }
                    for (const auto& w : it->second.bare) {
                        if (w.original.empty()) {
                            continue;
                        }
                        if (seenPaths.insert(w.original).second) {
                            info.paths.push_back(w.original);
                        }
                    }
                }
            }

            if (!virtualPath.empty() && SkinPlan::IsOwnFile(virtualPath)) {
                spdlog::warn(
                    "SkinApi: the body slot for '{}' still reads our file '{}' with no stored row underneath, so the "
                    "default can't be named. Pick a skin and clear it while worn to fix it",
                             a_actor->GetName() ? a_actor->GetName() : "(unnamed)", virtualPath);
                virtualPath.clear();
                info.ownFileUnderneath = true;
            }

            std::erase_if(info.paths, [](const std::string& a_path) {
                return SkinPlan::IsOwnFile(a_path);
            });
            if (!virtualPath.empty()) {
                const auto openable = ToOpenable(virtualPath);
                const auto real     = ResolveRealPath(openable, false);
                info.defaultPath    = virtualPath;
                info.defaultName    = SkinPlan::DefaultNameFromPath(real, virtualPath);
                static std::unordered_set<std::string> told;
                if (told.insert(virtualPath).second) {
                    spdlog::debug(
                        "SkinApi: default skin for '{}': slot '{}', open resolves to '{}', so default is '{}'. {} "
                        "live skin file name(s)",
                                 a_actor->GetName() ? a_actor->GetName() : "(unnamed)",
                                 virtualPath, real.empty() ? "(could not open)" : real,
                                 info.defaultName.empty() ? "(nothing)" : info.defaultName,
                                 info.names.size());
                }
            }
            auto paths = info.paths;
            auto body  = info.defaultPath;  // the body's own diffuse: what a skin is
            {
                std::scoped_lock l(g_lock);
                g_fit[*key] = std::move(info);
            }
            SkinRivals::RequestScan(std::move(paths), std::move(body));
        }

        // ---- the head after a rebuild ------------------------------------------

        void ReapplyHeadOnGameThread(RE::Actor* a_actor) {
            const auto key = NpcKeyFor(a_actor->GetActorBase());
            if (!key) {
                return;
            }
            std::string packId;
            {
                std::scoped_lock l(g_lock);
                const auto       it = g_store.find(*key);
                if (it == g_store.end() || it->second.pack.empty()) {
                    return;
                }
                packId = it->second.pack;
            }
            const auto  snap = SkinPacks::Get();
            const auto* pack = SkinPacks::Find(*snap, packId);
            if (!pack) {
                return;
            }
            std::size_t added   = 0;
            const auto  painted = PaintHead(a_actor, *key, *pack, &added);
            std::vector<SkinPlan::HeadWritten> knownRows;
            {
                std::scoped_lock l(g_lock);
                const auto&      row = g_store[*key];
                knownRows = row.head;
                knownRows.insert(knownRows.end(), row.bare.begin(), row.bare.end());
            }
            RepairHead(a_actor, pack, knownRows);
            static bool s_said = false;
            if (!s_said && painted != 0) {
                s_said = true;
                spdlog::debug("SkinApi: '{}' head repainted after a head build: {} slot(s) from pack '{}' ({} new)",
                             a_actor->GetName() ? a_actor->GetName() : "(unnamed)", painted,
                             packId, added);
            } else {
                spdlog::debug("SkinApi: '{}' head repainted after a head build: {} slot(s) from "
                              "pack '{}' ({} newly written).",
                              a_actor->GetName() ? a_actor->GetName() : "(unnamed)", painted,
                              packId, added);
            }
        }
    }  // namespace

    void Request() {
        if (g_override && g_updates) {
            return;
        }
        auto* messaging = SKSE::GetMessagingInterface();
        if (!messaging) {
            g_status = Status::kNoMessaging;
            return;
        }
        InterfaceExchangeMessage exchange{};
        messaging->Dispatch(
            static_cast<std::uint32_t>(InterfaceExchangeMessage::kMessage_ExchangeInterface),
            &exchange, sizeof(exchange), "skee");
        if (!exchange.interfaceMap) {
            g_status = Status::kRaceMenuAbsent;
            spdlog::warn("SkinApi: RaceMenu interface exchange got no map; the skin changer "
                         "is unavailable this session.");
            return;
        }
        auto* overrides = static_cast<IOverrideInterface*>(
            exchange.interfaceMap->QueryInterface("Override"));
        if (!overrides) {
            g_status = Status::kNoOverride;
            spdlog::warn("SkinApi: RaceMenu has no Override interface.");
            return;
        }
        auto* updates = static_cast<IActorUpdateManager*>(
            exchange.interfaceMap->QueryInterface("ActorUpdateManager"));
        if (!updates) {
            g_status = Status::kNoUpdateManager;
            spdlog::warn("SkinApi: RaceMenu has no ActorUpdateManager interface, so nothing "
                         "could tell this mod when a body attaches.");
            return;
        }
        if (overrides->GetVersion() < IOverrideInterface::kCurrentPluginVersion ||
            updates->GetVersion() < IActorUpdateManager::kPluginVersion1) {
            g_status = Status::kTooOld;
            spdlog::error(
                "SkinApi: RaceMenu Override v{} / ActorUpdateManager v{} is too old, so the skin changer is off",
                          overrides->GetVersion(), updates->GetVersion());
            return;
        }
        g_override = overrides;
        g_updates  = updates;
        if (!g_observing) {
            g_updates->AddInterface(&g_observer);
            g_observing = true;
        }
        g_status = Status::kReady;
        spdlog::info("SkinApi: RaceMenu Override v{} and ActorUpdateManager v{} acquired; attach "
                     "observer registered.",
                     overrides->GetVersion(), updates->GetVersion());
    }

    Status GetStatus() { return g_status; }

    bool Available() { return g_status == Status::kReady; }

    const char* UnavailableKey() {
        switch (g_status) {
            case Status::kReady:
                return "";
            case Status::kNotRequested:
            case Status::kNoMessaging:
            case Status::kRaceMenuAbsent:
                return "$MFR_Skin_NoRaceMenu";
            case Status::kNoOverride:
            case Status::kNoUpdateManager:
            case Status::kTooOld:
                return "$MFR_Skin_OldRaceMenu";
        }
        return "$MFR_Skin_NoRaceMenu";
    }

    std::string Current(RE::Actor* a_actor) {
        if (!a_actor) {
            return {};
        }
        const auto key = NpcKeyFor(a_actor->GetActorBase());
        if (!key) {
            return {};
        }
        std::scoped_lock l(g_lock);
        const auto       it = g_store.find(*key);
        return it == g_store.end() ? std::string{} : it->second.pack;
    }

    void Apply(RE::Actor* a_actor, const std::string& a_packId) {
        if (!Available() || !a_actor) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        auto*      task   = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        task->AddTask([handle, packId = a_packId] {
            const auto ptr   = handle.get();
            auto*      actor = ptr ? ptr.get() : nullptr;
            if (!actor || !g_override) {
                return;
            }
            ApplyOnGameThread(actor, packId);
        });
    }

    namespace {
        void FaceGenHeadNodes(RE::NiAVObject* a_face, std::vector<std::string>& a_out) {
            RE::BSVisit::TraverseScenegraphGeometries(
                a_face, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                        a_geom->GetGeometryRuntimeData()
                            .shaderProperty
                            .get());
                    if (prop && prop->material &&
                        prop->material->GetFeature() ==
                            RE::BSShaderMaterial::Feature::kFaceGen) {
                        if (const char* n = a_geom->name.c_str(); n && *n) {
                            a_out.emplace_back(n);
                        }
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
        }
    }  // namespace

    bool ApplyFaceTintFile(RE::Actor* a_actor, const std::string& a_path) {
        if (!a_actor || a_path.empty() || !g_override) {
            return false;
        }
        auto* const face = FaceNodeOf(a_actor);
        if (!face) {
            return false;
        }
        std::vector<std::string> nodes;
        FaceGenHeadNodes(face, nodes);
        if (nodes.empty()) {
            return false;
        }
        auto* const refr   = AsRaceMenuRef(a_actor);
        const bool  female = IsFemaleActor(a_actor);
        for (const auto& name : nodes) {
            SetString value{ a_path };
            g_override->AddNodeOverride(refr, female, name.c_str(), kKeyTexture,
                                        kSlotFaceTintComposite, value);
            SetString paint{ a_path };
            g_override->SetNodeProperty(refr, false, name.c_str(), kKeyTexture,
                                        kSlotFaceTintComposite, paint, false);
        }
        static bool s_said = false;
        if (!s_said) {
            s_said = true;
            spdlog::debug("SkinApi: bound '{}' into the face tint on {} faceGen geometry(s)",
                         a_path, nodes.size());
        } else {
            spdlog::debug("SkinApi: bound '{}' into the face tint composite on {} faceGen "
                          "geometry(s).",
                          a_path, nodes.size());
        }
        return true;
    }

    void ClearFaceTintFile(RE::Actor* a_actor) {
        if (!a_actor || !g_override) {
            return;
        }
        auto* const face = FaceNodeOf(a_actor);
        if (!face) {
            return;
        }
        std::vector<std::string> nodes;
        FaceGenHeadNodes(face, nodes);
        auto* const refr   = AsRaceMenuRef(a_actor);
        const bool  female = IsFemaleActor(a_actor);
        for (const auto& name : nodes) {
            g_override->RemoveNodeOverride(refr, female, name.c_str(), kKeyTexture,
                                           kSlotFaceTintComposite);
        }
    }

    void ReapplyHead(RE::Actor* a_actor) {
        if (!Available() || !a_actor || !g_override) {
            return;
        }
        ReapplyHeadOnGameThread(a_actor);
    }

    void ReapplyBody(RE::Actor* a_actor) {
        if (!Available() || !a_actor || !g_override) {
            return;
        }
        const auto key = NpcKeyFor(a_actor->GetActorBase());
        if (!key) {
            return;
        }
        std::string packId;
        {
            std::scoped_lock l(g_lock);
            const auto       it = g_store.find(*key);
            if (it == g_store.end() || it->second.pack.empty()) {
                return;
            }
            packId = it->second.pack;
        }
        const auto  snap = SkinPacks::EnsureScanned();
        const auto* pack = SkinPacks::Find(*snap, packId);
        if (!pack) {
            static bool s_said = false;
            if (!s_said) {
                s_said = true;
                spdlog::warn("SkinApi: body reapply found no pack '{}' among {} scanned, so the "
                             "body keeps what it has.",
                             packId, snap->packs.size());
            }
            return;
        }
        std::size_t                        added = 0, candidates = 0;
        std::unordered_set<std::uintptr_t> seen;
        for (int person = 0; person < 2; ++person) {
            auto* const biped = a_actor->GetBiped1(person == 1).get();
            if (!biped) {
                continue;
            }
            for (std::uint32_t bit = 0; bit < 32; ++bit) {
                const auto& obj    = biped->objects[bit];
                auto* const object = obj.partClone.get();
                auto* const armor  = obj.item ? obj.item->As<RE::TESObjectARMO>() : nullptr;
                auto* const addon  = obj.addon;
                if (!object || !armor || !addon ||
                    !seen.insert(reinterpret_cast<std::uintptr_t>(object)).second) {
                    continue;
                }
                ++candidates;
                const auto fresh = PaintAddon(a_actor, *key, *pack, armor, addon, object);
                added += fresh;
                if (fresh == 0) {
                    g_override->ApplyArmorOverrides(AsRaceMenuRef(a_actor), AsRaceMenuArmor(armor),
                                                    AsRaceMenuAddon(addon),
                                                    AsRaceMenuObject(object), false);
                }
            }
        }
        std::size_t       bareAdded = 0, bareShapes = 0;
        const std::size_t barePainted = PaintBareSkin(a_actor, *key, *pack, &bareAdded, &bareShapes);
        // Only when something was owed, so a settled point that finds the body
        // already right costs a walk and says nothing.
        if (added != 0 || bareAdded != 0) {
            spdlog::info(
                "SkinApi: '{}' body restored to pack '{}': {} slot(s) over {} worn addon(s), bare skin {} added, {} "
                "painted over {} shape(s)",
                         a_actor->GetName() ? a_actor->GetName() : "(unnamed)", packId, added,
                         candidates, bareAdded, barePainted, bareShapes);
        }
    }

    void RequestFit(RE::Actor* a_actor) {
        if (!a_actor) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        auto*      task   = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        task->AddTask([handle] {
            const auto ptr   = handle.get();
            auto*      actor = ptr ? ptr.get() : nullptr;
            if (actor) {
                MeasureFitOnGameThread(actor);
            }
        });
    }

    FitInfo Fit(RE::Actor* a_actor) {
        if (!a_actor) {
            return {};
        }
        const auto key = NpcKeyFor(a_actor->GetActorBase());
        if (!key) {
            return {};
        }
        std::scoped_lock l(g_lock);
        const auto       it = g_fit.find(*key);
        return it == g_fit.end() ? FitInfo{} : it->second;
    }

    std::vector<SkinRow> Snapshot() {
        std::vector<SkinRow> rows;
        std::scoped_lock     l(g_lock);
        rows.reserve(g_store.size());
        for (const auto& [key, skin] : g_store) {
            // A row with no pack and nothing written is an actor put back to
            // default with everything taken off: nothing to carry.
            if (skin.pack.empty() && skin.written.empty()) {
                continue;
            }
            rows.push_back(SkinRow{ key.modName, key.localFormID, skin });
        }
        return rows;
    }

    void Restore(std::vector<SkinRow> a_rows) {
        std::scoped_lock l(g_lock);
        g_store.clear();
        for (auto& row : a_rows) {
            g_store[NpcKey{ row.npcMod, row.npcLocal }] = std::move(row.skin);
        }
    }

    void Revert() {
        std::scoped_lock l(g_lock);
        g_store.clear();
        g_fit.clear();
    }

    std::string OpenablePath(std::string_view a_slotPath) { return ToOpenable(a_slotPath); }

    std::string RealPathOf(const std::string& a_openable, bool a_directory) {
        return ResolveRealPath(a_openable, a_directory);
    }
}  // namespace OS::SkinApi
