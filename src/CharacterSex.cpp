#include "CharacterSex.h"

#include "PCH.h"

namespace OS::CharacterSex {
    namespace {
        bool g_held{ false };
        bool g_female{ false };
        bool g_baselineTaken{ false };
        bool g_baselineFemale{ false };
    }  // namespace

    void Hold(bool a_female) {
        g_held   = true;
        g_female = a_female;
    }

    bool Held(bool& a_female) {
        if (!g_held) {
            return false;
        }
        a_female = g_female;
        return true;
    }

    void Clear() {
        g_held   = false;
        g_female = false;
    }

    void NoteBaselineBeforeWrite(RE::Actor* a_actor) {
        if (g_baselineTaken || !a_actor) {
            return;
        }
        auto* const base = a_actor->GetActorBase();
        if (!base) {
            return;
        }
        using Flag       = RE::ACTOR_BASE_DATA::Flag;
        g_baselineFemale = base->actorData.actorBaseFlags.all(Flag::kFemale);
        g_baselineTaken  = true;
        spdlog::info("CharacterSex: the base read {} before we touched it; that is what the "
                     "load boundary puts back.",
                     g_baselineFemale ? "female" : "male");
    }

    bool RestoreBaseline(RE::Actor* a_actor) {
        if (!g_baselineTaken) {
            return false;  // we never wrote; there is nothing of ours to undo
        }
        const bool wanted = g_baselineFemale;
        g_baselineTaken  = false;
        g_baselineFemale = false;
        if (!a_actor) {
            return false;
        }
        auto* const base = a_actor->GetActorBase();
        if (!base) {
            return false;
        }
        using Flag       = RE::ACTOR_BASE_DATA::Flag;
        const bool isNow = base->actorData.actorBaseFlags.all(Flag::kFemale);
        if (isNow == wanted) {
            return false;  // the load already put it back; say nothing
        }
        if (wanted) {
            base->actorData.actorBaseFlags.set(Flag::kFemale);
        } else {
            base->actorData.actorBaseFlags.reset(Flag::kFemale);
        }
        spdlog::info("CharacterSex: the base reads {} as we set it, so it goes back to {}",
                     isNow ? "female" : "male", wanted ? "female" : "male");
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
        using Flag       = RE::ACTOR_BASE_DATA::Flag;
        const bool isNow = base->actorData.actorBaseFlags.all(Flag::kFemale);
        if (isNow == g_female) {
            return false;
        }
        NoteBaselineBeforeWrite(a_actor);
        if (g_female) {
            base->actorData.actorBaseFlags.set(Flag::kFemale);
        } else {
            base->actorData.actorBaseFlags.reset(Flag::kFemale);
        }
        spdlog::info("CharacterSex: the base read {} and this character's look says {}; "
                     "the flag is put back before the body is built.",
                     isNow ? "female" : "male", g_female ? "female" : "male");
        return true;
    }
}  // namespace OS::CharacterSex
