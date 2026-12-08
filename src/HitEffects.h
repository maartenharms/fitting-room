#pragma once
#include "PCH.h"

namespace OS::HitFx {
    inline constexpr REL::RelocationID kInstantiateHitShader{ 19446, 19872 };
    inline constexpr REL::RelocationID kInstantiateHitArt{ 22289, 22769 };

    inline RE::ShaderReferenceEffect* InstantiateHitShader(
        RE::TESObjectREFR* a_ref, RE::TESEffectShader* a_shader, float a_dur,
        RE::TESObjectREFR* a_facingRef = nullptr, bool a_faceTarget = false,
        bool a_attachToCamera = false, RE::NiAVObject* a_attachNode = nullptr,
        bool a_interfaceEffect = false) {
        using func_t = RE::ShaderReferenceEffect* (*)(RE::TESObjectREFR*, RE::TESEffectShader*,
                                                      float, RE::TESObjectREFR*, bool, bool,
                                                      RE::NiAVObject*, bool);
        static REL::Relocation<func_t> func{ kInstantiateHitShader };
        return func(a_ref, a_shader, a_dur, a_facingRef, a_faceTarget, a_attachToCamera,
                    a_attachNode, a_interfaceEffect);
    }

    inline RE::ModelReferenceEffect* InstantiateHitArt(
        RE::TESObjectREFR* a_ref, RE::BGSArtObject* a_art, float a_dur,
        RE::TESObjectREFR* a_facingRef, bool a_faceTarget, bool a_attachToCamera,
        RE::NiAVObject* a_attachNode = nullptr, bool a_interfaceEffect = false) {
        using func_t = RE::ModelReferenceEffect* (*)(RE::TESObjectREFR*, RE::BGSArtObject*, float,
                                                     RE::TESObjectREFR*, bool, bool,
                                                     RE::NiAVObject*, bool);
        static REL::Relocation<func_t> func{ kInstantiateHitArt };
        return func(a_ref, a_art, a_dur, a_facingRef, a_faceTarget, a_attachToCamera,
                    a_attachNode, a_interfaceEffect);
    }
}
