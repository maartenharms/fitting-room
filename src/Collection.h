#pragma once

#include "Outfit.h"

#include <mutex>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace OS {
    // The player's appearance collection: every style form (ARMO, and since the weapon dimension landed WEAP/AMMO) that
    // has ever passed through their inventory (WoW-transmog style "you must own the look")
    class Collection : public RE::BSTEventSink<RE::TESContainerChangedEvent> {
    public:
        static Collection& GetSingleton();

        void Register();                 // event sink; call at kDataLoaded
        void SeedFromPlayerInventory();  // kPostLoadGame / kNewGame

        // Learn a look. Silently ignores forms that are not style forms.
        void               Add(RE::TESBoundObject* a_form);
        [[nodiscard]] bool Knows(RE::FormID a_id) const;
        [[nodiscard]] std::size_t Size() const;

        // ---- what the player has actually looked at (record 'KACK') --------
        [[nodiscard]] bool IsNew(RE::FormID a_id) const;
        void               Acknowledge(RE::FormID a_id);

        // The baseline, and without it this feature lights up every row in the browser on its first load
        void TakeAckBaselineIfOwed();

        // Co-save (record 'KNWN'): length-prefixed {modName, localFormID}
        // pairs - load-order independent, same doctrine as StyleRefKey.
        [[nodiscard]] std::vector<std::byte> Encode() const;
        bool Decode(std::span<const std::byte> a_bytes, std::uint32_t a_version);

        [[nodiscard]] std::vector<std::byte> EncodeAcked() const;
        bool DecodeAcked(std::span<const std::byte> a_bytes, std::uint32_t a_version);

        // ---- the account-wide half (SharedCollection) ----------------------
        [[nodiscard]] std::set<std::string> SharedIds() const;

        // Take looks another character found
        std::size_t MergeSharedIds(const std::set<std::string>& a_ids);

        void Revert();

        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESContainerChangedEvent* a_event,
            RE::BSTEventSource<RE::TESContainerChangedEvent>*) override;

    private:
        Collection() = default;

        mutable std::mutex                            lock_;
        std::unordered_map<RE::FormID, StyleRefKey>   known_;  // live id -> stable key
        // Live IDS at runtime, stable keys on disk, which is known_'s own split
        std::unordered_set<RE::FormID>                acked_;
        // Owed until a record says otherwise
        bool                                          ackBaselineOwed_{ true };
    };
}  // namespace OS
