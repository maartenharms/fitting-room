#include "OverlayBaseline.h"

#include "Overlay1P.h"
#include "OverlayApi.h"

#include <atomic>
#include <mutex>

namespace OS::OverlayBaseline {
    namespace {
        std::mutex                  g_mutex;
        ProfileCodec::OverlaysBlock g_block;
        bool                        g_any{ false };

        [[nodiscard]] bool IsPlayer(RE::Actor* a_actor) {
            auto* const player = RE::PlayerCharacter::GetSingleton();
            return a_actor && player && a_actor == player;
        }
    }  // namespace

    void Note(RE::Actor* a_actor, const std::string& a_node,
              const OverlayPlan::LayerState& a_state) {
        if (!IsPlayer(a_actor) || a_node.empty()) {
            return;
        }
        const OverlayPlan::Layer* found = nullptr;
        for (const auto& layer : OverlayApi::Layers()) {
            if (layer.node == a_node) {
                found = &layer;
                break;
            }
        }
        if (!found) {
            return;  // a node this install does not have: nothing to record
        }
        const std::lock_guard lock{ g_mutex };
        auto&                 entries = g_block.byLocation[OverlayPlan::Slot(found->location)];
        for (auto& entry : entries) {
            if (entry.index == found->index) {
                entry.state = a_state;  // last write wins, as on the layer itself
                g_any       = true;
                return;
            }
        }
        ProfileCodec::OverlayEntry entry{};
        entry.index = found->index;
        entry.state = a_state;
        entries.push_back(entry);
        g_any = true;
    }

    void Forget(RE::Actor* a_actor, const std::string& a_node) {
        if (!IsPlayer(a_actor) || a_node.empty()) {
            return;
        }
        const OverlayPlan::Layer* found = nullptr;
        for (const auto& layer : OverlayApi::Layers()) {
            if (layer.node == a_node) {
                found = &layer;
                break;
            }
        }
        if (!found) {
            return;  // a node this install does not have: nothing recorded
        }
        const std::lock_guard lock{ g_mutex };
        if (ForgetIn(g_block, found->location, found->index)) {
            g_any = AnyIn(g_block);
        }
    }

    ProfileCodec::OverlaysBlock Snapshot() {
        const std::lock_guard lock{ g_mutex };
        return g_block;
    }

    bool HasAny() {
        const std::lock_guard lock{ g_mutex };
        return g_any;
    }

    void Restore(const ProfileCodec::OverlaysBlock& a_block) {
        const std::lock_guard lock{ g_mutex };
        g_block = a_block;
        g_any   = AnyIn(g_block);
    }

    void Clear() {
        const std::lock_guard lock{ g_mutex };
        g_block = ProfileCodec::OverlaysBlock{};
        g_any   = false;
    }

    namespace {
        std::atomic<int> g_convergeShots{ 0 };
    }  // namespace

    void NoteLoadBoundary() {
        g_convergeShots.store(2, std::memory_order_release);
    }

    void SyncFromStore(RE::Actor* a_actor) {
        if (!IsPlayer(a_actor) || !OverlayApi::Available()) {
            return;
        }
        ProfileCodec::OverlaysBlock block;
        std::size_t                 withArt = 0;
        for (const auto& layer : OverlayApi::Layers()) {
            const auto state = OverlayApi::Read(a_actor, layer.node);
            if (!OccupiedLoose(state)) {
                continue;  // bare stays absent; an absent entry is not a claim
            }
            ProfileCodec::OverlayEntry entry{};
            entry.index = layer.index;
            entry.state = state;
            block.byLocation[OverlayPlan::Slot(layer.location)].push_back(entry);
            ++withArt;
        }
        Restore(block);
        spdlog::info(
            "OverlayBaseline: the record re-synced from skee's store ({} layer(s) with art)",
            withArt);
    }

