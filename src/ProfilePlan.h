#pragma once

#include "ProfileCodec.h"

#include <vector>

// The apply pipeline's engine-free half: which steps run and in what order for a given profile and a given set of
// per-block checkboxes
namespace OS::ProfilePlan {
    enum class Step : std::uint8_t {
        kCharacter,
        kFace,
        kOutfit,
        kMakeup,
        kWeight,
        kBody,
        kShape,
        kSkin,
        kOverlays,
    };

    [[nodiscard]] inline const char* LogLabel(Step a_step) {
        switch (a_step) {
            case Step::kCharacter: return "character";
            case Step::kFace:     return "face";
            case Step::kOutfit:   return "outfit";
            case Step::kMakeup:   return "makeup";
            case Step::kWeight:   return "weight";
            case Step::kBody:     return "body";
            case Step::kShape:    return "shape";
            case Step::kSkin:     return "skin";
            case Step::kOverlays: return "overlays";
        }
        return "?";
    }

    struct Participation {
        bool character{ false };
        bool face{ false };
        bool outfit{ false };
        bool dyes{ false };
        bool makeup{ false };
        bool weight{ false };
        bool body{ false };
        bool shape{ false };
        bool skin{ false };
        bool overlays{ false };
    };

    [[nodiscard]] inline Participation ParticipationFor(
        const ProfileCodec::Profile& a_profile) {
        Participation p;
        p.character = a_profile.character.has_value();
        p.face     = a_profile.face.has_value();
        p.outfit   = a_profile.outfit.has_value();
        // The dye data lives inside the outfit block, so its presence is the
        // outfit's; the split is a choice about applying, not about storage.
        p.dyes     = a_profile.outfit.has_value();
        p.makeup   = a_profile.makeup.has_value() && !a_profile.makeup->empty();
        p.weight   = a_profile.weight.has_value();
        p.body     = a_profile.body.has_value();
        p.shape    = a_profile.shape.has_value();
        p.skin     = a_profile.skin.has_value();
        p.overlays = a_profile.overlays.has_value();
        return p;
    }

    [[nodiscard]] inline Participation And(Participation a_a, Participation a_b) {
        return Participation{
            a_a.character && a_b.character,
            a_a.face && a_b.face,       a_a.outfit && a_b.outfit,
            a_a.dyes && a_b.dyes,
            a_a.makeup && a_b.makeup,   a_a.weight && a_b.weight,
            a_a.body && a_b.body,       a_a.shape && a_b.shape,
            a_a.skin && a_b.skin,       a_a.overlays && a_b.overlays,
        };
    }

    [[nodiscard]] inline Participation AllOn() {
        return Participation{ true, true, true, true, true,
                              true, true, true, true, true };
    }

    // How many blocks a set names
    [[nodiscard]] inline int Count(const Participation& a_p) {
        return (a_p.character ? 1 : 0) + (a_p.face ? 1 : 0) +
               (a_p.outfit ? 1 : 0) + (a_p.dyes ? 1 : 0) +
               (a_p.makeup ? 1 : 0) + (a_p.weight ? 1 : 0) +
               (a_p.body ? 1 : 0) + (a_p.shape ? 1 : 0) + (a_p.skin ? 1 : 0) +
               (a_p.overlays ? 1 : 0);
    }

    [[nodiscard]] inline Participation EveryUsable(const Participation& a_present,
                                                   bool a_faceUsable) {
        auto p = a_present;
        if (!a_faceUsable) {
            p.face = false;
        }
        return p;
    }

    // The sequence. Participation filters it; nothing reorders it.
    [[nodiscard]] inline std::vector<Step> Build(const Participation& a_take) {
        std::vector<Step> steps;
        if (a_take.character) steps.push_back(Step::kCharacter);
        if (a_take.face)     steps.push_back(Step::kFace);
        if (a_take.outfit || a_take.dyes) steps.push_back(Step::kOutfit);
        if (a_take.makeup)   steps.push_back(Step::kMakeup);
        if (a_take.weight)   steps.push_back(Step::kWeight);
        if (a_take.body)     steps.push_back(Step::kBody);
        if (a_take.shape)    steps.push_back(Step::kShape);
        if (a_take.skin)     steps.push_back(Step::kSkin);
        if (a_take.overlays) steps.push_back(Step::kOverlays);
        return steps;
    }
}  // namespace OS::ProfilePlan
