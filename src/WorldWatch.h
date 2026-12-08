#pragma once

#include "RuleModel.h"

#include <map>
#include <string>

namespace OS::WorldWatch {
    void Init();          // register sinks; call once at kDataLoaded
    void OnSaveLoaded();  // reset engine state, then evaluate
    void OnRevert();

    // Gate bookkeeping. Application resumes, and one evaluate-and-apply pass
    // runs, when the last gate clears.
    void SetMenuOpen(bool a_anyMenuOpen);
    void SetEditorOpen(bool a_open);

    // The editor is open but showing the Rules view, which previews no edit buffer of its own - so the editor gate does
    // not apply and rules may land live while they are being authored
    void SetRulesViewOpen(bool a_open);

    void NotifyManualPick(std::string_view a_outfitName);
    void Resume();  // the Rules tab's Resume button

    // Whether the live pin is going to clear on its own when the editor closes, which decides whether the Rules tab
    // needs to offer a Resume button at all
    [[nodiscard]] bool PinResolvesOnEditorExit();

    void NotifyOutfitRenamed(std::string_view a_from, std::string_view a_to);

    // An outfit named a_name was deleted (the editor's delete-confirm action, player target only)
    void NotifyOutfitDeleted(std::string_view a_name);

    // The engine on/off toggle in the Rules tab
    void SetEngineEnabled(bool a_enabled);

    void RequestEvaluation();

    void RequestEvaluationForUserEdit();

    // The most recent evaluation - every trigger, every heartbeat, never gated
    struct Published {
        Rules::Decision      decision;
        Rules::WorldSnapshot snapshot;

        std::map<std::string, std::string> advancedInvalid;
    };

    // Returns copies taken under the internal lock
    [[nodiscard]] Published GetPublished();
}  // namespace OS::WorldWatch
