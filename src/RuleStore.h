#pragma once

#include "RuleModel.h"

#include <functional>
#include <string>
#include <vector>

namespace OS::RuleStore {
    struct EngineState {
        bool        engineEnabled{ true };
        bool        pinned{ false };
        std::string pinnedName;
        std::string lastAppliedRuleId;

        friend bool operator==(const EngineState&, const EngineState&) = default;
    };

    // A consistent copy of the save's engine state. Safe from any thread.
    [[nodiscard]] EngineState GetEngineState();

    // Overwrite the save's engine state (the load path, once a 'RULE' record decodes cleanly)
    void SetEngineState(EngineState a_state);

    [[nodiscard]] std::vector<std::string> DisabledPackRuleIds();

    void RenameOutfitEverywhere(const std::string& a_from, const std::string& a_to);

    // Locked access to the save's own rules, for the editor's mutations
    void WithRules(const std::function<void(Rules::RuleSet&)>& a_fn);

    // A consistent copy of the save's own rules for a reader that needs to hold rule state across a frame or across
    // threads without holding the lock (mirrors OutfitSession::SnapshotLibrary)
    [[nodiscard]] Rules::RuleSet Snapshot();

    // The evaluation list: the save's rules, then author packs in sorted filename order
    [[nodiscard]] Rules::RuleSet Merged();

    // Read-only packs from Data/FUCKs/Fitting Room/Rules/*.json
    void ScanPacks();

    void SetPackRuleEnabled(const std::string& a_id, bool a_enabled);

    // Debounced mirror of the current save's rules to rules.json
    void QueueMirrorSave(bool a_pairRules = true);

    // The rules.json seed, for a new game and for the "Load shared rules" button
    bool LoadSeed(Rules::RuleSet& a_out);

    void OnSaveLoaded(Rules::RuleSet a_fromCoSave);
    void OnNewGame();
    void OnRevert();
}  // namespace OS::RuleStore
