#pragma once

#include "MakeupPlan.h"
#include "ProfileCodec.h"  // MakeupEntry, the shape a look already stores

#include <optional>
#include <vector>

namespace RE {
    class Actor;
}

// The player's tint list, held by Fitting Room so that skee's cosave is not the only copy of it
namespace OS::MakeupBaseline {
    // Re-capture the record from the live list, wholesale
    void SyncFromList(RE::Actor* a_actor);

    // Everything recorded, in the block shape a look already uses, so the
    // co-save reuses ProfileCodec's JSON (the OVLB record's own reasoning).
    [[nodiscard]] std::vector<ProfileCodec::MakeupEntry> Snapshot();

    [[nodiscard]] bool HasAny();

    // Whether the record makes a claim at all, entries or not
    [[nodiscard]] bool Recorded();

    void Adopt(const std::vector<ProfileCodec::MakeupEntry>& a_look);

    // Whether the record claims no makeup: nothing, or the skin tone alone
    [[nodiscard]] bool BareOfMakeup();

    // Who the record was captured on, stamped by every successful sync and carried in the co-save as the wrapper
    // profile's character block
    [[nodiscard]] std::optional<ProfileCodec::CharacterBlock> Who();

    // Replace the record wholesale, from the save
    void Restore(const std::vector<ProfileCodec::MakeupEntry>&        a_entries,
                 const std::optional<ProfileCodec::CharacterBlock>&   a_who);

    // A load boundary: this record belongs to the outgoing character, and after
    // this there is no claim until the incoming save restores one.
    void Clear();

    void NoteLoadBoundary();

    // Put the recorded list back when the live one disagrees with it, and say which it was
    std::size_t ReassertRecord(RE::Actor* a_actor);
}  // namespace OS::MakeupBaseline
