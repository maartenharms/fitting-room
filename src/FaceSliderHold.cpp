#include "FaceSliderHold.h"

#include "PCH.h"

namespace OS::FaceSliderHold {
    namespace {
        bool            g_held{ false };
        OS::FaceSliders g_sliders{};
        bool            g_wrote{ false };

        using FaceData = RE::TESNPC::FaceData;

        [[nodiscard]] OS::FaceSliders Read(const FaceData& a_fd) {
            OS::FaceSliders out{};
            for (std::size_t i = 0; i < OS::kFaceSliderCount; ++i) {
                out.morphs[i] = a_fd.morphs[i];
            }
            for (std::size_t i = 0; i < OS::kFacePresetCount; ++i) {
                out.parts[i] = a_fd.parts[i];
            }
            return out;
        }

        void Write(FaceData& a_fd, const OS::FaceSliders& a_in) {
            for (std::size_t i = 0; i < OS::kFaceSliderCount; ++i) {
                a_fd.morphs[i] = a_in.morphs[i];
            }
            for (std::size_t i = 0; i < OS::kFacePresetCount; ++i) {
                a_fd.parts[i] = a_in.parts[i];
            }
        }
    }  // namespace

    static_assert(OS::kFaceSliderCount == FaceData::Morphs::kTotal);
    static_assert(OS::kFacePresetCount == FaceData::Parts::kTotal);

    bool Capture(RE::Actor* a_actor, OS::FaceSliders& a_out) {
        auto* const base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base || !base->faceData) {
            return false;
        }
        const auto now = Read(*base->faceData);
        if (!OS::FaceSlidersAnySet(now)) {
            return false;
        }
        a_out = now;
        return true;
    }

    void Hold(const OS::FaceSliders& a_sliders) {
        g_held    = true;
        g_sliders = a_sliders;
    }

    void Clear() {
        g_held    = false;
        g_sliders = {};
    }

    bool RestoreBaseline(RE::Actor* a_actor) {
        if (!g_wrote) {
            return false;
        }
        g_wrote = false;
        auto* const base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base || !base->faceData) {
            return false;
        }
        if (!OS::FaceSlidersAnySet(Read(*base->faceData))) {
            return false;
        }
        OS::FaceSliders blank{};
        blank.morphs.fill(OS::kFaceSliderUnset);
        blank.parts.fill(-1);
        Write(*base->faceData, blank);
        spdlog::info("FaceSliderHold: blanked the sliders we'd put on the base at this boundary");
        return true;
    }

    bool Apply(RE::Actor* a_actor) {
        if (!g_held || !a_actor) {
            return false;
        }
        auto* const base = a_actor->GetActorBase();
        if (!base) {
            return false;
        }
        OS::FaceSliders now{};
        now.morphs.fill(OS::kFaceSliderUnset);
        now.parts.fill(-1);
        if (base->faceData) {
            now = Read(*base->faceData);
        }
        if (now.morphs == g_sliders.morphs && now.parts == g_sliders.parts) {
            return false;  // the load kept them; say nothing
        }
        FaceData* target = base->faceData;
        if (!target || !OS::FaceSlidersAnySet(now)) {
            target = RE::malloc<FaceData>();
            if (!target) {
                spdlog::warn("FaceSliderHold: no memory for a face block; the sliders stay "
                             "dropped for this load.");
                return false;
            }
            base->faceData = target;
        }
        Write(*target, g_sliders);
        base->AddChange(RE::TESNPC::ChangeFlags::kFace);
        g_wrote = true;
        std::size_t set = 0;
        for (const float m : g_sliders.morphs) {
            if (m < 1.0e30f) ++set;
        }
        spdlog::info(
            "FaceSliderHold: the load dropped the face sliders the save states, so {} of {} go back on before the "
            "head rebuilds",
                     set, OS::kFaceSliderCount);
        return true;
    }
}  // namespace OS::FaceSliderHold
