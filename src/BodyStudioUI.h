#pragma once

#include "BodyStudioProof.h"

#include <string>
#include <string_view>
#include <vector>

namespace RE {
    class Actor;
}

// The page is called "Bodies" on screen and "BodyStudio" in the code, and the split is deliberate
namespace OS::BodyStudioUI {
    void OnOpen(const std::vector<std::string>& a_installedPresetNames);
    void OnPresetListChanged(const std::vector<std::string>& a_installedPresetNames);
    void OnClose(RE::Actor* a_actor);

    // Is the preset draft different from what is on disk?
    [[nodiscard]] bool HasUnsavedChanges();

    void Draw(RE::Actor* a_actor, bool a_actorFemale,
              BodyStudioProof::ORefitPolicy a_policy,
              std::string_view a_currentInstalledPreset,
              std::string_view a_currentCustomPresetId);
}  // namespace OS::BodyStudioUI
