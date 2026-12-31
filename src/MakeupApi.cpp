#include "MakeupApi.h"

#include "LookFaceTint.h"  // Held/PathFor: which export is this character's own face
#include "EditorWindow.h"  // IsOpen: a retint under the editor keeps the list on the face
#include "MakeupBaseline.h"  // the record every write batch re-syncs
#include "ProfileApply.h"    // InFlight: the worn-set watch stands aside during an apply
#include "OverlayApi.h"    // ArmNodePropertyPush: a skin repaint takes the layers with it
#include "OverlayBake.h"   // makeup bakes too: Ensure and ReadSidecar are source agnostic
#include "RaceTint.h"
#include "Settings.h"
#include "SkinApi.h"       // ClearFaceTintFile: a let-go bake comes off the face too

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <new>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace OS::MakeupApi {
    namespace {
        struct TintMask {
            RE::TESTexture* texture;  // 00
            std::uint32_t   colour;   // 08 - 0xAABBGGRR, see the note above
            float           alpha;    // 0C
            std::uint32_t   type;     // 10
        };

        [[nodiscard]] std::uintptr_t ListRoot(RE::PlayerCharacter* a_player) {
            if (!a_player) {
                return 0;
            }
            if (REL::Module::IsVR()) {
                return 0;
            }
            // The tint list moved 8 bytes in 1.7.99 (CommonLib's kAE1799ShiftBytes); let CommonLib resolve it
            // per runtime instead of hard-coding the SE/AE offsets.
            return reinterpret_cast<std::uintptr_t>(&a_player->GetPlayerRuntimeData().tintMasks);
        }

        [[nodiscard]] TintMask** ListData(std::uintptr_t a_base) {
            return a_base ? *reinterpret_cast<TintMask***>(a_base) : nullptr;
        }

        [[nodiscard]] std::uint32_t ListSize(std::uintptr_t a_base) {
            return a_base ? *reinterpret_cast<std::uint32_t*>(a_base + 0x10) : 0u;
        }

        [[nodiscard]] std::uintptr_t OverlayList(std::uintptr_t a_root) {
            return a_root ? *reinterpret_cast<std::uintptr_t*>(a_root + 0x18) : 0u;
        }

        bool g_onBaseListSaid{ false };

        [[nodiscard]] std::uintptr_t LiveList(RE::PlayerCharacter* a_player) {
            const auto root    = ListRoot(a_player);
            const auto overlay = OverlayList(root);
            if (root) {
                const bool onBase = overlay == 0u;
                if (onBase != g_onBaseListSaid) {
                    g_onBaseListSaid = onBase;
                    if (onBase) {
                        spdlog::warn(
                            "Makeup: the tint overlay list is gone, so face reads and writes land on the base list, "
                            "which may bring back the wrong skin tone or war paint");
                    } else {
                        spdlog::debug("Makeup: the tint overlay list is back, so face reads and "
                                     "writes are on the character's own layers again.");
                    }
                }
            }
            return overlay ? overlay : root;
        }

        [[nodiscard]] RE::PlayerCharacter* PlayerFor(RE::Actor* a_actor) {
            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!player || !a_actor || a_actor != static_cast<RE::Actor*>(player)) {
                return nullptr;
            }
            return player;
        }

        [[nodiscard]] TintMask* MaskAt(RE::Actor* a_actor, std::size_t a_index) {
            auto* const player = PlayerFor(a_actor);
            const auto  base   = LiveList(player);
            auto* const data   = ListData(base);
            if (!data || a_index >= ListSize(base)) {
                return nullptr;
            }
            return data[a_index];
        }

        [[nodiscard]] std::string TexturePathOf(const TintMask* a_mask) {
            if (!a_mask || !a_mask->texture) {
                return {};
            }
            const char* const name = a_mask->texture->textureName.c_str();
            return name ? std::string{ name } : std::string{};
        }

        struct OwnedTexture {
            RE::TESTexture* object{ nullptr };
        };
        std::unordered_map<std::size_t, OwnedTexture> g_ownedTextures;

        [[nodiscard]] RE::TESTexture* OwnedTextureFor(std::size_t a_index,
                                                      const RE::TESTexture* a_template) {
            auto& slot = g_ownedTextures[a_index];
            if (slot.object) {
                return slot.object;
            }
            auto* const raw = RE::malloc(sizeof(RE::TESTexture));
            if (!raw) {
                return nullptr;
            }
            // vfptr from the engine's own object, name constructed in place.
            std::memcpy(raw, a_template, sizeof(void*));
            auto* const tex = static_cast<RE::TESTexture*>(raw);
            new (&tex->textureName) RE::BSFixedString();
            slot.object = tex;
            return tex;
        }

        void QueueTintJob(std::uintptr_t a_list, RE::NiSourceTexture* a_texture) {
            using func_t = bool (*)(void*, RE::NiSourceTexture*);
            static REL::Relocation<func_t> func{ REL::RelocationID(26454, 27040) };
            func(reinterpret_cast<void*>(a_list), a_texture);
        }

        [[nodiscard]] RE::NiSourceTexture* FaceTintTexture(RE::Actor* a_actor) {
            auto* const face = a_actor ? a_actor->GetFaceNodeSkinned() : nullptr;
            if (!face) {
                return nullptr;
            }
            RE::NiSourceTexture* out = nullptr;
            RE::BSVisit::TraverseScenegraphGeometries(
                face, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                        a_geom->GetGeometryRuntimeData()
                            .shaderProperty
                            .get());
                    if (!prop) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const mat =
                        static_cast<RE::BSLightingShaderMaterialBase*>(prop->material);
                    if (!mat ||
                        mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    out = static_cast<RE::BSLightingShaderMaterialFacegen*>(mat)
                              ->tintTexture.get();
                    return RE::BSVisit::BSVisitControl::kStop;
                });
            return out;
        }

        [[nodiscard]] bool TintTextureIsAlias(RE::NiSourceTexture* a_texture) {
            auto* const rd = a_texture ? reinterpret_cast<RE::NiTexture::RendererData*>(
                                             a_texture->rendererTexture)
                                       : nullptr;
            return MakeupPlan::JudgeTintBacking(rd != nullptr, rd && rd->texture != nullptr) ==
                   MakeupPlan::TintBacking::kAlias;
        }

        bool PrivatiseFaceTint(const char* a_why) {
            if (!OS::Settings::GetSingleton().privateFaceTint) {
                return false;
            }
            if (auto* const ui = RE::UI::GetSingleton();
                ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                return false;
            }
            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return false;
            }
            const auto  list = LiveList(player);
            auto* const tex  = FaceTintTexture(player);
            if (!list || !tex) {
                return false;
            }
            QueueTintJob(list, tex);
            spdlog::debug("Makeup: drew a private copy of the face tint texture 0x{:X} '{}' ({})",
                         reinterpret_cast<std::uintptr_t>(tex), tex->name.c_str(), a_why);
            return true;
        }

        void Retint() {
            using func_t = void (*)();
            static REL::Relocation<func_t> func{ REL::RelocationID(51521, 52396) };
            func();
            auto* const ui = RE::UI::GetSingleton();
            const bool editing =
                OS::EditorWindow::IsOpen() ||
                (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME));
            if (std::string held; !editing && LookFaceTint::Held(held) &&
                                  LookFaceTint::Apply(RE::PlayerCharacter::GetSingleton())) {
                spdlog::debug("Makeup: the retint took look '{}' off the face, so its "
                             "export went back on.",
                             held);
                return;
            }
            PrivatiseFaceTint("after a retint");
        }

        void PaintBodyFrom(RE::Actor* a_actor, TintMask* a_mask) {
            auto* const npc = a_actor ? a_actor->GetActorBase() : nullptr;
            if (!npc || !a_mask) {
                return;
            }
            RE::NiColorA result{};
            npc->SetSkinFromTint(&result, reinterpret_cast<RE::TintMask*>(a_mask), true);
            a_actor->UpdateSkinColor();
            spdlog::debug(
                "Makeup: body paint asked ({},{},{}) alpha={:.3f}; "
                "bodyTintColor now ({},{},{}).",
                a_mask->colour & 0xFFu, (a_mask->colour >> 8) & 0xFFu,
                (a_mask->colour >> 16) & 0xFFu, a_mask->alpha,
                npc->bodyTintColor.red, npc->bodyTintColor.green,
                npc->bodyTintColor.blue);
            OverlayApi::ArmNodePropertyPush(a_actor);
        }

        [[nodiscard]] TintMask* SkinToneMaskIn(RE::Actor* a_actor) {
            auto* const player = PlayerFor(a_actor);
            const auto  live   = LiveList(player);
            auto* const data   = ListData(live);
            const auto  size   = ListSize(live);
            if (!data || size == 0) {
                return nullptr;
            }
            const auto raceSlots         = RaceTint::Slots(a_actor);
            const bool raceAuthoritative = !raceSlots.empty() && raceSlots.size() == size;
            for (std::uint32_t i = 0; i < size; ++i) {
                auto* const mask = data[i];
                if (!mask) {
                    continue;
                }
                const auto type = raceAuthoritative && raceSlots[i].known ? raceSlots[i].type
                                                                          : mask->type;
                if (type == static_cast<std::uint32_t>(MakeupPlan::Type::kSkinTone)) {
                    return mask;
                }
            }
            for (std::uint32_t i = 0; i < size; ++i) {
                auto* const mask = data[i];
                if (mask && mask->texture &&
                    MakeupPlan::IsSkinToneTexture(mask->texture->textureName.c_str())) {
                    return mask;
                }
            }
            return nullptr;
        }

        [[nodiscard]] std::string OriginPhrase(RE::Actor* a_actor) {
            auto* const player = PlayerFor(a_actor);
            const auto  root   = ListRoot(player);
            if (!root) {
                return "no tint list (this runtime's offset is not measured)";
            }
            const auto overlay = OverlayList(root);
            if (!overlay) {
                return fmt::format("the base tint list, {} layer(s), no overlay installed",
                                   ListSize(root));
            }
            return fmt::format(
                "the OVERLAY tint list, {} layer(s), over a base of {}", ListSize(overlay),
                ListSize(root));
        }

        bool g_censusDone{ false };

        void CensusTextures(RE::Actor* a_actor, const std::vector<TintMask*>& a_masks) {
            if (g_censusDone) {
                return;
            }
            g_censusDone = true;
            std::unordered_map<const void*, std::size_t> seen;
            std::size_t                                  shared = 0;
            std::size_t                                  absent = 0;
            for (const auto* mask : a_masks) {
                if (!mask) {
                    continue;
                }
                if (!mask->texture) {
                    ++absent;
                    continue;
                }
                if (++seen[mask->texture] == 2) {
                    ++shared;
                }
            }

            const auto  raceSlots = RaceTint::Slots(a_actor);
            std::size_t fromRace  = 0;
            for (std::size_t i = 0; i < a_masks.size() && i < raceSlots.size(); ++i) {
                if (a_masks[i] && a_masks[i]->texture &&
                    a_masks[i]->texture == raceSlots[i].textureObject) {
                    ++fromRace;
                }
            }

            spdlog::debug(
                "Makeup: {} layers, {} race slots, {} with no TESTexture, {} textures shared by more than one layer, "
                "{} pointing at the race record's own.{}{}",
                a_masks.size(), raceSlots.size(), absent, shared, fromRace,
                shared != 0 ? " SHARED TEXTURES: setting one layer's art would change another's,"
                              " so the texture control must allocate rather than assign."
                            : "",
                fromRace != 0
                    ? " RACE OWNED TEXTURES: writing a texture path onto one of those layers"
                      " edits the race record and changes every character of that race."
                    : "");
        }

        [[nodiscard]] std::vector<TintMask*> CollectMasks(RE::Actor* a_actor) {
            std::vector<TintMask*> out;
            auto* const            player = PlayerFor(a_actor);
            const auto             base   = LiveList(player);
            auto* const            data   = ListData(base);
            const auto             size   = ListSize(base);
            if (!data) {
                return out;
            }
            out.reserve(size);
            for (std::uint32_t i = 0; i < size; ++i) {
                out.push_back(data[i]);
            }
            return out;
        }
    }  // namespace

    bool IsPlayer(RE::Actor* a_actor) { return PlayerFor(a_actor) != nullptr; }

    Status GetStatus(RE::Actor* a_actor) {
        auto* const player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return Status::kNoPlayer;
        }
        if (!IsPlayer(a_actor)) {
            return Status::kNotThePlayer;
        }
        return ListSize(LiveList(player)) == 0 ? Status::kEmptyList : Status::kReady;
    }

    std::vector<MakeupPlan::Layer> Layers(RE::Actor* a_actor) {
        std::vector<MakeupPlan::Layer> out;
        const auto                     masks = CollectMasks(a_actor);
        out.reserve(masks.size());
        for (std::size_t i = 0; i < masks.size(); ++i) {
            MakeupPlan::Layer layer{};
            layer.index = static_cast<std::uint32_t>(i);
            layer.type  = masks[i] ? masks[i]->type : 0u;
            out.push_back(layer);
        }
        const auto raceSlots = RaceTint::Slots(a_actor);
        if (raceSlots.size() == out.size()) {
            std::size_t retyped = 0;
            for (std::size_t i = 0; i < out.size(); ++i) {
                if (raceSlots[i].known && out[i].type != raceSlots[i].type) {
                    out[i].type = raceSlots[i].type;
                    ++retyped;
                }
            }
            if (retyped != 0) {
                static std::size_t s_lastSaid = 0;
                const std::size_t  key        = (retyped << 16) ^ out.size();
                if (key != s_lastSaid) {
                    s_lastSaid = key;
                    spdlog::debug(
                        "Makeup: {} of {} layer types taken from the race record, as the live fields differ after a "
                        "reload",
                        retyped, out.size());
                }
            }
        }
        return out;
    }

    MakeupPlan::Snapshot Read(RE::Actor* a_actor) {
        MakeupPlan::Snapshot out;
        const auto           masks = CollectMasks(a_actor);
        CensusTextures(a_actor, masks);
        out.reserve(masks.size());
        for (const auto* mask : masks) {
            MakeupPlan::LayerState state{};
            if (mask) {
                state.texture    = TexturePathOf(mask);
                state.hasTexture = !state.texture.empty();
                if (OverlayTransform::IsBakedPath(state.texture)) {
                    const auto decoded = OverlayBake::ReadSidecar(state.texture);
                    if (decoded.ok) {
                        state.transform = decoded.transform;
                        state.texture   = decoded.source;
                    } else {
                        static std::unordered_set<std::string> s_said;
                        if (s_said.insert(state.texture).second) {
                            spdlog::warn(
                                "Makeup: '{}' is a baked layer with no sidecar beside it, so "
                                "its art and position cannot be read back; shown as it is.",
                                state.texture);
                        }
                    }
                }
                state.tint       = MakeupPlan::EngineTintFrom(mask->colour);
                state.strength = MakeupPlan::ClampStrength(mask->alpha);
            }
            out.push_back(std::move(state));
        }
        return out;
    }

    // ---- the write itself, on the game thread -------------------------------
    static void WriteNow(RE::ActorHandle a_handle, const std::vector<std::size_t>& a_indices,
                         const MakeupPlan::Snapshot& a_state) {
        const auto  handle  = a_handle;
        const auto& indices = a_indices;
        const auto& state   = a_state;
        {
            const auto  ptr   = handle.get();
            auto* const actor = ptr ? ptr.get() : nullptr;
            if (!actor || !IsPlayer(actor)) {
                return;
            }
            if (!MakeupPlan::WithinCeiling(state)) {
                return;
            }
            const auto raceSlots = RaceTint::Slots(actor);
            const bool raceAuthoritative =
                !raceSlots.empty() && raceSlots.size() == ListSize(LiveList(PlayerFor(actor)));
            bool      wrote    = false;
            TintMask* skinMask = nullptr;
            OverlayPlan::Rgb skinTint{};
            float            skinStrength{ 1.0f };
            for (const auto index : indices) {
                if (index >= state.size()) {
                    continue;
                }
                auto* const mask = MaskAt(actor, index);
                if (!mask) {
                    continue;
                }
                const auto& want = state[index];
                mask->colour = MakeupPlan::PackEngineColour(want.tint, want.strength);
                mask->alpha  = MakeupPlan::ClampStrength(want.strength);
                if (want.hasTexture && !want.texture.empty() && mask->texture) {
                    const auto* const raceSlot =
                        raceAuthoritative && index < raceSlots.size() && raceSlots[index].known
                            ? &raceSlots[index]
                            : nullptr;
                    const auto* const raceObject =
                        raceSlot ? static_cast<const RE::TESTexture*>(raceSlot->textureObject)
                                 : nullptr;
                    const auto wire = MakeupPlan::WirePath(want);
                    if (raceSlot && !raceSlot->texture.empty() &&
                        _stricmp(raceSlot->texture.c_str(), wire.c_str()) == 0) {
                        if (raceObject && mask->texture != raceObject) {
                            mask->texture =
                                const_cast<RE::TESTexture*>(raceObject);
                        }
                    } else if (raceObject && mask->texture == raceObject) {
                        // Never write through a race-owned pointer
                        if (auto* const own = OwnedTextureFor(index, raceObject)) {
                            own->textureName = RE::BSFixedString{ wire.c_str() };
                            mask->texture    = own;
                        }
                    } else {
                        // The mask's texture is already not the race's: either our earlier swap or an object another
                        // mod gave the list
                        mask->texture->textureName = RE::BSFixedString{ wire.c_str() };
                    }
                }
                {
                    const auto type =
                        raceAuthoritative && index < raceSlots.size() && raceSlots[index].known
                            ? raceSlots[index].type
                            : mask->type;
                    if (type == static_cast<std::uint32_t>(MakeupPlan::Type::kSkinTone)) {
                        skinMask     = mask;
                        skinTint     = want.tint;
                        skinStrength = want.strength;
                    }
                }
                const auto wrote_ = MakeupPlan::WirePath(want);
                spdlog::debug(
                    "Makeup: wrote {:2d} alpha={:.3f} wanted='{}'{} -> mask now "
                    "'{}'{}",
                    index, want.strength,
                    want.hasTexture ? want.texture : "(kept)",
                    (want.hasTexture && !OverlayTransform::IsIdentity(want.transform))
                        ? std::format(" moved (x{:.3f} y{:.3f} s{:.3f} r{:.1f}) -> '{}'",
                                      want.transform.offsetX, want.transform.offsetY,
                                      want.transform.scale, want.transform.rotationDeg, wrote_)
                        : std::string{},
                    mask->texture ? TexturePathOf(mask) : "(no TESTexture)",
                    (want.hasTexture && mask->texture &&
                     _stricmp(TexturePathOf(mask).c_str(), wrote_.c_str()) != 0)
                        ? "  ⚠ MISMATCH"
                        : "");
                wrote = true;
            }
            if (skinMask) {
                HoldSkinTone(skinTint, skinStrength);
                spdlog::debug(
                    "Makeup: the skin tone edit becomes the held tone ({},{},{}) at alpha {:.3f}",
                    skinTint.r, skinTint.g, skinTint.b,
                    MakeupPlan::ClampStrength(skinStrength));
            }
            if (wrote) {
                Retint();
                ArmDelayedFaceRebake();
            }
            if (skinMask) {
                PaintBodyFrom(actor, skinMask);
            }
            MakeupBaseline::SyncFromList(actor);
            SyncSavedLayers(actor, false);
            // And the worn-set watch learns this write was ours.
            NoteOwnWrite(actor);
        }
    }

    void Write(RE::Actor* a_actor, const std::vector<std::size_t>& a_indices,
               const MakeupPlan::Snapshot& a_state) {
        if (a_indices.empty() || !IsPlayer(a_actor)) {
            return;
        }
        auto* const task = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        if (!MakeupPlan::WithinCeiling(a_state)) {
            spdlog::warn(
                "Makeup: refused a write of {} layer(s), as it would leave {} worn past the limit of {} and crash the "
                "face shader",
                a_indices.size(), MakeupPlan::UsedIn(a_state), MakeupPlan::kMaxWornLayers);
            return;
        }

        std::vector<std::size_t> needBake;
        for (const auto index : a_indices) {
            if (index >= a_state.size()) {
                continue;
            }
            const auto& want = a_state[index];
            if (want.hasTexture && !want.texture.empty() &&
                !OverlayTransform::IsIdentity(want.transform)) {
                needBake.push_back(index);
            }
        }
        if (needBake.empty()) {
            task->AddTask([handle, indices = a_indices, state = a_state] {
                WriteNow(handle, indices, state);
            });
            return;
        }

        // The join is shared and the callbacks are all on the game thread, so the counter needs no lock:
        // OverlayBake::Ensure continues through RunOnGameThread whether it hit, queued or refused
        struct Join {
            std::vector<std::size_t> indices;
            MakeupPlan::Snapshot     state;
            std::size_t              waiting{ 0 };
        };
        auto join     = std::make_shared<Join>();
        join->indices = a_indices;
        join->state   = a_state;
        join->waiting = needBake.size();
        for (const auto index : needBake) {
            const auto source = a_state[index].texture;
            OverlayBake::Ensure(
                source, a_state[index].transform, [handle, join, index, source](bool a_ok) {
                    if (!a_ok) {
                        spdlog::warn(
                            "Makeup: the bake for '{}' on layer {} could not be made, so the "
                            "layer is written at the art as authored.",
                            source, index);
                        if (index < join->state.size()) {
                            join->state[index].transform = OverlayTransform::Transform{};
                        }
                    }
                    if (--join->waiting == 0) {
                        WriteNow(handle, join->indices, join->state);
                    }
                });
        }
    }

    void SyncBodyToSkinTone(RE::Actor* a_actor) {
        if (!IsPlayer(a_actor)) {
            return;
        }
        auto* const task = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        task->AddTask([handle] {
            const auto  ptr   = handle.get();
            auto* const actor = ptr ? ptr.get() : nullptr;
            if (!actor || !IsPlayer(actor)) {
                return;
            }
            const auto raceSlots = RaceTint::Slots(actor);
            const auto liveSize  = ListSize(LiveList(PlayerFor(actor)));
            if (!raceSlots.empty() && raceSlots.size() != liveSize) {
                spdlog::warn(
                    "Makeup: body sync skipped. {} and this race's record carries {}, so its skin tone belongs to "
                    "another race",
                    OriginPhrase(actor), raceSlots.size());
                return;
            }
            auto* const mask = SkinToneMaskIn(actor);
            if (!mask) {
                spdlog::debug(
                    "Makeup: the body sync found no skin tone layer in {}, so "
                    "the body keeps the colour it has.",
                    OriginPhrase(actor));
                return;
            }
            PaintBodyFrom(actor, mask);
            spdlog::debug(
                "Makeup: the body takes its colour from the skin tone layer of "
                "{} (alpha {:.3f}).",
                OriginPhrase(actor), mask->alpha);
        });
    }

    void PaintBodyFromTint(RE::Actor* a_actor, const OverlayPlan::Rgb& a_tint,
                           float a_strength) {
        if (!IsPlayer(a_actor)) {
            return;
        }
        auto* const task = SKSE::GetTaskInterface();
        if (!task) {
            return;
        }
        const auto handle = a_actor->GetHandle();
        task->AddTask([handle, tint = a_tint, strength = a_strength] {
            const auto  ptr   = handle.get();
            auto* const actor = ptr ? ptr.get() : nullptr;
            if (!actor || !IsPlayer(actor)) {
                return;
            }
            TintMask  scratch{};
            TintMask* live = SkinToneMaskIn(actor);
            TintMask* use  = live;
            if (live) {
                live->colour = MakeupPlan::PackEngineColour(tint, strength);
                live->alpha  = MakeupPlan::ClampStrength(strength);
            } else {
                scratch.texture = nullptr;
                scratch.colour  = MakeupPlan::PackEngineColour(tint, strength);
                scratch.alpha   = MakeupPlan::ClampStrength(strength);
                scratch.type    = static_cast<std::uint32_t>(MakeupPlan::Type::kSkinTone);
                use             = &scratch;
            }
            PaintBodyFrom(actor, use);
            if (live) {
                NoteOwnWrite(actor);
            }
            HoldSkinTone(tint, strength);
            spdlog::debug(
                "Makeup: the body takes the captured skin tone ({},{},{}) at "
                "alpha {:.3f}, written into {} of {}.",
                tint.r, tint.g, tint.b, MakeupPlan::ClampStrength(strength),
                live ? "the live skin tone slot" : "a scratch mask (no live slot)",
                OriginPhrase(actor));
        });
    }

    namespace {
        bool             g_holdSkin{ false };
        bool             g_rebakeOwed{ false };
        std::chrono::steady_clock::time_point g_rebakeWindowUntil{};
        OverlayPlan::Rgb g_holdTint{};
        float            g_holdStrength{ 1.0f };
        // The delayed rebake's whole state. A zero due-time means nothing is
        // armed, which is the case almost always and costs one comparison a tick.
        std::chrono::steady_clock::time_point g_faceCheckDueAt{};
        int                                   g_faceChecksLeft{ 0 };
        std::chrono::steady_clock::time_point g_faceWatchQuietUntil{};
        bool                                  g_faceWatchNoHoldSaid{ false };
        bool                                  g_faceCheckFromBuild{ false };
    }

    namespace {
        // a_found separates "there is no facegen head" from "there is one and its
        // tint texture has no name". The caller must not treat those alike.
        [[nodiscard]] std::string HeadTintTextureName(RE::Actor* a_actor,
                                                      bool*      a_found) {
            if (a_found) {
                *a_found = false;
            }
            auto* const face = a_actor ? a_actor->GetFaceNodeSkinned() : nullptr;
            if (!face) {
                return {};
            }
            std::string out;
            bool        found = false;
            RE::BSVisit::TraverseScenegraphGeometries(
                face, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                        a_geom->GetGeometryRuntimeData()
                            .shaderProperty
                            .get());
                    if (!prop) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const mat =
                        static_cast<RE::BSLightingShaderMaterialBase*>(prop->material);
                    if (!mat ||
                        mat->GetFeature() != RE::BSShaderMaterial::Feature::kFaceGen) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const fg =
                        static_cast<RE::BSLightingShaderMaterialFacegen*>(mat);
                    if (auto* const tt = fg->tintTexture.get()) {
                        out = tt->name.c_str();
                    }
                    found = true;
                    return RE::BSVisit::BSVisitControl::kStop;
                });
            if (a_found) {
                *a_found = found;
            }
            return out;
        }
    }

    void StandDownFaceWatch(int a_milliseconds) {
        g_faceChecksLeft      = 0;
        g_faceCheckFromBuild  = false;
        g_faceWatchQuietUntil = std::chrono::steady_clock::now() +
                                std::chrono::milliseconds(a_milliseconds);
        spdlog::debug("Makeup: the face watch stands down for {} ms, because this "
                     "face was applied on purpose.",
                     a_milliseconds);
    }

    void ArmDelayedFaceRebake() {
        if (std::chrono::steady_clock::now() < g_faceWatchQuietUntil) {
            return;
        }
        if (!g_holdSkin) {
            if (!g_faceWatchNoHoldSaid) {
                g_faceWatchNoHoldSaid = true;
                spdlog::debug(
                    "Makeup: a write asked for the face watch with no skin tone held, so there's nothing to put back");
            }
            return;  // not driving this character's colour; not our face to fix
        }
        const bool wasArmed = g_faceChecksLeft > 0;
        g_faceCheckDueAt = std::chrono::steady_clock::now() +
                           std::chrono::milliseconds(MakeupPlan::kFaceWriteFirstLookMs);
        g_faceChecksLeft = MakeupPlan::kFaceLookCount;
        // The rising edge and not every call. Arming is coalescing on purpose,
        // so a drag would otherwise write one line per frame of the drag.
        if (!wasArmed) {
            g_faceCheckFromBuild = false;
            spdlog::debug(
                "Makeup: the face watch is armed, {} looks over the next {:.1f} "
                "seconds and the first of them in {:.1f}.",
                MakeupPlan::kFaceLookCount,
                MakeupPlan::FaceWatchWindowMs(MakeupPlan::kFaceWriteFirstLookMs) /
                    1000.0,
                MakeupPlan::kFaceWriteFirstLookMs / 1000.0);
        }
    }

    void ArmFaceRebakeAfterHeadBuild() {
        if (std::chrono::steady_clock::now() < g_faceWatchQuietUntil) {
            return;
        }
        const bool wasArmed  = g_faceChecksLeft > 0;
        g_faceCheckFromBuild = true;
        g_faceCheckDueAt = std::chrono::steady_clock::now() +
                           std::chrono::milliseconds(MakeupPlan::kFaceBuildFirstLookMs);
        g_faceChecksLeft = MakeupPlan::kFaceLookCount;
        if (!wasArmed) {
            spdlog::debug(
                "Makeup: a head build armed the face watch, {} looks over the next "
                "{:.1f} seconds and the first of them in {:.1f}.",
                MakeupPlan::kFaceLookCount,
                MakeupPlan::FaceWatchWindowMs(MakeupPlan::kFaceBuildFirstLookMs) /
                    1000.0,
                MakeupPlan::kFaceBuildFirstLookMs / 1000.0);
        }
    }

    void RunDelayedFaceRebake(RE::Actor* a_actor) {
        if (g_faceChecksLeft <= 0) {
            return;
        }
        // Belt as well as braces: a cycle armed a frame before the stand-down
        // must not get its looks in afterwards.
        if (std::chrono::steady_clock::now() < g_faceWatchQuietUntil) {
            g_faceChecksLeft     = 0;
            g_faceCheckFromBuild = false;
            return;
        }
        if (std::chrono::steady_clock::now() < g_faceCheckDueAt) {
            return;
        }
        --g_faceChecksLeft;
        g_faceCheckDueAt =
            g_faceChecksLeft > 0
                ? std::chrono::steady_clock::now() +
                      std::chrono::milliseconds(MakeupPlan::kFaceLookSpacingMs)
                : std::chrono::steady_clock::time_point{};
        const bool isPlayer = IsPlayer(a_actor);
        if (!isPlayer) {
            spdlog::debug("Makeup: the face watch gives up before looking; the "
                          "actor is not the player.");
            g_faceChecksLeft     = 0;
            g_faceCheckFromBuild = false;
            return;
        }
        if (!g_holdSkin && !g_faceCheckFromBuild) {
            spdlog::debug("Makeup: the face watch gives up before looking; no tone "
                          "is held and no head build asked.");
            g_faceChecksLeft = 0;
            return;
        }
        bool       haveHead = false;
        const auto name     = HeadTintTextureName(a_actor, &haveHead);
        switch (MakeupPlan::JudgeFaceTint(haveHead, name)) {
            case MakeupPlan::FaceTintVerdict::kNoHead:
                spdlog::debug("Makeup: the face watch found no facegen head to "
                              "read ({} look(s) left).",
                              g_faceChecksLeft);
                return;
            case MakeupPlan::FaceTintVerdict::kOurs:
                spdlog::debug("Makeup: the face watch looked and the head still "
                              "wears the live bake ({} look(s) left).",
                              g_faceChecksLeft);
                return;
            case MakeupPlan::FaceTintVerdict::kCompositeGone:
                spdlog::debug(
                    "Makeup: the head's tint slot has an unnamed texture, so the face is rebaked ({} look(s) left)",
                    g_faceChecksLeft);
                break;
            case MakeupPlan::FaceTintVerdict::kPresetFace:
                if (std::string held; LookFaceTint::Held(held) &&
                                      MakeupPlan::NamesTheSameExport(
                                          name, LookFaceTint::PathFor(held))) {
                    spdlog::debug(
                        "Makeup: the head's tint slot has '{}', the face this character holds, so it's left alone ({} "
                        "look(s) left)",
                                 name, g_faceChecksLeft);
                    break;
                }
                spdlog::debug(
                    "Makeup: the head's tint slot has '{}', an export this character doesn't hold, so the face is "
                    "rebaked ({} look(s) left)",
                             name, g_faceChecksLeft);
                break;
            case MakeupPlan::FaceTintVerdict::kDisplaced:
                if (!g_holdSkin) {
                    spdlog::debug("Makeup: the face watch found '{}' on the head "
                                  "and no tone held, so it is left alone ({} "
                                  "look(s) left).",
                                  name, g_faceChecksLeft);
                    return;
                }
                spdlog::debug(
                    "Makeup: the head's tint slot has '{}' rather than the live bake, so the face is rebaked ({} "
                    "look(s) left)",
                    name, g_faceChecksLeft);
                break;
        }
        Retint();
    }

    void HoldSkinTone(const OverlayPlan::Rgb& a_tint, float a_strength) {
        g_faceWatchNoHoldSaid = false;  // a new hold earns a fresh answer
        g_holdSkin     = true;
        g_holdTint     = a_tint;
        g_holdStrength = MakeupPlan::ClampStrength(a_strength);
    }

    void ReleaseSkinTone() {
        g_faceChecksLeft     = 0;
        g_faceCheckDueAt     = {};
        g_faceCheckFromBuild = false;
        if (g_holdSkin) {
            spdlog::debug("Makeup: the held skin tone is released; the character's own "
                         "colour is whatever this save carries.");
        }
        g_holdSkin = false;
    }

    bool HoldsSkinTone() { return g_holdSkin; }

    bool HeldSkinTone(OverlayPlan::Rgb& a_tint, float& a_strength) {
        if (!g_holdSkin) {
            return false;
        }
        a_tint     = g_holdTint;
        a_strength = g_holdStrength;
        return true;
    }

    static void ReassertSkinToneNow(RE::Actor* a_actor) {
        if (!Settings::GetSingleton().keepColoursAfterRebuild) {
            static std::atomic<bool> said{ false };
            if (!said.exchange(true)) {
                spdlog::debug(
                    "Makeup: the skin tone reassert is off for this session, as [Compat] bKeepColoursAfterRebuild is "
                    "off, so the head and body may stop matching");
            }
            return;
        }
        if (!g_holdSkin || !IsPlayer(a_actor)) {
            return;
        }
        auto* const mask = SkinToneMaskIn(a_actor);
        const auto  want = MakeupPlan::PackEngineColour(g_holdTint, g_holdStrength);
        if (mask && mask->colour == want &&
            mask->alpha == MakeupPlan::ClampStrength(g_holdStrength)) {
            return;  // nothing put it back this time
        }
        TintMask scratch{};
        TintMask* use = mask;
        if (mask) {
            mask->colour = want;
            mask->alpha  = MakeupPlan::ClampStrength(g_holdStrength);
        } else {
            scratch.colour = want;
            scratch.alpha  = MakeupPlan::ClampStrength(g_holdStrength);
            scratch.type   = static_cast<std::uint32_t>(MakeupPlan::Type::kSkinTone);
            use            = &scratch;
        }
        PaintBodyFrom(a_actor, use);
        spdlog::debug("Makeup: skin tone re-asserted after a head build ({},{},{}).",
                      g_holdTint.r, g_holdTint.g, g_holdTint.b);
        if (mask) {
            SyncSavedLayers(a_actor, false);
            NoteOwnWrite(a_actor);
        }
    }

    namespace {
        struct WornReading {
            std::string         signature;
            std::string         worn;
            MakeupPlan::WornSet set;
            std::size_t         count{ 0 };
            std::uint32_t       size{ 0 };
        };

        WornReading g_last;
        bool        g_wornSeeded{ false };
        // When the character editor opened, for the init window the watch
        // answers by time in. Zero when it is not open.
        std::chrono::steady_clock::time_point g_editorOpenedAt{};
        constexpr auto kEditorInitWindow = std::chrono::seconds{ 3 };
        MakeupPlan::WornSet g_copy;
        bool                g_copyKnown{ false };
        MakeupPlan::WornSet g_visitOpen;
        bool                g_visitOpenKnown{ false };
        std::chrono::steady_clock::time_point g_loadEdgeAt{};
        std::chrono::steady_clock::time_point g_applySeenAt{};
        bool                                  g_replayOwedAfterLoad{ false };
        constexpr auto kReplayAfterLoad  = std::chrono::seconds{ 90 };
        constexpr auto kReplayAfterApply = std::chrono::seconds{ 3 };

        [[nodiscard]] WornReading ReadWornSet(RE::PlayerCharacter* a_player) {
            WornReading out;
            const auto  live = LiveList(a_player);
            auto* const data = ListData(live);
            out.size         = ListSize(live);
            out.set.size     = out.size;
            if (data) {
                for (std::uint32_t i = 0; i < out.size; ++i) {
                    auto* const mask = data[i];
                    if (!mask || mask->alpha <= 0.0f) {
                        continue;
                    }
                    ++out.count;
                    const char* const name =
                        mask->texture ? mask->texture->textureName.c_str() : nullptr;
                    MakeupPlan::WornSlot slot;
                    slot.index   = i;
                    slot.alpha   = OverlayPlan::AlphaByte(mask->alpha);
                    slot.texture = name ? name : "";
                    slot.tone = MakeupPlan::IsSkinToneTexture(slot.texture);
                    out.signature += fmt::format("{}@{}:{};", i, slot.alpha, slot.texture);
                    if (!out.worn.empty()) {
                        out.worn += "  ";
                    }
                    out.worn += fmt::format("{}@{} '{}'", i, slot.alpha,
                                            name ? MakeupPlan::DisplayName(name)
                                                 : std::string{ "(none)" });
                    out.set.slots.push_back(std::move(slot));
                }
            }
            out.signature += fmt::format("|{}|{}", out.size, live == 0 ? "none" : "list");
            return out;
        }

        [[nodiscard]] std::size_t PushRecord(RE::PlayerCharacter* a_player) {
            const auto written = MakeupBaseline::ReassertRecord(a_player);
            g_last             = ReadWornSet(a_player);
            return written;
        }

        void RememberCopy(const WornReading& a_reading, const char* a_why) {
            g_copy      = a_reading.set;
            g_copyKnown = true;
            spdlog::debug(
                "Makeup: remembered RaceMenu's copy of the tint list ({}): {} worn of {}: {}",
                a_why, a_reading.count, a_reading.size,
                a_reading.worn.empty() ? "(none)" : a_reading.worn);
        }
    }  // namespace

    void NoteOwnWrite(RE::Actor* a_actor) {
        auto* const player = PlayerFor(a_actor);
        if (!player) {
            return;
        }
        g_last       = ReadWornSet(player);
        g_wornSeeded = true;
    }

    void NoteEditorOpened() {
        g_editorOpenedAt = std::chrono::steady_clock::now();
        // What the face wears on the way in, before the editor's init has run,
        // for the close edge to judge a held baked face against.
        g_visitOpenKnown = false;
        if (auto* const player = RE::PlayerCharacter::GetSingleton()) {
            g_visitOpen      = ReadWornSet(player).set;
            g_visitOpenKnown = true;
        }
    }

    void NoteEditorClosed(RE::Actor* a_actor) {
        g_editorOpenedAt = {};
        auto* const player = PlayerFor(a_actor);
        if (!player) {
            return;
        }
        const auto closed = ReadWornSet(player);
        RememberCopy(closed, "the character editor closed on it");

        std::string held;
        const bool  wasKnown = g_visitOpenKnown;
        g_visitOpenKnown     = false;
        if (wasKnown && LookFaceTint::Held(held)) {
            if (MakeupPlan::VisitChangedMakeup(g_visitOpen, closed.set)) {
                LookFaceTint::Clear();
                SkinApi::ClearFaceTintFile(player);
                RebakeFaceTint();
                spdlog::debug(
                    "Makeup: the character editor changed the makeup while look '{}' held a baked face, so the bake "
                    "is let go ({} worn). Apply the look again to restore it",
                             held, closed.count);
            } else {
                spdlog::debug("Makeup: the character editor left the makeup as it found it, "
                             "so look '{}' keeps its baked face.",
                             held);
            }
        }
    }

    void NoteHeartbeat(RE::Actor* a_actor) {
        auto* const player = PlayerFor(a_actor);
        if (!player) {
            return;
        }
        auto reading = ReadWornSet(player);
        if (!g_wornSeeded) {
            g_wornSeeded = true;
            g_last       = std::move(reading);
            return;
        }
        if (reading.signature == g_last.signature) {
            return;
        }
        const auto now     = std::chrono::steady_clock::now();
        const auto changed = MakeupPlan::WornSlotsChanged(g_last.set, reading.set);
        const auto change  = MakeupPlan::ClassifyWornChange(g_last.set, reading.set);
        g_last             = reading;
        const std::string& worn = reading.worn.empty() ? std::string{ "(none)" } : reading.worn;
        // Not during an apply: its steps own the list, and RaceMenu's
        // LoadCharacterEx writes the preset's tints between them on purpose.
        if (ProfileApply::InFlight()) {
            g_applySeenAt = now;
            spdlog::debug("Makeup: the worn set changed on the heartbeat, mid-apply: {} worn "
                         "of {} ({}): {}",
                         reading.count, reading.size, ListOrigin(player), worn);
            return;
        }
        auto* const ui         = RE::UI::GetSingleton();
        const bool  editorOpen = ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
        if (!editorOpen) {
            spdlog::debug("Makeup: the worn set changed on the heartbeat: {} worn of {} ({}): {}",
                         reading.count, reading.size, ListOrigin(player), worn);
            const bool firstAfterLoad =
                g_replayOwedAfterLoad &&
                g_loadEdgeAt != std::chrono::steady_clock::time_point{} &&
                now - g_loadEdgeAt < kReplayAfterLoad;
            const bool afterApply =
                g_applySeenAt != std::chrono::steady_clock::time_point{} &&
                now - g_applySeenAt < kReplayAfterApply;
            if (MakeupPlan::RemembersAsCopy(change, reading.size, firstAfterLoad, afterApply)) {
                g_replayOwedAfterLoad = false;
                RememberCopy(reading, firstAfterLoad ? "it replayed after the load"
                                                     : "it replayed after the apply");
            }
            const auto written = PushRecord(player);
            if (written != 0 || reading.count != 0) {
                spdlog::debug("Makeup: the change was not ours, so the record was put back "
                             "over it ({} written).",
                             written);
            }
            return;
        }
        // Inside the character editor: by content, not by time alone.
        const bool withinInit =
            g_editorOpenedAt != std::chrono::steady_clock::time_point{} &&
            now - g_editorOpenedAt <= kEditorInitWindow;
        const bool matches = g_copyKnown && MakeupPlan::SameWornSet(g_copy, reading.set);
        switch (MakeupPlan::JudgeEditorChange(withinInit, change, g_copyKnown, matches)) {
            case MakeupPlan::EditorVerdict::kNothing:
                return;
            case MakeupPlan::EditorVerdict::kUsersSlot:
                spdlog::debug("Makeup: one slot moved inside the character editor, the "
                              "user's, left alone: {} worn of {}: {}",
                              reading.count, reading.size, worn);
                return;
            case MakeupPlan::EditorVerdict::kUsersWholesale:
                spdlog::debug(
                    "Makeup: the worn set changed in the character editor ({} slot(s)) and isn't RaceMenu's copy, so "
                    "it's the user's and left alone: {} worn of {}: {}",
                    changed, reading.count, reading.size, worn);
                return;
            case MakeupPlan::EditorVerdict::kUnknownWholesale:
                spdlog::debug(
                    "Makeup: the worn set changed in the character editor ({} slot(s)) with no RaceMenu copy to "
                    "compare, so it's left alone: {} worn of {}: {}",
                    changed, reading.count, reading.size, worn);
                return;
            case MakeupPlan::EditorVerdict::kInit:
                spdlog::debug("Makeup: the worn set changed inside the character editor's init "
                             "window ({} slot(s)): {} worn of {}: {}",
                             changed, reading.count, reading.size, worn);
                break;
            case MakeupPlan::EditorVerdict::kReplay:
                spdlog::debug(
                    "Makeup: the worn set changed in the character editor ({} slot(s)) to RaceMenu's copy, its replay "
                    "after a head build: {} worn of {}: {}",
                    changed, reading.count, reading.size, worn);
                break;
        }
        const auto written = PushRecord(player);
        if (written != 0 || reading.count != 0) {
            spdlog::debug("Makeup: the change was not ours, so the record was put back over "
                         "it ({} written).",
                         written);
        }
    }

    bool RebuildListForRace(RE::Actor* a_actor, bool a_switched) {
        auto* const player = PlayerFor(a_actor);
        if (!player) {
            return false;
        }
        const auto root = ListRoot(player);
        if (!root) {
            return false;
        }
        const auto raceSlots = RaceTint::Slots(a_actor);
        const auto before    = ListSize(root);
        if (!MakeupPlan::NeedsRaceRebuild(a_switched, raceSlots.size(), before)) {
            return false;
        }
        using func_t = void (*)(RE::PlayerCharacter*);
        static REL::Relocation<func_t> rebuild{ REL::RelocationID(39610, 40696) };
        rebuild(player);
        const auto after   = ListSize(root);
        const auto overlay = OverlayList(root);
        spdlog::debug(
            "Makeup: rebuilt the live tint list to this race's slots ({} -> {} layer(s), the race carries {}), "
            "because {}. The look's makeup is written after this",
            before, after, raceSlots.size(),
            a_switched ? "this apply switched the race or the sex"
                       : "the list was another race's length");
        if (overlay) {
            spdlog::warn(
                "Makeup: a tint overlay list of {} layer(s) sits over the rebuilt base, which the rebuild doesn't "
                "reach",
                ListSize(overlay));
        }
        NoteOwnWrite(a_actor);
        SyncSavedLayers(a_actor, false);
        return true;
    }

    void ReassertSkinTone(RE::Actor* a_actor) {
        if (auto* const ui = RE::UI::GetSingleton();
            ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return;
        }
        ReassertSkinToneNow(a_actor);
    }

    void DumpWorn(RE::Actor* a_actor, const char* a_where) {
        if (!spdlog::should_log(spdlog::level::debug)) {
            return;
        }
        auto* const player = PlayerFor(a_actor);
        if (!player) {
            return;
        }
        const auto  layers = Layers(player);
        const auto  state  = Read(player);
        std::string worn;
        std::size_t count = 0;
        for (std::size_t i = 0; i < layers.size() && i < state.size(); ++i) {
            if (!MakeupPlan::Occupied(state[i])) {
                continue;
            }
            ++count;
            if (!worn.empty()) {
                worn += "  ";
            }
            worn += fmt::format("{}:{}@{} '{}'", i, MakeupPlan::IdFor(layers[i].type),
                                OverlayPlan::AlphaByte(state[i].strength),
                                state[i].hasTexture ? MakeupPlan::DisplayName(state[i].texture)
                                                    : std::string{ "(none)" });
        }
        spdlog::debug("Makeup: live list [{}]: {}; {} worn of {}: {}", a_where,
                      ListOrigin(player), count, layers.size(),
                      worn.empty() ? "(none)" : worn);
    }

    void DumpSavedLayers(RE::Actor* a_actor, const char* a_where) {
        if (!spdlog::should_log(spdlog::level::debug)) {
            return;
        }
        auto* const player = PlayerFor(a_actor);
        auto* const base   = player ? player->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        if (!base->tintLayers) {
            spdlog::debug("Makeup: saved tint layers [{}]: none, the base carries no array.",
                          a_where);
            return;
        }
        std::string worn;
        std::size_t count = 0;
        std::size_t total = 0;
        for (auto* const layer : *base->tintLayers) {
            if (!layer) {
                continue;
            }
            ++total;
            if (layer->interpolationValue == 0) {
                continue;
            }
            ++count;
            if (!worn.empty()) {
                worn += ' ';
            }
            worn += fmt::format("{}@{}", layer->tintIndex, layer->interpolationValue);
        }
        spdlog::debug("Makeup: saved tint layers [{}]: {} of {} carry strength: {}", a_where,
                      count, total, worn.empty() ? "(none)" : worn);
    }

    void SyncSavedLayers(RE::Actor* a_actor, bool a_editorClosing) {
        auto* const player = PlayerFor(a_actor);
        if (!player) {
            return;
        }
        if (!a_editorClosing) {
            if (auto* const ui = RE::UI::GetSingleton();
                ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
                return;
            }
        }
        auto* const base = player->GetActorBase();
        if (!base) {
            return;
        }
        auto* const race = player->GetRace() ? player->GetRace() : base->GetRace();
        if (!race) {
            return;
        }
        // Same sex rule as RaceTint::Slots: kNone is -1 as an unsigned.
        const auto  sex   = base->GetSex();
        const auto  which = sex == RE::SEXES::kFemale ? RE::SEXES::kFemale : RE::SEXES::kMale;
        auto* const face  = race->faceRelatedData[which];
        if (!face || !face->tintMasks) {
            return;
        }
        const auto  live = LiveList(player);
        auto* const data = ListData(live);
        const auto  size = ListSize(live);
        if (!data || size == 0) {
            return;
        }
        MakeupPlan::Snapshot states;
        std::vector<int>     indices;
        states.reserve(size);
        indices.reserve(size);
        for (std::uint32_t i = 0; i < size; ++i) {
            MakeupPlan::LayerState state{};
            int                    index = MakeupPlan::kNoTintIndex;
            if (auto* const mask = data[i]) {
                state.tint     = MakeupPlan::EngineTintFrom(mask->colour);
                state.strength = mask->alpha;
                if (i < face->tintMasks->size()) {
                    if (auto* const asset = (*face->tintMasks)[i]) {
                        index = asset->texture.index;
                    }
                }
            }
            states.push_back(std::move(state));
            indices.push_back(index);
        }
        const auto plan = MakeupPlan::PlanSavedLayers(states, indices);
        if (plan.empty()) {
            return;
        }
        // A character the editor has never seen carries no layer array at
        // all; it is made the way the engine makes everything else it frees.
        if (!base->tintLayers) {
            void* const mem = RE::malloc(sizeof(RE::BSTArray<RE::TESNPC::Layer*>));
            if (!mem) {
                return;
            }
            base->tintLayers = new (mem) RE::BSTArray<RE::TESNPC::Layer*>();
        }
        auto&       layers  = *base->tintLayers;
        std::size_t added   = 0;
        std::size_t updated = 0;
        for (const auto& want : plan) {
            RE::TESNPC::Layer* layer = nullptr;
            for (auto* const candidate : layers) {
                if (candidate && candidate->tintIndex == want.tintIndex) {
                    layer = candidate;
                    break;
                }
            }
            if (!layer) {
                void* const mem = RE::malloc(sizeof(RE::TESNPC::Layer));
                if (!mem) {
                    continue;
                }
                layer            = new (mem) RE::TESNPC::Layer{};
                layer->tintIndex = want.tintIndex;
                layers.push_back(layer);
                ++added;
            } else {
                ++updated;
            }
            layer->tintColor.red     = want.tint.r;
            layer->tintColor.green   = want.tint.g;
            layer->tintColor.blue    = want.tint.b;
            layer->tintColor.alpha   = OverlayPlan::AlphaByte(want.strength);
            layer->interpolationValue = MakeupPlan::InterpolationOf(want.strength);
        }
        base->AddChange(RE::TESNPC::ChangeFlags::kFace);
        spdlog::debug(
            "Makeup: {} saved tint layer(s) mirrored from the live list ({} new, {} updated{})",
            plan.size(), added, updated, a_editorClosing ? ", at the editor's close edge" : "");
    }

    void NoteHeadEditorClosed(RE::Actor* a_actor) {
        if (!g_holdSkin || !IsPlayer(a_actor)) {
            return;
        }
        spdlog::debug("Makeup: the character editor closed and the look's skin tone is "
                     "re-asserted over the list its head build restored.");
        ReassertSkinToneNow(a_actor);
    }

    void ArmFaceRebake() {
        g_rebakeOwed = true;
        g_loadEdgeAt          = std::chrono::steady_clock::now();
        g_copyKnown           = false;
        g_replayOwedAfterLoad = true;
        g_rebakeWindowUntil =
            std::chrono::steady_clock::now() + std::chrono::seconds(20);
    }

    void CancelFaceRebake() {
        g_rebakeOwed        = false;
        g_rebakeWindowUntil = {};
    }

    bool FaceRebakeWindowOpen() {
        return std::chrono::steady_clock::now() < g_rebakeWindowUntil;
    }

    void RunOwedFaceRebake() {
        if (!g_rebakeOwed) {
            return;
        }
        g_rebakeOwed = false;
        RebakeFaceTint();
        spdlog::debug("Makeup: rebaked the face tint after the load from this save's tint list");
    }

    void PrivatiseAliasedFace(RE::Actor* a_actor) {
        static std::chrono::steady_clock::time_point s_next{};
        const auto now = std::chrono::steady_clock::now();
        if (now < s_next) {
            return;
        }
        s_next = now + std::chrono::seconds(1);
        auto* const player = RE::PlayerCharacter::GetSingleton();
        if (!player || (a_actor && a_actor != static_cast<RE::Actor*>(player))) {
            return;
        }
        if (!OS::Settings::GetSingleton().privateFaceTint) {
            return;
        }
        auto* const tex = FaceTintTexture(player);
        if (!tex || !TintTextureIsAlias(tex)) {
            return;
        }
        PrivatiseFaceTint("the face wore the tint render target itself");
    }

    void RebakeFaceTint() {
        Retint();
    }

    std::string ListOrigin(RE::Actor* a_actor) { return OriginPhrase(a_actor); }

    void Restore(RE::Actor* a_actor, const MakeupPlan::Snapshot& a_from,
                 const MakeupPlan::Snapshot& a_to) {
        const auto changed = MakeupPlan::Differences(a_from, a_to);
        Write(a_actor, changed, a_to);
    }

    std::uint64_t Fingerprint(RE::Actor* a_actor) {
        auto* const player = PlayerFor(a_actor);
        const auto  base   = LiveList(player);
        auto* const data   = ListData(base);
        const auto  size   = ListSize(base);
        std::uint64_t hash = 14695981039346656037ull;
        const auto    mix  = [&hash](std::uint64_t a_value) {
            hash ^= a_value;
            hash *= 1099511628211ull;
        };
        mix(size);
        if (data) {
            for (std::uint32_t i = 0; i < size; ++i) {
                mix(reinterpret_cast<std::uint64_t>(data[i]));
            }
        }
        return hash;
    }
}  // namespace OS::MakeupApi
