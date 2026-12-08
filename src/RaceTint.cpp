#include "RaceTint.h"

#include <algorithm>
#include <utility>

namespace OS::RaceTint {
    namespace {
        // One race's slots for a sex, in its own order
        std::vector<Slot> SlotsOf(RE::TESRace* a_race, RE::SEXES::SEX a_sex) {
            std::vector<Slot> out;
            auto* const face = a_race ? a_race->faceRelatedData[a_sex] : nullptr;
            if (!face || !face->tintMasks) {
                return out;
            }
            out.reserve(face->tintMasks->size());
            for (auto* const asset : *face->tintMasks) {
                Slot slot;
                if (!asset) {
                    out.push_back(std::move(slot));
                    continue;
                }
                slot.known = true;
                slot.type  = static_cast<std::uint32_t>(asset->texture.skinTone.underlying());
                if (const char* const name = asset->texture.file.textureName.c_str()) {
                    slot.texture = name;
                }
                slot.textureObject = &asset->texture.file;
                if (auto* const preset = asset->texture.presetDefault) {
                    slot.hasTint = true;
                    slot.tint    = OverlayPlan::Rgb{ preset->color.red, preset->color.green,
                                                     preset->color.blue };
                }
                out.push_back(std::move(slot));
            }
            return out;
        }

        // The sex picks the half, and a race carries both
        RE::SEXES::SEX SexOf(RE::TESNPC* a_base) {
            return a_base->GetSex() == RE::SEXES::kFemale ? RE::SEXES::kFemale : RE::SEXES::kMale;
        }
    }

    std::vector<Slot> Slots(RE::Actor* a_actor) {
        auto* const base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            return {};
        }
        return SlotsOf(base->GetRace(), SexOf(base));
    }

    std::vector<OtherSlot> OtherRaces(RE::Actor* a_actor) {
        std::vector<OtherSlot> out;
        auto* const            base = a_actor ? a_actor->GetActorBase() : nullptr;
        auto* const            data = RE::TESDataHandler::GetSingleton();
        if (!base || !data) {
            return out;
        }
        auto* const own = base->GetRace();
        const auto  sex = SexOf(base);
        for (auto* const race : data->GetFormArray<RE::TESRace>()) {
            if (!race || race == own || !race->GetPlayable()) {
                continue;
            }
            const char* const full = race->GetFullName();
            const std::string name = full && *full ? full : (race->GetFormEditorID() ? race->GetFormEditorID() : "");
            for (auto& slot : SlotsOf(race, sex)) {
                if (slot.known && !slot.texture.empty()) {
                    out.push_back({ name, std::move(slot) });
                }
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const OtherSlot& a_lhs, const OtherSlot& a_rhs) { return a_lhs.race < a_rhs.race; });
        return out;
    }
}  // namespace OS::RaceTint
