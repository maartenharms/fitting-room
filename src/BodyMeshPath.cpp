#include "PCH.h"

#include "BodyMeshPath.h"

namespace OS {
    std::string BuiltBodyMeshKey(RE::Actor* a_actor) {
        if (!a_actor) {
            return {};
        }
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;

        auto* skin = a_actor->GetSkin();
        if (!skin) {
            return {};
        }
        auto* race = a_actor->GetRace();
        auto* addon = skin->GetArmorAddonByMask(race, Slot::kBody);
        if (!addon) {
            return {};
        }

        const auto* npc = a_actor->GetActorBase();
        const auto  sex = (npc && npc->IsFemale()) ? RE::SEXES::kFemale
                                                   : RE::SEXES::kMale;
        const char* model = addon->bipedModels[sex].GetModel();
        if (!model || !*model) {
            return {};
        }
        return BodyMeshKey(model);
    }
}  // namespace OS