    std::size_t ReassertRecord(RE::Actor* a_actor) {
        if (!IsPlayer(a_actor) || !OverlayApi::Available()) {
            return 0;
        }
        if (!HasAny()) {
            return 0;  // nothing recorded for this character; silence is correct
        }
        const auto& layers = OverlayApi::Layers();
        std::vector<std::pair<OverlayPlan::Layer, OverlayPlan::LayerState>> live;
        live.reserve(layers.size());
        for (const auto& layer : layers) {
            live.emplace_back(layer, OverlayApi::Read(a_actor, layer.node));
        }
        std::size_t bared = 0;
        for (const auto& [layer, state] : live) {
            if (HoldsBareOverride(state)) {
                OverlayApi::Clear(a_actor, layer.node);
                ++bared;
            }
        }
        if (bared > 0) {
            spdlog::info(
                "OverlayBaseline: {} empty layer(s) stored the default texture, which draws as a flat colour, so they "
                "were repainted",
                         bared);
        }
        const auto block = Snapshot();
        std::vector<std::pair<OverlayPlan::Layer, const char*>> disagreements;
        const auto verdict = JudgeStore(block, live, &disagreements);
        for (const auto& [layer, why] : disagreements) {
            spdlog::debug("OverlayBaseline: '{}' disagrees with the record: {}.",
                          layer.node, why);
        }
        bool convergeOwed = false;
        for (int shots = g_convergeShots.load(std::memory_order_acquire);
             shots > 0;) {
            if (g_convergeShots.compare_exchange_weak(shots, shots - 1,
                                                      std::memory_order_acq_rel)) {
                convergeOwed = true;
                break;
            }
        }
        if (verdict == StoreVerdict::kAgrees && !convergeOwed) {
            spdlog::debug("OverlayBaseline: skee's store agrees with the record; "
                          "nothing to do.");
            return 0;
        }
        if (verdict == StoreVerdict::kVacuum && !OverlayApi::HasOverlays(a_actor)) {
            OverlayApi::Install(a_actor);
        }
        std::size_t written = 0;
        std::size_t skipped = 0;
        for (const auto& info : OverlayPlan::kLocations) {
            for (const auto& entry : block.byLocation[OverlayPlan::Slot(info.location)]) {
                if (!OccupiedLoose(entry.state)) {
                    continue;
                }
                const OverlayPlan::Layer* slot = nullptr;
                for (const auto& layer : layers) {
                    if (layer.location == info.location && layer.index == entry.index) {
                        slot = &layer;
                        break;
                    }
                }
                if (!slot) {
                    ++skipped;
                    continue;
                }
                OverlayApi::Write(a_actor, slot->node, entry.state);
                ++written;
            }
        }
        std::size_t cleared = 0;
        if (verdict == StoreVerdict::kDiverged) {
            for (const auto& [layer, state] : live) {
                if (!OccupiedLoose(state)) {
                    continue;
                }
                const auto* const rec = FindIn(block, layer.location, layer.index);
                if (rec && OccupiedLoose(*rec)) {
                    continue;  // claimed with art: the write above already set it
                }
                OverlayApi::Clear(a_actor, layer.node);
                ++cleared;
            }
        }
        Overlay1P::PaintPlayer(a_actor);
        OverlayApi::ArmNodePropertyPush(a_actor);
        if (verdict == StoreVerdict::kVacuum) {
            spdlog::info(
                "OverlayBaseline: skee held no art after this load, so {} "
                "recorded layer(s) went back on ({} skipped for missing slots).",
                written, skipped);
        } else if (verdict == StoreVerdict::kAgrees) {
            spdlog::debug(
                "OverlayBaseline: the store matches the record, pushed once anyway ({} layer(s), {} skipped)",
                written, skipped);
        } else {
            spdlog::info(
                "OverlayBaseline: skee restored a different set than this save's record, so the record went back on: "
                "{} written, {} stale layer(s) cleared, {} skipped for missing slots",
                written, cleared, skipped);
        }
        return written;
    }
}  // namespace OS::OverlayBaseline
