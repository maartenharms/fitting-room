#pragma once

#include "PreviewGrid.h"

#include <string>
#include <vector>

namespace RE {
    class TESObjectARMO;
    class TESRace;
}

namespace OS::Mannequin {
    // Resolve the parts for one fit target
    void Refresh(RE::TESObjectARMO* a_skin, RE::TESRace* a_race, int a_sexIdx);

    void Clear();

    // Prepend the parts this scene has earned, set mannequinPathCount, and keep the parallel vectors aligned
    void Compose(PreviewGrid::SceneIdentity& a_id);

    [[nodiscard]] std::size_t PartCount();

    // The head, hands and feet without the torso, for a body card
    [[nodiscard]] std::vector<std::string> SubjectExtras();

    [[nodiscard]] std::string BodyPath();
}  // namespace OS::Mannequin
