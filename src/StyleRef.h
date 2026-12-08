#pragma once

#include "PCH.h"
#include "Outfit.h"

namespace OS::StyleRef {
    // {modName, localFormID} -> live ARMO in the current load order. Returns
    // nullptr when the plugin is absent or the form is not an armor.
    RE::TESObjectARMO* Resolve(const StyleRefKey& a_key);

    RE::TESObjectWEAP* ResolveWeapon(const StyleRefKey& a_key);
    RE::TESAmmo*       ResolveAmmo(const StyleRefKey& a_key);

    // The live style form of any dimension (ARMO, WEAP or AMMO), for callers that hold a key without knowing which kind
    // it names - the Collection keeps all three in one map
    RE::TESBoundObject* ResolveAny(const StyleRefKey& a_key);

    // Style form (ARMO, WEAP or AMMO) -> persistable key
    bool Make(RE::TESForm* a_form, StyleRefKey& a_out);
}  // namespace OS::StyleRef
