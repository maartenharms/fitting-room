#pragma once

#include <cstdint>

// Whether a BGSHeadPart should be offered to a given actor as a choice of the head-part type being edited: hair, eyes
// or brows
namespace OS::HeadPartPlan {
    enum class Reject : std::uint8_t {
        kNone,         // offer it
        kWrongType,    // a different head-part type entirely
        kNotPlayable,  // the record is not offered in character creation
        kExtraPart,    // rides inside a chosen part (hairlines), never picked directly
        kWrongSex,
        kWrongRace,
    };

    // Everything about one candidate record that bears on the decision, read off the form by the caller
    struct Candidate {
        bool typeMatches{ false };  // part->type == the type being edited
        bool playable{ false };     // Flag::kPlayable
        bool extraPart{ false };    // IsExtraPart()
        bool flagMale{ false };     // Flag::kMale
        bool flagFemale{ false };   // Flag::kFemale
        bool hasRaceList{ false };  // validRaces != nullptr
        // ...and it contains this actor's race, or the armour race that race points at
        bool raceListed{ false };
        // Not a property of this record
        bool raceListsSayNothing{ false };
    };

    [[nodiscard]] inline Reject Judge(const Candidate& a_c, bool a_actorIsFemale) {
        // Ordered cheapest and broadest first: type discards almost the whole form array on every call, and there are
        // thousands of head parts in a load order this size
        if (!a_c.typeMatches) {
            return Reject::kWrongType;
        }
        if (!a_c.playable) {
            return Reject::kNotPlayable;
        }
        if (a_c.extraPart) {
            return Reject::kExtraPart;
        }
        // Neither flag set = unrestricted
        if (a_c.flagMale || a_c.flagFemale) {
            if (a_actorIsFemale ? !a_c.flagFemale : !a_c.flagMale) {
                return Reject::kWrongSex;
            }
        }
        if (a_c.hasRaceList && !a_c.raceListed && !a_c.raceListsSayNothing) {
            return Reject::kWrongRace;
        }
        return Reject::kNone;
    }

    [[nodiscard]] inline const char* ReasonName(Reject a_r) {
        switch (a_r) {
            case Reject::kNone:        return "offered";
            case Reject::kWrongType:   return "wrong type";
            case Reject::kNotPlayable: return "not playable";
            case Reject::kExtraPart:   return "extra part";
            case Reject::kWrongSex:    return "wrong sex";
            case Reject::kWrongRace:   return "wrong race";
        }
        return "unknown";
    }
}  // namespace OS::HeadPartPlan
