#pragma once

#include "ProfileCodec.h"  // OverlaysBlock, the shape a look already stores

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace RE {
    class Actor;
}

// The player's overlay art, held by Fitting Room so that skee's store is not the only copy of it
namespace OS::OverlayBaseline {
    // Record one layer the way it was just written
    void Note(RE::Actor* a_actor, const std::string& a_node,
              const OverlayPlan::LayerState& a_state);

    void Forget(RE::Actor* a_actor, const std::string& a_node);

    // The record's own bookkeeping, pure so a test can hold it. Drops the entry
    // at a location and index, and says whether one was there.
    [[nodiscard]] inline bool ForgetIn(ProfileCodec::OverlaysBlock& a_block,
                                       OverlayPlan::Location        a_location,
                                       std::uint32_t                a_index) {
        auto& entries = a_block.byLocation[OverlayPlan::Slot(a_location)];
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            if (it->index == a_index) {
                entries.erase(it);
                return true;
            }
        }
        return false;
    }

    // Whether a record holds anything at all
    [[nodiscard]] inline bool AnyIn(const ProfileCodec::OverlaysBlock& a_block) {
        for (const auto& entries : a_block.byLocation) {
            if (!entries.empty()) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] ProfileCodec::OverlaysBlock Snapshot();

    // Whether anything at all has been recorded
    [[nodiscard]] bool HasAny();

    // Replace the record wholesale, from the save.
    void Restore(const ProfileCodec::OverlaysBlock& a_block);

    // A load boundary: this record belongs to the outgoing character
    void Clear();

    // ---- the load-boundary judgement, pure so a test can hold it ------------

    // The record's entry at a location and index, or null
    [[nodiscard]] inline const OverlayPlan::LayerState* FindIn(
        const ProfileCodec::OverlaysBlock& a_block, OverlayPlan::Location a_location,
        std::uint32_t a_index) {
        const auto& entries = a_block.byLocation[OverlayPlan::Slot(a_location)];
        for (const auto& entry : entries) {
            if (entry.index == a_index) {
                return &entry.state;
            }
        }
        return nullptr;
    }

    [[nodiscard]] inline bool SameOverlayArt(std::string_view a_lhs,
                                             std::string_view a_rhs) {
        const auto strip = [](std::string_view a_path) {
            constexpr std::string_view kPrefix{ "textures" };
            if (a_path.size() > kPrefix.size() &&
                (a_path[kPrefix.size()] == '\\' || a_path[kPrefix.size()] == '/')) {
                bool match = true;
                for (std::size_t i = 0; i < kPrefix.size(); ++i) {
                    char c = a_path[i];
                    if (c >= 'A' && c <= 'Z') {
                        c = static_cast<char>(c - 'A' + 'a');
                    }
                    if (c != kPrefix[i]) {
                        match = false;
                        break;
                    }
                }
                if (match) {
                    return a_path.substr(kPrefix.size() + 1);
                }
            }
            return a_path;
        };
        const auto lhs = strip(a_lhs);
        const auto rhs = strip(a_rhs);
        if (lhs.size() != rhs.size()) {
            return false;
        }
        for (std::size_t i = 0; i < lhs.size(); ++i) {
            char x = lhs[i];
            char y = rhs[i];
            if (x == '/') x = '\\';
            if (y == '/') y = '\\';
            if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
            if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
            if (x != y) {
                return false;
            }
        }
        return true;
    }

    // Occupied, with the default spelled any way
    [[nodiscard]] inline bool OccupiedLoose(const OverlayPlan::LayerState& a_state) {
        return OverlayPlan::Occupied(a_state) &&
               !SameOverlayArt(a_state.texture, OverlayPlan::kDefaultTexture);
    }

    // A stored default is a flat skin waiting for a rebuild
    [[nodiscard]] inline bool HoldsBareOverride(const OverlayPlan::LayerState& a_state) {
        return a_state.hasTexture && !OccupiedLoose(a_state);
    }

    enum class StoreVerdict : std::uint8_t {
        kVacuum,
        kAgrees,   // every layer's art matches the record: nothing to do
        kDiverged  // skee holds a different set than the record: the record wins
    };

    // One worn layer against the record's claim of it
    [[nodiscard]] inline const char* LayerDisagreement(
        const OverlayPlan::LayerState& a_rec, const OverlayPlan::LayerState& a_live) {
        const auto nearEq = [](float a_lhs, float a_rhs) {
            const float d = a_lhs - a_rhs;
            return (d < 0.0f ? -d : d) < 0.01f;
        };
        if (!SameOverlayArt(a_rec.texture, a_live.texture)) {
            return "art";
        }
        if (a_rec.hasTint != a_live.hasTint ||
            (a_rec.hasTint && !(a_rec.tint == a_live.tint))) {
            return "tint";
        }
        if (a_rec.hasAlpha != a_live.hasAlpha ||
            (a_rec.hasAlpha && !nearEq(a_rec.alpha, a_live.alpha))) {
            return "alpha";
        }
        if (!(a_rec.glow == a_live.glow) ||
            !nearEq(a_rec.glowStrength, a_live.glowStrength)) {
            return "glow";
        }
        return nullptr;
    }

    // Judge skee's store against the record. a_live is every installed layer beside what skee holds for it, read once
    // by the caller
    [[nodiscard]] inline StoreVerdict JudgeStore(
        const ProfileCodec::OverlaysBlock& a_block,
        const std::vector<std::pair<OverlayPlan::Layer, OverlayPlan::LayerState>>&
            a_live,
        std::vector<std::pair<OverlayPlan::Layer, const char*>>* a_disagreements =
            nullptr) {
        bool anyLiveArt = false;
        bool diverged   = false;
        const auto flag = [&](const OverlayPlan::Layer& a_layer, const char* a_why) {
            diverged = true;
            if (a_disagreements) {
                a_disagreements->emplace_back(a_layer, a_why);
            }
        };
        for (const auto& [layer, state] : a_live) {
            const bool liveOcc = OccupiedLoose(state);
            anyLiveArt         = anyLiveArt || liveOcc;
            const auto* const rec    = FindIn(a_block, layer.location, layer.index);
            const bool        recOcc = rec && OccupiedLoose(*rec);
            if (recOcc != liveOcc) {
                flag(layer, recOcc ? "worn in the record, bare on skee"
                                   : "bare in the record, worn on skee");
            } else if (recOcc) {
                if (const char* why = LayerDisagreement(*rec, state)) {
                    flag(layer, why);
                }
            }
        }
        if (!anyLiveArt) {
            return StoreVerdict::kVacuum;
        }
        return diverged ? StoreVerdict::kDiverged : StoreVerdict::kAgrees;
    }

    // Re-sync the record from skee's store, wholesale
    void SyncFromStore(RE::Actor* a_actor);

    void NoteLoadBoundary();

    // Put the recorded art back on the player when the store disagrees with it or holds nothing, and say which it was;
    // on the first check after a load boundary the record is pushed even on agreement
    std::size_t ReassertRecord(RE::Actor* a_actor);
}  // namespace OS::OverlayBaseline
