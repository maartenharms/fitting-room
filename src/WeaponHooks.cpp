#include "WeaponHooks.h"

#include "VersionCheck.h"

#include "NpcLookup.h"
#include "OutfitDye.h"  // QueueRepaint, armed from the part-3D thunk
#include "OutfitSession.h"
#include "StyleCatalog.h"
#include "WeaponSlots.h"

#include <atomic>

namespace OS {
    namespace {
        std::atomic<std::uint64_t> g_playerWeaponParts{ 0 };

        std::atomic<std::uint64_t> g_npcWeaponParts{ 0 };

        std::atomic<std::uint32_t> g_hideNoticed{ 0 };
        static_assert(kWeaponClassCount <= 32, "g_hideNoticed is a 32-bit class bitmask");

        using LoadPart_t = RE::NiAVObject* (*)(RE::TESModel*, std::int32_t, RE::TESObjectREFR*,
                                               RE::BSTSmartPointer<RE::BipedAnim>*,
                                               RE::NiAVObject*);

        LoadPart_t g_origWeaponPlayer = nullptr;  // SE 15506+0x17F / AE 15683+0x2B1
        LoadPart_t g_origWeaponNPC    = nullptr;  // SE 15506+0x1D0 / AE 15683+0x2FA
        LoadPart_t g_origQuiver       = nullptr;  // SE 15511+0x141 / AE 15688+0x199

        RE::TESModel* BaseModelOf(RE::TESBoundObject* a_form) {
            if (auto* weap = a_form ? a_form->As<RE::TESObjectWEAP>() : nullptr) {
                return static_cast<RE::TESModelTextureSwap*>(weap);
            }
            if (auto* ammo = a_form ? a_form->As<RE::TESAmmo>() : nullptr) {
                return static_cast<RE::TESModelTextureSwap*>(ammo);
            }
            return nullptr;
        }

        RE::TESModel* WnamModelOf(RE::TESForm* a_form) {
            auto* const weap = a_form ? a_form->As<RE::TESObjectWEAP>() : nullptr;
            auto* const stat = weap ? weap->firstPersonModelObject : nullptr;
            return stat ? static_cast<RE::TESModelTextureSwap*>(stat) : nullptr;
        }

        RE::TESModel* PickModel(RE::TESBoundObject* a_style, RE::TESModel* a_incomingPart,
                                RE::TESForm* a_realForm) {
            if (auto* const realWnam = WnamModelOf(a_realForm);
                realWnam && a_incomingPart == realWnam) {
                if (auto* const styleWnam = WnamModelOf(a_style)) {
                    return styleWnam;
                }
            }
            return BaseModelOf(a_style);
        }

        void NoteHideInert(WeaponClass a_class) {
            const auto bit = 1u << static_cast<std::uint32_t>(a_class);
            if ((g_hideNoticed.fetch_or(bit, std::memory_order_relaxed) & bit) == 0) {
                spdlog::debug("weapon class {}: hide is not supported in this version and is "
                              "inert; rendering the real weapon.",
                              ClassJsonName(a_class));
            }
        }

