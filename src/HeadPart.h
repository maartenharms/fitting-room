#pragma once

#include "HeadPartPlan.h"      // Reject, the offer rule the apply path now shares
#include "HeadPartSlotPlan.h"  // Slot, the discovered-type rules (pure)
#include "PreviewGrid.h"       // TextureSwapEntry (pure)

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Swapping a head part on the player: hair, eyes or brows
namespace RE {
    class Actor;
    class BGSHeadPart;
}

namespace OS::HeadPart {
    enum class Kind : std::uint8_t {
        kHair,
        kEyes,
        kBrows,
        kFacialHair,
    };

    using Slot = std::uint32_t;

    [[nodiscard]] Slot SlotOf(Kind a_kind);

    [[nodiscard]] const std::vector<HeadPartSlotPlan::Slot>& DiscoveredSlots();

    struct Entry {
        RE::BGSHeadPart* part{ nullptr };
        std::string      name;    // full name when the record has one, else editor ID
        std::string      source;  // defining plugin filename, empty when it has none

        // The card scene: the part's own model plus each extra part's (a hair ships its hairline as an extra part, and
        // a card without it shows a bald rim)
        std::vector<std::string> modelPaths;

        std::vector<std::vector<PreviewGrid::TextureSwapEntry>> swaps;
    };

    // Everything the offered list depends on: the actor, plus the race and sex of its base, which is exactly what
    // AvailableFor filters on
    struct OfferKey {
        std::uint32_t actor{ 0 };
        std::uint32_t race{ 0 };
        std::int32_t  sex{ -1 };

        friend bool operator==(const OfferKey&, const OfferKey&) = default;

        // False for an actor with no base, so a caller cannot mistake "could
        // not read the character" for a real, cacheable answer.
        [[nodiscard]] bool Valid() const { return actor != 0 && sex >= 0; }
    };

    [[nodiscard]] OfferKey OfferKeyFor(RE::Actor* a_actor);

    [[nodiscard]] std::optional<HeadPartPlan::Reject> WhyNotFor(RE::Actor* a_actor,
                                                                Kind a_kind,
                                                                RE::BGSHeadPart* a_part);

    // False when the character cannot be read. This decides whether a part is
    // written to an actor's record, so uncertainty must not authorise it.
    [[nodiscard]] bool IsValidFor(RE::Actor* a_actor, Kind a_kind,
                                  RE::BGSHeadPart* a_part);

    [[nodiscard]] std::optional<HeadPartPlan::Reject> WhyNotForSlot(
        RE::Actor* a_actor, Slot a_slot, RE::BGSHeadPart* a_part);
    [[nodiscard]] bool IsValidForSlot(RE::Actor* a_actor, Slot a_slot,
                                      RE::BGSHeadPart* a_part);

    // Every part of this kind the engine would offer this actor, filtered the way character creation filters
    [[nodiscard]] std::vector<Entry> AvailableFor(RE::Actor* a_actor, Kind a_kind);

    // The actor's current part of this kind, honouring overlays the way the engine's own GetCurrentHeadPartByType does
    [[nodiscard]] RE::BGSHeadPart* CurrentFor(RE::Actor* a_actor, Kind a_kind);

    bool Apply(RE::Actor* a_actor, Kind a_kind, RE::BGSHeadPart* a_part);

    // Put back whatever they had before Fitting Room first touched this kind,
    // and forget the capture. A no-op when nothing was ever applied.
    bool Restore(RE::Actor* a_actor, Kind a_kind);

    // What Restore would put back, for the editor to label a reset control.
    // nullopt when this actor's part of this kind has not been touched.
    [[nodiscard]] std::optional<Entry> CapturedFor(RE::Actor* a_actor, Kind a_kind);

    // Whether Restore would do anything, without building the Entry to find out
    [[nodiscard]] bool HasCapture(RE::Actor* a_actor, Kind a_kind);

    // How many times Fitting Room has written this actor's part of this kind: every Apply that reached ChangeHeadPart
    // plus every Restore that put one back
    [[nodiscard]] std::uint32_t WriteCountFor(RE::Actor* a_actor, Kind a_kind);

    void ReseedCapture(RE::Actor* a_actor, Kind a_kind);

    // Whether this actor can be edited at all, and it is the player test
    [[nodiscard]] bool CanEdit(RE::Actor* a_actor);

    // Drop every capture, for every kind, for a save revert
    void Clear();

    struct Capture {
        Slot          slot{ 0 };
        std::string   modName;
        std::uint32_t localFormID{ 0 };
    };

    // The PLAYER's captures, for the co-save
    [[nodiscard]] std::vector<Capture> SnapshotCaptures();

    void AdoptCaptures(const std::vector<Capture>& a_rows);

    // For log lines and UI labels.
    [[nodiscard]] const char* KindName(Kind a_kind);

    [[nodiscard]] std::vector<Entry> AvailableForSlot(RE::Actor* a_actor, Slot a_slot);
    [[nodiscard]] RE::BGSHeadPart*   CurrentForSlot(RE::Actor* a_actor, Slot a_slot);
    // The slot's "none": the part the authoring mod ships to take the thing off (No Horns, EDNoHorn, CDE00)
    [[nodiscard]] RE::BGSHeadPart*   PlaceholderForSlot(RE::Actor* a_actor, Slot a_slot);
    bool                             ApplySlot(RE::Actor* a_actor, Slot a_slot,
                                               RE::BGSHeadPart* a_part);
    // Put back what they had before Fitting Room first touched this slot
    bool                             RestoreSlot(RE::Actor* a_actor, Slot a_slot);
    [[nodiscard]] bool               HasCaptureSlot(RE::Actor* a_actor, Slot a_slot);
    [[nodiscard]] std::uint32_t      WriteCountForSlot(RE::Actor* a_actor, Slot a_slot);
    void                             ReseedCaptureSlot(RE::Actor* a_actor, Slot a_slot);

    // The label for a slot, for logs and rows
    [[nodiscard]] std::string SlotName(Slot a_slot);

    struct SwitchSwapReport {
        int  swapped{ 0 };    // type changed hands: old out, new built+painted+skinned
        int  kept{ 0 };       // same part both sides: left for the caller's rebake
        int  removed{ 0 };    // old type the new list lacks: detached, nothing built
        bool available{ false };  // engine swap id resolved, face node present, player
    };
    [[nodiscard]] SwitchSwapReport SwapSwitchedParts(
        RE::Actor* a_actor, const std::vector<RE::BGSHeadPart*>& a_preSwitchParts);
}  // namespace OS::HeadPart
