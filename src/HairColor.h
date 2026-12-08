#pragma once

#include "PCH.h"

#include "Outfit.h"

#include <cstdint>
#include <string>

namespace OS::HairColor {
    // A captured pre-Fitting-Room hair colour, as a plugin plus local form ID pair (the shape StyleRefKey already uses)
    // so the reference survives load-order changes
    struct CapturedColor {
        bool          captured{ false };
        std::string   modName;
        std::uint32_t localFormID{ 0 };
    };

    // Gather FormType::ColorForm once per session. The load order cannot change
    // mid-session, so this never needs invalidating.
    void WarmPalette();

    // Resolve an RGB tint to the nearest colour form in the load order, or null
    // when the palette is empty.
    [[nodiscard]] RE::BGSColorForm* Snap(const HairTint& a_tint);

    // The form's display name, for the editor's snapped swatch. Empty when null.
    [[nodiscard]] std::string NameOf(RE::BGSColorForm* a_form);

    // Apply a_outfit's tint to a_actor, or restore the captured original when the tint is disabled
    void Apply(RE::Actor* a_actor, const Outfit& a_outfit);

    // Apply one tint directly, or restore the captured original when it is cleared
    void ApplyTint(RE::Actor* a_actor, const HairTint& a_tint);

    // The whole ladder, and every caller should use this rather than Apply
    void Push(RE::Actor* a_actor, const Outfit* a_outfit);

    // Put the captured original back and forget it. Safe when nothing was
    // captured.
    void Restore(RE::Actor* a_actor);

    bool RestoreIfStillOurs(RE::Actor* a_actor);

    // Paint the actor's current hair colour onto its live geometry, and return how many hair-tint materials were
    // written
    std::size_t Repaint(RE::Actor* a_actor);

    [[nodiscard]] std::optional<HairTint> CurrentColorOf(RE::Actor* a_actor);

    [[nodiscard]] std::optional<std::uint32_t> CurrentColourFormId(RE::Actor* a_actor);

    // How many times Fitting Room has written this actor's hair colour, apply and restore alike
    [[nodiscard]] std::uint32_t WriteCountFor(RE::Actor* a_actor);

    void ReseedCaptured(RE::Actor* a_actor);

    // Accessors for persistence. The captured original is character state, not
    // outfit state, so it is stored outside the outfit record.
    [[nodiscard]] CapturedColor CapturedFor(RE::Actor* a_actor);
    void                        SeedCaptured(RE::Actor* a_actor, const CapturedColor& a_captured);

    // Discard every captured baseline
    void Clear();
}  // namespace OS::HairColor