        template <LoadPart_t* Orig>
        RE::NiAVObject* LoadPartThunk(RE::TESModel* a_part, std::int32_t a_slot,
                                      RE::TESObjectREFR* a_refr,
                                      RE::BSTSmartPointer<RE::BipedAnim>* a_biped,
                                      RE::NiAVObject* a_root) noexcept {
            RE::TESModel* model = a_part;  // what the loader will be handed

            try {
                auto& session = OutfitSession::GetSingleton();
                const bool anyPlayerStyling = session.AnyWeaponStyling();
                if (anyPlayerStyling || session.NpcRenderCount() != 0) {
                    auto* const player = RE::PlayerCharacter::GetSingleton();
                    if (a_refr && player && a_refr == player) {
                        if (anyPlayerStyling && a_biped && a_biped->get() &&
                            a_slot >= 0 &&
                            IsWeaponOrQuiverBipedSlot(static_cast<std::uint32_t>(a_slot))) {
                            auto* const biped = a_biped->get();
                            auto* const realForm = biped->objects[a_slot].item;
                            if (const auto cls = ClassOfWeaponForm(realForm)) {
                                g_playerWeaponParts.fetch_add(1, std::memory_order_relaxed);

                                const auto hand = HandForBipedSlot(
                                    *cls, static_cast<std::uint32_t>(a_slot));
                                const auto entry =
                                    session.WeaponDisplayFor(*cls, hand);
                                if (entry.kind == SlotEntry::Kind::kHide) {
                                    NoteHideInert(*cls);
                                } else if (entry.kind == SlotEntry::Kind::kStyle && entry.style &&
                                           ClassOfWeaponForm(entry.style) == cls) {
                                    if (auto* const styled = PickModel(entry.style, a_part, realForm)) {
                                        model = styled;
                                    }
                                }
                            }
                        }
                    } else if (a_refr && a_biped && a_biped->get() &&
                               a_slot >= 0 &&
                               IsWeaponOrQuiverBipedSlot(static_cast<std::uint32_t>(a_slot))) {
                        const auto lk = LookupAssignedNpc(session, a_refr);
                        if (lk.entry) {
                            auto* const biped = a_biped->get();
                            // The real form, exactly as the player path reads it.
                            auto* const realForm = biped->objects[a_slot].item;
                            if (const auto cls = ClassOfWeaponForm(realForm)) {
                                g_npcWeaponParts.fetch_add(1, std::memory_order_relaxed);

                                const auto idx = static_cast<std::size_t>(*cls);
                                if (idx < kWeaponClassCount) {
                                    const auto hand = HandForBipedSlot(
                                        *cls, static_cast<std::uint32_t>(a_slot));
                                    const auto handIdx =
                                        static_cast<std::size_t>(hand);
                                    const auto& weapon =
                                        lk.entry->weapons[idx][handIdx];
                                    if (weapon.kind == SlotEntry::Kind::kHide) {
                                        // Inert in v1, same engine facts as the
                                        // player path (NoteHideInert).
                                        NoteHideInert(*cls);
                                    } else if (weapon.kind == SlotEntry::Kind::kStyle && weapon.form &&
                                               ClassOfWeaponForm(weapon.form) == cls) {
                                        if (auto* const styled = BaseModelOf(weapon.form)) {
                                            model = styled;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ---- weapon dye: arm a pass, paint nothing here --------------
                if (a_slot >= 0 &&
                    IsWeaponOrQuiverBipedSlot(static_cast<std::uint32_t>(a_slot))) {
                    auto* const player = RE::PlayerCharacter::GetSingleton();
                    if (player && a_refr == player) {
                        OutfitDye::QueueRepaint(player->GetHandle());
                    } else {
                        // Bound to a named local: `entry` points into the map `snapshot` co-owns, so reading it off a
                        // temporary would dangle at the semicolon (NpcLookup.h)
                        const auto lk = LookupAssignedNpc(session, a_refr);
                        if (lk.entry) {
                            OutfitDye::QueueRepaint(lk.actor->GetHandle());
                        }
                    }
                }
            } catch (...) {
                model = a_part;  // any throw degrades this part to pure vanilla
                try {
                    spdlog::error("WeaponHooks: part thunk threw; degraded to vanilla for this part.");
                } catch (...) {
                }
            }

            return (*Orig)(model, a_slot, a_refr, a_biped, a_root);
        }

        bool InstallSite(std::uintptr_t a_address, const char* a_what, LoadPart_t& a_orig,
                         LoadPart_t a_thunk) {
            const auto op = *reinterpret_cast<std::uint8_t*>(a_address);
            if (op != 0xE8) {
                spdlog::error(
                    "WeaponHooks: expected E8 at the part-3D call site {}, found {:02X}, so that site isn't installed",
                              a_what, op);
                return false;
            }
            a_orig = reinterpret_cast<LoadPart_t>(
                SKSE::GetTrampoline().write_call<5>(a_address, a_thunk));
            return true;
        }
    }

    void WeaponHooks::Install() {
        const auto playerOff = VersionCheck::WeaponPlayerCallOffset();
        const auto npcOff    = VersionCheck::WeaponNpcCallOffset();
        const auto quiverOff = VersionCheck::QuiverCallOffset();
        const REL::Relocation<std::uintptr_t> weaponPlayer{ REL::RelocationID(15506, 15683),
                                                            playerOff };
        const REL::Relocation<std::uintptr_t> weaponNPC{ REL::RelocationID(15506, 15683),
                                                         npcOff };
        const REL::Relocation<std::uintptr_t> quiver{ REL::RelocationID(15511, 15688), quiverOff };

        weaponPlayerOk_ = playerOff != 0 &&
                          InstallSite(weaponPlayer.address(), "weapon/player (located)",
                                      g_origWeaponPlayer, &LoadPartThunk<&g_origWeaponPlayer>);
        weaponNPCOk_    = npcOff != 0 &&
                          InstallSite(weaponNPC.address(), "weapon/NPC (located)",
                                      g_origWeaponNPC, &LoadPartThunk<&g_origWeaponNPC>);
        quiverOk_       = quiverOff != 0 &&
                          InstallSite(quiver.address(), "quiver (located)",
                                      g_origQuiver, &LoadPartThunk<&g_origQuiver>);

        spdlog::info("WeaponHooks: part-3D call-site hooks installed (weapon/player={}, "
                     "weapon/NPC={}, quiver={}); register-free thunks.",
                     weaponPlayerOk_, weaponNPCOk_, quiverOk_);
    }

    bool WeaponHooks::AllInstalled() { return weaponPlayerOk_ && weaponNPCOk_ && quiverOk_; }

    std::uint64_t WeaponHooks::PlayerWeaponPartCount() {
        return g_playerWeaponParts.load(std::memory_order_relaxed);
    }

    std::uint64_t WeaponHooks::NpcWeaponPartCount() {
        return g_npcWeaponParts.load(std::memory_order_relaxed);
    }
}  // namespace OS
