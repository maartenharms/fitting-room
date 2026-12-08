#include "OutfitDye.h"

#include "ApparelPreviewSignal.h"  // skip the slots a hover preview owns
#include "DyeFlash.h"              // the stripe flash's lifetime rules
#include "DyeGate.h"
#include "DyeRamp.h"      // the two-stop ramp, and which target it lands on
#include "DyeStrength.h"  // how much of the chosen colour lands
#include "DyeKey.h"
#include "DyeTexture.h"   // rung 3: the tinted-diffuse cache
#include "PbrPearl.h"     // a pearl's writes on Community Shaders' PBR material
#include "MaterialReading.h"  // Describe, for the eye pass's before-and-after
#include "HeadPart.h"     // DiscoveredSlots: the slots a mod invented
#include "NpcHair.h"      // AppliedTo, AttachedRootNames: a follower's hair worn through us
#include "NpcHairNames.h" // EdidOfOwnRoot: the part behind one of our renamed roots
#include "SkinApi.h"
#include "StyleRef.h"     // Make: a part becomes the key its colour is stored under
#include "RequipDiff.h"      // RequipMayPaint, which shapes the flourish may light
#include "RequipFlourish.h"  // kPeakEmissiveMult, the top of the requip ramp
#include "OutfitSession.h"
#include "Overlay1P.h"         // Build the first person clones skee never makes
#include "OverlayReconcile.h"  // LogOverlayCensus at the chain's settled point
#include "Settings.h"
#include "StyleCatalog.h"  // ClassOfWeaponForm, for the weapon walk

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>  // strtoul, for the eye spike's hex colour
#include <exception>
#include <thread>  // the chain's real-time wait between walks
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace OS::OutfitDye {
    namespace {
        constexpr float kTintScale = 1.0f / 255.0f;

        static_assert(OS::kBitCount ==
                          static_cast<std::uint32_t>(RE::BIPED_OBJECTS::kEditorTotal),
                      "dye bits must line up 1:1 with the armour biped objects");

        using PF = RE::BSShaderProperty::EShaderPropertyFlag8;

        constexpr PF kSwapFlags[] = {
            PF::kEnvMap,   PF::kParallax,    PF::kParallaxOcclusion,
            PF::kGlowMap,  PF::kFace,        PF::kHairTint,
            PF::kEyeReflect, PF::kMultiLayerParallax,
            PF::kFaceGenRGBTint,
            // Bit 42, community shaders' True PBR marker, and it is a crash and not a cosmetic without this entry (a
            // CTD on leaving the editor, CommunityShaders.dll TruePBR.cpp:1507)
            PF::kVertexLighting,
            PF::kSoftLighting, PF::kRimLighting, PF::kBackLighting,
        };

        struct Swapped {
            enum class Kind : std::uint8_t {
                kMaterial,
                kEmissive,  // spike rung 2: the property's own emissive colour
            };
            Kind                          kind{ Kind::kMaterial };
            RE::NiPointer<RE::BSGeometry> geom;
            RE::BSLightingShaderProperty* prop{ nullptr };
            RE::BSShaderMaterial*         original{ nullptr };  // holds one ref
            std::uint64_t                 flags{ 0 };
            RE::NiColor                   origEmissive{};
            float                         origEmissiveMult{ 1.0f };
        };

        auto&                                                  g_swapped =
            *new std::unordered_map<RE::FormID, std::vector<Swapped>>();
        std::unordered_map<RE::FormID, std::vector<ShapeInfo>>  g_shapes;

        std::atomic<bool> g_passDump{ false };

        std::mutex        g_dyePreviewLock;
        DyePreview::State g_dyePreview;
        std::atomic<bool> g_dyePreviewOn{ false };

        [[nodiscard]] DyePreview::State DyePreviewFor(RE::Actor* a_actor) {
            if (!g_dyePreviewOn.load(std::memory_order_acquire) || !a_actor) {
                return {};
            }
            std::scoped_lock l(g_dyePreviewLock);
            if (!g_dyePreview.armed || a_actor->GetFormID() != g_dyePreview.actorId) {
                return {};
            }
            return g_dyePreview;
        }

        struct RetryState {
            unsigned    walksLeft{ 0 };
            unsigned    postsLeft{ 0 };
            std::size_t pending{ 1 };  // 1 so the first link always has a reason to run
            std::chrono::steady_clock::time_point lastWalk{};  // epoch: the first link walks
            std::chrono::steady_clock::time_point started{};
            unsigned    walksDone{ 0 };
            unsigned    postsDone{ 0 };
        };

        std::unordered_map<RE::FormID, RetryState> g_retry;

        // One lock over all three maps
        std::mutex g_lock;

        bool OccupantIsForeign(std::uint32_t a_bit, RE::TESForm* a_item) {
            return a_bit == kBitShield && a_item != nullptr &&
                   !a_item->Is(RE::FormType::Armor);
        }

        DyeSkipReason ForeignReasonFor(RE::TESForm* a_item) {
            if (a_item && a_item->Is(RE::FormType::Weapon)) {
                return DyeSkipReason::kOffHandWeapon;
            }
            if (a_item && a_item->Is(RE::FormType::Light)) {
                return DyeSkipReason::kTorch;
            }
            return DyeSkipReason::kUnsupported;
        }

        // properties[] sits behind the runtime-data accessor because its offset
        // differs between VR and SE/AE, which is what that indirection is for.
        RE::BSLightingShaderProperty* LightingPropOf(RE::BSGeometry* a_geom) {
            return netimmerse_cast<RE::BSLightingShaderProperty*>(
                a_geom->GetGeometryRuntimeData()
                    .shaderProperty
                    .get());
        }

        bool IsUnder(RE::NiAVObject* a_obj, const RE::NiAVObject* a_root) {
            for (auto* n = a_obj; n; n = n->parent) {
                if (n == a_root) {
                    return true;
                }
            }
            return false;
        }

        const char* FeatureName(RE::BSShaderMaterial::Feature a_feature) {
            using F = RE::BSShaderMaterial::Feature;
            switch (a_feature) {
                case F::kDefault:            return "Default";
                case F::kEnvironmentMap:     return "EnvironmentMap";
                case F::kGlowMap:            return "GlowMap";
                case F::kParallax:           return "Parallax";
                case F::kFaceGen:            return "FaceGen";
                case F::kFaceGenRGBTint:     return "FaceGenRGBTint";
                case F::kHairTint:           return "HairTint";
                case F::kParallaxOcc:        return "ParallaxOcc";
                case F::kMultilayerParallax: return "MultilayerParallax";
                case F::kEye:                return "Eye";
                default:                     return "other";
            }
        }

        std::string ReadableShapeName(const char* a_raw) {
            std::string raw = a_raw ? a_raw : "";
            std::uint32_t ids[2]{};
            const auto    n = OS::EngineShapeFormIDs(raw, ids, 2);
            for (std::size_t i = 0; i < n; ++i) {
                auto* const form = RE::TESForm::LookupByID(ids[i]);
                if (!form) {
                    continue;
                }
                if (const char* nm = form->GetName(); nm && *nm) {
                    return nm;
                }
                if (const char* ed = form->GetFormEditorID(); ed && *ed) {
                    return ed;
                }
            }
            return raw;
        }

        bool IsDyeableFeature(RE::BSShaderMaterial::Feature a_feature) {
            using F = RE::BSShaderMaterial::Feature;
            if (a_feature == F::kDefault) {
                return true;
            }
            if (a_feature == F::kEnvironmentMap) {
                return true;
            }
            return false;
        }

        DyeSkipReason SkipReasonFor(RE::BSShaderMaterial::Feature a_feature) {
            using F = RE::BSShaderMaterial::Feature;
            switch (a_feature) {
                case F::kDefault:
                    return DyeSkipReason::kNone;
                case F::kEnvironmentMap:
                    return DyeSkipReason::kNone;
                case F::kHairTint:
                    return DyeSkipReason::kHair;
                case F::kFaceGen:
                case F::kFaceGenRGBTint:
                    return DyeSkipReason::kCharacterColour;
                case F::kEye:
                    return DyeSkipReason::kEyes;
                case F::kGlowMap:
                    return DyeSkipReason::kGlow;
                default:
                    return DyeSkipReason::kUnsupported;
            }
        }

        struct Census {
            std::size_t shapes{ 0 };
            std::size_t pbr{ 0 };            // kVertexLighting
            std::size_t specular{ 0 };       // kSpecular
            std::size_t vertexColours{ 0 };  // VF_COLORS
            std::size_t vertexPos{ 0 };      // VF_VERTEX
            std::size_t dynamic{ 0 };        // kDynamicTriShape
            std::array<std::size_t, 20> byFeature{};
        };

        void CensusShape(Census& a_t, RE::BSGeometry* a_geom,
                         RE::BSLightingShaderProperty* a_prop,
                         RE::BSShaderMaterial::Feature a_feature, std::uint32_t a_bit) {
            using PFlag = RE::BSShaderProperty::EShaderPropertyFlag;

            const auto& rt = a_geom->GetGeometryRuntimeData();
            const auto  desc = static_cast<std::uint32_t>(rt.vertexDesc.GetFlags());
            const bool  vc   = rt.vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_COLORS);
            const bool  pbr  = a_prop->flags.any(PFlag::kVertexLighting);
            const bool  spec = a_prop->flags.any(PFlag::kSpecular);
            const bool  dyn  = a_geom->GetType() == RE::BSGeometry::Type::kDynamicTriShape;

            ++a_t.shapes;
            a_t.pbr += pbr ? 1 : 0;
            a_t.specular += spec ? 1 : 0;
            a_t.vertexColours += vc ? 1 : 0;
            a_t.vertexPos +=
                rt.vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_VERTEX) ? 1 : 0;
            a_t.dynamic += dyn ? 1 : 0;
            if (const auto f = static_cast<std::size_t>(a_feature); f < a_t.byFeature.size()) {
                ++a_t.byFeature[f];
            }

            const auto* const mat =
                static_cast<const RE::BSLightingShaderMaterialBase*>(a_prop->material);
            const auto* const diffuse = mat->diffuseTexture.get();
            spdlog::debug("DyeCensus: slot {:2} '{}' feature={} pbr={} specular={} "
                         "vcolours={} vdesc=0x{:04X} dynamic={} geomType={} "
                         "specPower={:.3f} specScale={:.3f} specColor=({:.3f},{:.3f},{:.3f}) "
                         "diffuse='{}'",
                         a_bit, a_geom->name.c_str(), FeatureName(a_feature), pbr, spec, vc,
                         desc, dyn, static_cast<int>(a_geom->GetType().get()),
                         mat->specularPower, mat->specularColorScale,
                         mat->specularColor.red, mat->specularColor.green,
                         mat->specularColor.blue,
                         diffuse ? diffuse->name.c_str() : "<none>");
        }

        bool SwapToTintMaterial(RE::BSGeometry* a_geom, RE::BSLightingShaderProperty* a_prop,
                                const RE::NiColor& a_tint, Swapped& a_out) {
            auto* const fresh = RE::BSLightingShaderMaterialBase::CreateMaterial<
                RE::BSLightingShaderMaterialFacegenTint>();
            if (!fresh) {
                return false;
            }
            fresh->CopyBaseMembers(
                static_cast<RE::BSLightingShaderMaterialBase*>(a_prop->material));
            fresh->tintColor = a_tint;

            a_out.geom     = RE::NiPointer<RE::BSGeometry>(a_geom);
            a_out.prop     = a_prop;
            a_out.original = a_prop->material;
            a_out.original->IncRef();
            a_out.flags = a_prop->flags.underlying();

            a_prop->SetMaterial(fresh, true);
            delete fresh;

            for (const auto f : kSwapFlags) {
                a_prop->SetFlags(f, f == PF::kFaceGenRGBTint);
            }
            a_prop->DoClearRenderPasses();
            return true;
        }

        bool SwapToSameFeatureTint(RE::BSGeometry* a_geom,
                                   RE::BSLightingShaderProperty* a_prop,
                                   const RE::NiColor& a_tint, bool a_write, Swapped& a_out) {
            auto* const src = static_cast<RE::BSLightingShaderMaterialBase*>(a_prop->material);
            auto* const fresh = static_cast<RE::BSLightingShaderMaterialBase*>(src->Create());
            if (!fresh) {
                return false;
            }
            fresh->CopyMembers(src);

            if (a_write) {
                fresh->specularColor      = a_tint;
                fresh->specularColorScale = 1.0f;
            }

            a_out.geom     = RE::NiPointer<RE::BSGeometry>(a_geom);
            a_out.prop     = a_prop;
            a_out.original = a_prop->material;
            a_out.original->IncRef();
            a_out.flags = a_prop->flags.underlying();

            a_prop->SetMaterial(fresh, true);
            delete fresh;

            a_prop->DoClearRenderPasses();
            return true;
        }

        bool SwapToTintedDiffuse(RE::BSGeometry* a_geom, RE::BSLightingShaderProperty* a_prop,
                                 const RE::NiColor& a_tint, bool a_write, Swapped& a_out,
                                 bool& a_pending, RE::ActorHandle a_waiter,
                                 const DyeTexture::Ramp& a_ramp,
                                 const DyeMaterial& a_fin, std::uint8_t a_flake,
                                 std::uint8_t a_strength,
                                 bool a_previewOnly, std::uint32_t a_capPx = 0,
                                 DyeTexture::Blend a_diffuseBlend =
                                     DyeTexture::Blend::kSoftLight,
                                 bool a_repick = true, bool a_irisMask = false,
                                 const DyeTexture::MaskDye& a_maskDye = {}) {
            a_pending         = false;
            auto* const src   = static_cast<RE::BSLightingShaderMaterialBase*>(a_prop->material);
            auto* const shown = src->diffuseTexture.get();
            if (!shown) {
                // A lighting material with no diffuse. Nothing to replace, and
                // inventing one would be painting rather than dyeing.
                spdlog::warn("DyeSource: '{}' has a lighting material with NO diffuse "
                             "texture at all, so there is nothing to dye.",
                             a_geom->name.c_str());
                return false;
            }
            if (DyeKey::HasNoIdentity(shown->name.c_str())) {
                spdlog::debug("DyeSource: '{}' diffuse is nameless (ptr={}), so its key "
                              "comes from the material's authored path instead.",
                              a_geom->name.c_str(), static_cast<const void*>(shown));
            }
            const char* diffusePath = nullptr;
            const char* normalPath  = nullptr;
            const char* envPath     = nullptr;
            const char* envMaskPath = nullptr;
            const char* glowPath    = nullptr;
            if (const auto ts = src->textureSet) {
                diffusePath = ts->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse);
                normalPath  = ts->GetTexturePath(RE::BSTextureSet::Texture::kNormal);
                envPath     = ts->GetTexturePath(RE::BSTextureSet::Texture::kEnvironment);
                envMaskPath =
                    ts->GetTexturePath(RE::BSTextureSet::Texture::kEnvironmentMask);
                glowPath    = ts->GetTexturePath(RE::BSTextureSet::Texture::kGlowMap);
            }

            const bool reflective =
                src->GetFeature() == RE::BSShaderMaterial::Feature::kEnvironmentMap;
            const bool pbrShapeHere = a_prop->flags.any(
                RE::BSShaderProperty::EShaderPropertyFlag::kVertexLighting);
            PbrPearl::Writes pearlPlan{};
            if (pbrShapeHere && Settings::GetSingleton().dyePbrPearl &&
                PbrPearl::IsTruePbrMaterial(src)) {
                const auto srcFlags = *reinterpret_cast<const std::uint32_t*>(
                    reinterpret_cast<const std::byte*>(src) +
                    PbrPearl::kPbrFlagsOffset);
                pearlPlan = PbrPearl::PlanFor(srcFlags, true);
            }
            const auto carrier   = DyeRamp::CarrierFor(reflective, pearlPlan.Any());
            const auto effective = DyeRamp::EffectiveMode(
                DyeRamp::ModeFromByte(a_ramp.mode), carrier);

            DyeTexture::Ramp resolved = a_ramp;
            resolved.mode             = static_cast<std::uint8_t>(effective);

            const RE::NiColor secondTint =
                a_ramp.secondSet
                    ? RE::NiColor{ a_ramp.r2 / 255.0f, a_ramp.g2 / 255.0f, a_ramp.b2 / 255.0f }
                    : a_tint;

            const bool pearlRidesFuzz = DyeRamp::PearlRidesMaterial(carrier, effective);

            const DyeTexture::Ramp diffuseRamp =
                (DyeRamp::RampsDiffuse(effective) && !pearlRidesFuzz)
                    ? resolved
                    : DyeTexture::Ramp{};
            const DyeTexture::Ramp reflectionRamp =
                DyeRamp::RampsReflection(effective) ? resolved : DyeTexture::Ramp{};

            RE::NiPointer<RE::NiSourceTexture> tinted;
            if (a_write) {
                RE::NiSourceTexture* mask = nullptr;
                if (a_irisMask) {
                    mask = src->normalTexture.get();
                    if (!mask && !a_maskDye.irisSet) {
                        spdlog::debug("EyeLayer: '{}' has no normal map, so there is no "
                                     "iris disc to put a sclera colour outside of; "
                                     "nothing to dye.",
                                     a_geom->name.c_str());
                        return false;
                    }
                    if (!mask) {
                        spdlog::debug("EyeLayer: '{}' has no normal map, so there is no "
                                     "iris mask to read; the whole eye takes the dye.",
                                     a_geom->name.c_str());
                    }
                }

                RE::NiColor         tintHere    = a_tint;
                DyeTexture::MaskDye maskDyeHere = a_maskDye;
                const char*         maskHint    = normalPath;
                if (DyeRamp::IsMaskMode(effective)) {
                    const auto modeWord = [](DyeRamp::Mode a_m) {
                        return a_m == DyeRamp::Mode::kMetal   ? "metal"
                               : a_m == DyeRamp::Mode::kCloth ? "cloth"
                                                              : "twotone";
                    };
                    RE::NiSourceTexture* strength = nullptr;
                    bool                 red      = false;
                    if (reflective) {
                        const auto usable = [](RE::NiSourceTexture* a_tex, const char* a_path) {
                            if (!a_tex) {
                                return false;
                            }
                            const char* const name = a_tex->name.c_str();
                            if (DyeKey::IsEnginePlaceholder(name)) {
                                return false;
                            }
                            return (name && *name) || (a_path && *a_path);
                        };
                        auto* const envMaskTex =
                            static_cast<const RE::BSLightingShaderMaterialEnvmap*>(src)
                                ->envMaskTexture.get();
                        auto* const normalTex = src->normalTexture.get();
                        switch (DyeRamp::MapSourceFor(usable(envMaskTex, envMaskPath),
                                                      usable(normalTex, normalPath))) {
                            case DyeRamp::MapSource::kEnvMask:
                                strength = envMaskTex;
                                red      = true;
                                break;
                            case DyeRamp::MapSource::kNormalAlpha:
                                strength = normalTex;
                                red      = false;
                                break;
                            default:
                                break;
                        }
                    }
                    const auto take =
                        DyeRamp::DiffuseTakeFor(effective, reflective, strength != nullptr);
                    const auto colourOf = [&](DyeRamp::Take a_take) {
                        return a_take == DyeRamp::Take::kSecond ? secondTint : a_tint;
                    };
                    const auto byteOf = [](float a_v) {
                        return static_cast<std::uint8_t>(std::clamp(a_v * 255.0f + 0.5f, 0.0f, 255.0f));
                    };
                    switch (take) {
                        case DyeRamp::Take::kUntouched:
                            spdlog::debug("MetalSplit: '{}' is {}, and a {} dye has nothing to "
                                         "paint there, so it is left alone.",
                                         a_geom->name.c_str(),
                                         reflective ? "all metal" : "not reflective at all",
                                         modeWord(effective));
                            return false;
                        case DyeRamp::Take::kPrimary:
                        case DyeRamp::Take::kSecond:
                            tintHere = colourOf(take);
                            spdlog::debug("MetalSplit: '{}' is {} with no map to split it, so "
                                         "the {} dye paints it whole with its {} colour.",
                                         a_geom->name.c_str(),
                                         reflective ? "all metal" : "not reflective",
                                         modeWord(effective),
                                         take == DyeRamp::Take::kSecond ? "second" : "first");
                            break;
                        case DyeRamp::Take::kSplit: {
                            const auto split = DyeRamp::SplitFor(effective);
                            mask             = strength;
                            maskHint         = red ? envMaskPath : normalPath;
                            maskDyeHere      = DyeTexture::MaskDye{};
                            maskDyeHere.region  = true;
                            maskDyeHere.red     = red;
                            maskDyeHere.cut     = a_ramp.cut;
                            maskDyeHere.irisSet = split.inside != DyeRamp::Take::kUntouched;
                            tintHere = maskDyeHere.irisSet ? colourOf(split.inside)
                                                           : RE::NiColor{ 0.0f, 0.0f, 0.0f };
                            maskDyeHere.scleraSet = split.outside != DyeRamp::Take::kUntouched;
                            if (maskDyeHere.scleraSet) {
                                const auto c  = colourOf(split.outside);
                                maskDyeHere.r = byteOf(c.red);
                                maskDyeHere.g = byteOf(c.green);
                                maskDyeHere.b = byteOf(c.blue);
                            }
                            spdlog::debug("MetalSplit: '{}' splits by its {} '{}' under a {} "
                                         "dye: the metal {}, the rest {}.",
                                         a_geom->name.c_str(),
                                         red ? "environment mask" : "normal map's alpha",
                                         (strength->name.c_str() && *strength->name.c_str())
                                             ? strength->name.c_str()
                                             : (maskHint ? maskHint : "(nameless)"),
                                         modeWord(effective),
                                         maskDyeHere.irisSet ? "takes colour" : "is left alone",
                                         maskDyeHere.scleraSet ? "takes colour" : "is left alone");
                            break;
                        }
                    }
                }
                const auto diffuseBlendHere =
                    (DyeRamp::RampsDiffuse(effective) && !pearlRidesFuzz)
                        ? DyeTexture::Blend::kRecolour
                        : a_diffuseBlend;
                if (diffuseBlendHere != a_diffuseBlend) {
                    spdlog::info(
                        "DyeRamp: '{}' runs a nacre ramp on its diffuse, so the blend is recolour rather than '{}'",
                                 a_geom->name.c_str(), DyeTexture::BlendName(a_diffuseBlend));
                }
                if (pearlRidesFuzz) {
                    spdlog::info(
                        "PbrPearl: '{}' sends its ramp to the {}, so the diffuse takes "
                        "the flat tint through blend '{}' like any flat dye.",
                        a_geom->name.c_str(),
                        pearlPlan.fuzz && pearlPlan.coat ? "FUZZ and COAT"
                        : pearlPlan.fuzz                 ? "FUZZ"
                                                         : "COAT",
                        DyeTexture::BlendName(a_diffuseBlend));
                }
                tinted = DyeTexture::Acquire(shown, tintHere, a_waiter, diffuseBlendHere,
                                             diffuseRamp, a_previewOnly, a_capPx, mask,
                                             maskDyeHere, diffusePath, maskHint);
                if (!tinted) {
                    a_pending = true;
                    return false;
                }
            }

            auto* const fresh = static_cast<RE::BSLightingShaderMaterialBase*>(src->Create());
            if (!fresh) {
                return false;
            }
            fresh->CopyMembers(src);

            if (a_write) {
                fresh->diffuseTexture = RE::NiPointer<RE::NiSourceTexture>(tinted);

                bool pbrPearlMaterial = false;
                if (a_prop->flags.any(
                        RE::BSShaderProperty::EShaderPropertyFlag::kVertexLighting) &&
                    Settings::GetSingleton().dyePbrPearl) {
                    if (!PbrPearl::IsTruePbrMaterial(fresh)) {
                        const char* const rtti = PbrPearl::MsvcRttiName(fresh);
                        spdlog::info(
                            "PbrPearl: '{}' is flagged kVertexLighting but its material RTTI is '{}', so the classic "
                            "finish applies",
                            a_geom->name.c_str(), rtti ? rtti : "(unreadable)");
                    } else {
                        pbrPearlMaterial = true;
                        auto* const bytes    = reinterpret_cast<std::byte*>(fresh);
                        const auto  pbrFlags = *reinterpret_cast<const std::uint32_t*>(
                            bytes + PbrPearl::kPbrFlagsOffset);
                        const bool twoStop    = effective != DyeRamp::Mode::kFlat &&
                                             !DyeRamp::IsMaskMode(effective);
                        const bool haveColour = twoStop || a_fin.sheenSet;
                        const std::uint8_t cr = twoStop ? a_ramp.r2 : a_fin.sheenR;
                        const std::uint8_t cg = twoStop ? a_ramp.g2 : a_fin.sheenG;
                        const std::uint8_t cb = twoStop ? a_ramp.b2 : a_fin.sheenB;
                        const auto  plan = PbrPearl::PlanFor(pbrFlags, haveColour);
                        const float lin[3] = { PbrPearl::SrgbToLinear(cr),
                                               PbrPearl::SrgbToLinear(cg),
                                               PbrPearl::SrgbToLinear(cb) };
                        const float linMax =
                            std::max(lin[0], std::max(lin[1], lin[2]));
                        const float energy = PbrPearl::FuzzEnergyScale(linMax);
                        if (plan.fuzz && energy <= 0.0f) {
                            spdlog::info(
                                "PbrPearl: '{}' second stop {:02X}{:02X}{:02X} is too "
                                "dark to carry a hue, so the fuzz keeps its shipped "
                                "colour.",
                                a_geom->name.c_str(), cr, cg, cb);
                        }
                        if (plan.fuzz && energy > 0.0f) {
                            auto* const fuzz = reinterpret_cast<float*>(
                                bytes + PbrPearl::kFuzzColorOffset);
                            auto* const weight = reinterpret_cast<float*>(
                                bytes + PbrPearl::kFuzzWeightOffset);
                            const float shipped = *weight;
                            fuzz[0]             = lin[0] * energy;
                            fuzz[1]             = lin[1] * energy;
                            fuzz[2]             = lin[2] * energy;
                            *weight = PbrPearl::FuzzWeightFor(
                                shipped, a_strength,
                                Settings::GetSingleton().dyePbrPearlSheenMax);
                            spdlog::debug(
                                "PbrPearl: '{}' fuzz takes {:02X}{:02X}{:02X} at x{:.1f}, weight {:.3f} -> {:.3f} "
                                "(strength {}, ceiling {:.2f}), pbrFlags {:#x}",
                                a_geom->name.c_str(), cr, cg, cb, energy, shipped,
                                *weight, a_strength,
                                Settings::GetSingleton().dyePbrPearlSheenMax, pbrFlags);
                        }
                        if (plan.coat) {
                            auto* const coat = reinterpret_cast<float*>(
                                bytes + PbrPearl::kCoatColorOffset);
                            coat[0] = lin[0];
                            coat[1] = lin[1];
                            coat[2] = lin[2];
                            spdlog::info(
                                "PbrPearl: '{}' coat takes {:02X}{:02X}{:02X}, pbrFlags "
                                "{:#x}.",
                                a_geom->name.c_str(), cr, cg, cb, pbrFlags);
                        }
                        if (haveColour && !plan.Any()) {
                            spdlog::info(
                                "PbrPearl: '{}' has no colourable feature (pbrFlags {:#x}; fuzz needs {:#x}, a "
                                "coloured coat {:#x}|{:#x}), so the pearl's second colour has nowhere to go",
                                a_geom->name.c_str(), pbrFlags, PbrPearl::kFuzz,
                                PbrPearl::kTwoLayer, PbrPearl::kColoredCoat);
                        }
                        if (a_fin.glossSet) {
                            auto* const scale = reinterpret_cast<float*>(
                                bytes + PbrPearl::kRoughnessScaleOffset);
                            const float shipped = *scale;
                            *scale = PbrPearl::RoughnessScaleFor(shipped, a_fin.gloss);
                            spdlog::info(
                                "PbrPearl: '{}' gloss {} moves roughnessScale {:.3f} -> "
                                "{:.3f}.",
                                a_geom->name.c_str(), a_fin.gloss, shipped, *scale);
                        }
                    }
                }
                if (!pbrPearlMaterial && a_fin.sheenSet) {
                    fresh->specularColor = RE::NiColor{ a_fin.sheenR / 255.0f,
                                                        a_fin.sheenG / 255.0f,
                                                        a_fin.sheenB / 255.0f };
                    fresh->specularColorScale = 1.0f;
                    spdlog::debug(
                        "DyeFinish: '{}' sheen {:02X}{:02X}{:02X}, specular flag {}, "
                        "power {:.1f}, feature {}",
                        a_geom->name.c_str(), a_fin.sheenR, a_fin.sheenG, a_fin.sheenB,
                        a_prop->flags.any(
                            RE::BSShaderProperty::EShaderPropertyFlag::kSpecular),
                        fresh->specularPower, FeatureName(src->GetFeature()));
                }
                if (!pbrPearlMaterial && a_fin.glossSet) {
                    const float factor =
                        std::exp2((static_cast<int>(a_fin.gloss) - 128) / 64.0f);
                    fresh->specularPower =
                        std::clamp(fresh->specularPower * factor, 10.0f, 500.0f);
                }

                if (a_flake > 0) {
                    auto* const normal = fresh->normalTexture.get();
                    if (!normal) {
                        spdlog::debug("DyeFinish: '{}' has no normal map, so no glints.",
                                     a_geom->name.c_str());
                    } else if (const auto glinted = DyeTexture::Acquire(
                                   normal, RE::NiColor{ a_flake / 255.0f, 0.0f, 0.0f },
                                   a_waiter, DyeTexture::Blend::kFlakeNormal,
                                   DyeTexture::Ramp{}, a_previewOnly, 0, nullptr, {},
                                   normalPath)) {
                        spdlog::debug("DyeFinish: '{}' normal '{}' glinted at {}/255.",
                                     a_geom->name.c_str(), normal->name.c_str(), a_flake);
                        fresh->normalTexture = RE::NiPointer<RE::NiSourceTexture>(glinted);
                    } else {
                        a_pending = true;
                    }
                }

                const auto& cfg = Settings::GetSingleton();
                if (src->GetFeature() == RE::BSShaderMaterial::Feature::kEnvironmentMap) {
                    auto* const env = static_cast<RE::BSLightingShaderMaterialEnvmap*>(fresh);
                    if (cfg.dyeEnvScale >= 0.0f) {
                        spdlog::debug("DyeFinish: '{}' envMapScale {:.3f} -> {:.3f}",
                                     a_geom->name.c_str(), env->envMapScale, cfg.dyeEnvScale);
                        env->envMapScale = cfg.dyeEnvScale;
                    }

                    const auto reflTake = DyeRamp::ReflectionTakeFor(effective);
                    if (reflTake == DyeRamp::Take::kUntouched) {
                        spdlog::debug("MetalSplit: '{}' keeps its own reflection; a cloth "
                                     "dye does not reach the metal.",
                                     a_geom->name.c_str());
                    } else if (cfg.TintsReflection()) {
                        const RE::NiColor reflTint =
                            reflTake == DyeRamp::Take::kSecond ? secondTint : a_tint;
                        auto* const cubemap = env->envTexture.get();
                        if (!cubemap) {
                            spdlog::debug("DyeFinish: '{}' has NO envTexture, so it has no "
                                         "reflection colour to change.",
                                         a_geom->name.c_str());
                        } else if (const auto reflTinted = DyeTexture::Acquire(
                                       cubemap, reflTint, a_waiter,
                                       DyeTexture::Blend::kRecolour, reflectionRamp,
                                       a_previewOnly, 0, nullptr, {}, envPath)) {
                            spdlog::debug("DyeFinish: '{}' cubemap '{}' recoloured{}.",
                                         a_geom->name.c_str(), cubemap->name.c_str(),
                                         reflectionRamp.mode != 0
                                             ? " through a two-stop ramp, so it shifts with "
                                               "viewing angle"
                                             : "");
                            env->envTexture = RE::NiPointer<RE::NiSourceTexture>(reflTinted);
                        } else {
                            a_pending = true;
                        }
                    }

                    if (a_flake > 0) {
                        auto* const mask = env->envMaskTexture.get();
                        if (!mask) {
                            spdlog::debug("DyeFinish: '{}' has NO envMaskTexture, so there "
                                         "is nothing to break into flakes.",
                                         a_geom->name.c_str());
                        } else if (const auto flaked = DyeTexture::Acquire(
                                       mask,
                                       RE::NiColor{ a_flake / 255.0f, 0.0f, 0.0f },
                                       a_waiter, DyeTexture::Blend::kFlake,
                                       DyeTexture::Ramp{}, a_previewOnly, 0, nullptr, {},
                                       envMaskPath)) {
                            spdlog::debug("DyeFinish: '{}' mask '{}' broken into flakes at "
                                         "{}/255.",
                                         a_geom->name.c_str(), mask->name.c_str(), a_flake);
                            env->envMaskTexture = RE::NiPointer<RE::NiSourceTexture>(flaked);
                        } else {
                            a_pending = true;
                        }
                    }
                }

                if (src->GetFeature() == RE::BSShaderMaterial::Feature::kEye) {
                    auto* const eye = static_cast<RE::BSLightingShaderMaterialEye*>(fresh);
                    if (auto* const cube = eye->envTexture.get()) {
                        if (const auto t = DyeTexture::Acquire(
                                cube, a_tint, a_waiter, DyeTexture::Blend::kRecolour,
                                DyeTexture::Ramp{}, a_previewOnly, a_capPx, nullptr, {},
                                envPath)) {
                            spdlog::debug("EyeLayer: '{}' recoloured '{}'.",
                                         a_geom->name.c_str(), cube->name.c_str());
                            eye->envTexture = RE::NiPointer<RE::NiSourceTexture>(t);
                        } else {
                            a_pending = true;
                        }
                    }
                } else if (src->GetFeature() == RE::BSShaderMaterial::Feature::kGlowMap) {
                    auto* const gm = static_cast<RE::BSLightingShaderMaterialGlowmap*>(fresh);
                    if (auto* const glow = gm->glowTexture.get()) {
                        if (const auto t = DyeTexture::Acquire(
                                glow, a_tint, a_waiter, DyeTexture::Blend::kRecolour,
                                DyeTexture::Ramp{}, a_previewOnly, a_capPx, nullptr, {},
                                glowPath)) {
                            spdlog::debug("EyeLayer: '{}' recoloured glow '{}'.",
                                         a_geom->name.c_str(), glow->name.c_str());
                            gm->glowTexture = RE::NiPointer<RE::NiSourceTexture>(t);
                        } else {
                            a_pending = true;
                        }
                    }
                }
            }

            a_out.geom     = RE::NiPointer<RE::BSGeometry>(a_geom);
            a_out.prop     = a_prop;
            a_out.original = a_prop->material;
            a_out.original->IncRef();
            a_out.flags = a_prop->flags.underlying();

            a_prop->SetMaterial(fresh, true);
            delete fresh;

            if (a_repick) {
                a_prop->DoClearRenderPasses();
            }
            return true;
        }

        bool WriteEmissiveTint(RE::BSGeometry* a_geom, RE::BSLightingShaderProperty* a_prop,
                               const RE::NiColor& a_tint, bool a_write, Swapped& a_out,
                               bool a_repick = true) {
            auto* const ec = a_prop->emissiveColor;
            if (!ec) {
                return false;
            }

            a_out.kind             = Swapped::Kind::kEmissive;
            a_out.geom             = RE::NiPointer<RE::BSGeometry>(a_geom);
            a_out.prop             = a_prop;
            a_out.original         = nullptr;  // no material was touched, no ref taken
            a_out.flags            = a_prop->flags.underlying();
            a_out.origEmissive     = *ec;
            a_out.origEmissiveMult = a_prop->emissiveMult;

            if (a_write) {
                *ec = a_tint;
                a_prop->SetFlags(PF::kOwnEmit, true);
            }
            if (a_repick) {
                a_prop->DoClearRenderPasses();
            }
            return true;
        }

        [[nodiscard]] RE::NiColor EmissiveAt(const RE::NiColor& a_tint,
                                             const RE::NiColor& a_original) {
            const float tmax = std::max({ a_tint.red, a_tint.green, a_tint.blue });
            const float omax =
                std::max({ a_original.red, a_original.green, a_original.blue });
            if (tmax <= 0.0f) {
                return a_tint;
            }
            const float scale = omax > 0.0f ? omax : 1.0f;
            return RE::NiColor{ a_tint.red / tmax * scale, a_tint.green / tmax * scale,
                                a_tint.blue / tmax * scale };
        }

        DyeGate::TeardownAction RestoreOne(Swapped& a_s, const RE::NiAVObject* a_root,
                                           const RE::NiAVObject* a_rootFirst,
                                           std::size_t& a_cloned) {
            auto* const live = a_s.geom ? LightingPropOf(a_s.geom.get()) : nullptr;
            const bool attached =
                a_s.geom != nullptr &&
                ((a_root != nullptr && IsUnder(a_s.geom.get(), a_root)) ||
                 (a_rootFirst != nullptr && IsUnder(a_s.geom.get(), a_rootFirst)));
            const bool propStillOurs = live != nullptr && live == a_s.prop;

            if (a_s.kind == Swapped::Kind::kEmissive) {
                auto* const ec = a_s.prop ? a_s.prop->emissiveColor : nullptr;
                if (propStillOurs && attached && ec) {
                    *ec                  = a_s.origEmissive;
                    a_s.prop->emissiveMult = a_s.origEmissiveMult;
                    a_s.prop->SetFlags(
                        PF::kOwnEmit,
                        ((a_s.flags >> static_cast<std::uint32_t>(PF::kOwnEmit)) & 1ull) != 0);
                    a_s.prop->DoClearRenderPasses();
                    return DyeGate::TeardownAction::kRestore;
                }
                return DyeGate::TeardownAction::kReleaseOnly;
            }

            const auto action = DyeGate::ClassifyTeardown(
                propStillOurs, attached, a_s.original != nullptr);

            if (action == DyeGate::TeardownAction::kRestore) {
                a_s.prop->SetMaterial(a_s.original, false);
                if (a_s.prop->material != a_s.original) {
                    ++a_cloned;
                    auto* const got =
                        static_cast<RE::BSLightingShaderMaterialBase*>(a_s.prop->material);
                    auto* const gave =
                        static_cast<RE::BSLightingShaderMaterialBase*>(a_s.original);
                    if (got->diffuseTexture.get() != gave->diffuseTexture.get() ||
                        got->normalTexture.get() != gave->normalTexture.get()) {
                        const auto name = [](const RE::NiSourceTexture* a_t) {
                            return a_t ? a_t->name.c_str() : "<none>";
                        };
                        spdlog::warn(
                            "OutfitDye: the material cache swapped a restore (gave diffuse='{}' normal='{}', got "
                            "diffuse='{}' normal='{}'), so the original is re-interned",
                            name(gave->diffuseTexture.get()),
                            name(gave->normalTexture.get()),
                            name(got->diffuseTexture.get()),
                            name(got->normalTexture.get()));
                        a_s.prop->SetMaterial(a_s.original, true);
                    }
                }
                for (const auto f : kSwapFlags) {
                    a_s.prop->SetFlags(
                        f, ((a_s.flags >> static_cast<std::uint32_t>(f)) & 1ull) != 0);
                }
                a_s.prop->DoClearRenderPasses();
            }
            if (a_s.original) {
                a_s.original->DecRef();  // matches the IncRef in SwapToTintMaterial
                a_s.original = nullptr;
            }
            return action;
        }

        void ReportChainEnd(RE::FormID a_id, const RetryState& a_st) {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - a_st.started)
                                .count();

            if (DyeGate::DrainedWithoutWaiting(a_st.walksLeft, a_st.postsLeft)) {
                spdlog::warn(
                    "OutfitDye: actor {:08X} used all {} chain post(s) in {} ms with {} walk(s) never taken; {} "
                    "walk(s) ran and {} dyed slot(s) still wait for the next biped rebuild",
                             a_id, a_st.postsDone, ms, a_st.walksLeft, a_st.walksDone,
                             a_st.pending);
                return;
            }
            if (a_st.pending > 0) {
                spdlog::warn(
                    "OutfitDye: actor {:08X} still has {} dyed slot(s) with no partClone after {} walk(s) over {} ms, "
                    "so they stay undyed until the next biped rebuild",
                             a_id, a_st.pending, a_st.walksDone, ms);
                return;
            }
            spdlog::debug("OutfitDye: actor {:08X} chain finished, {} walk(s) across {} "
                          "post(s) over {} ms, nothing left waiting.",
                          a_id, a_st.walksDone, a_st.postsDone, ms);
        }

        void PostRepaintAttempt(RE::ActorHandle a_actor, RE::FormID a_id) {
            auto* const task = SKSE::GetTaskInterface();
            if (!task) {
                std::scoped_lock l(g_lock);
                g_retry.erase(a_id);  // never armed, so never leave the flag set
                return;
            }
            task->AddTask([a_actor, a_id] {
                using clock = std::chrono::steady_clock;

                // Decide before doing anything, under the lock, so two links
                // cannot both conclude that enough time has passed.
                bool        walk    = false;
                std::size_t pending = 0;
                {
                    std::scoped_lock l(g_lock);
                    auto&            st = g_retry[a_id];
                    const auto       now = clock::now();
                    const auto       gapMs =
                        std::chrono::duration_cast<std::chrono::milliseconds>(now - st.lastWalk)
                            .count();
                    walk = DyeGate::ShouldWalkNow(
                        gapMs >= static_cast<long long>(DyeGate::kRepaintGapMs), st.walksLeft);
                    if (walk) {
                        st.lastWalk = now;
                        --st.walksLeft;
                        ++st.walksDone;
                    }
                    if (st.postsLeft > 0) {
                        --st.postsLeft;
                    }
                    ++st.postsDone;
                    pending = st.pending;
                }

                if (!walk) {
                    bool again = false;
                    {
                        std::scoped_lock l(g_lock);
                        auto&            st = g_retry[a_id];
                        again = DyeGate::ShouldPostAgain(st.pending, st.walksLeft, st.postsLeft);
                        if (!again) {
                            ReportChainEnd(a_id, st);
                            g_retry.erase(a_id);
                        }
                    }
                    if (again) {
                        // Waited out in real time, not by posting again at once: the task queue runs a link posted from a link in
                        // the same drain, so the 256 posts were spent in under a millisecond, the gap never passed, and a slot
                        // whose 3D came a frame later was left undyed until the next biped rebuild
                        std::thread([a_actor, a_id] {
                            std::this_thread::sleep_for(std::chrono::milliseconds(DyeGate::kRepaintGapMs));
                            PostRepaintAttempt(a_actor, a_id);
                        }).detach();
                    } else if (auto ptr = a_actor.get(); ptr && ptr->IsPlayerRef()) {
                        Overlay1P::PaintPlayer(ptr.get());
                        Overlay1P::RefreshThirdPerson(ptr.get());
                        SkinApi::ReapplyBody(ptr.get());
                        OverlayReconcile::LogOverlayCensus(ptr.get());
                    }
                    return;
                }

                try {
                    auto             ptr   = a_actor.get();
                    RE::Actor* const actor = ptr.get();
                    if (actor) {
                        if (const auto outfit =
                                OutfitSession::GetSingleton().ActiveOutfitFor(actor)) {
                            pending = Repaint(actor, *outfit).pending;
                        }
                    }
                } catch (const std::exception& e) {
                    spdlog::error("OutfitDye: deferred repaint threw: {}", e.what());
                } catch (...) {
                    spdlog::error("OutfitDye: deferred repaint threw a non-standard exception.");
                }

                bool again = false;
                {
                    std::scoped_lock l(g_lock);
                    auto& st   = g_retry[a_id];
                    st.pending = pending;
                    again = DyeGate::ShouldPostAgain(pending, st.walksLeft, st.postsLeft);
                    if (!again) {
                        ReportChainEnd(a_id, st);
                        g_retry.erase(a_id);
                    }
                }

                if (again) {
                    PostRepaintAttempt(a_actor, a_id);
                } else if (auto ptr = a_actor.get(); ptr && ptr->IsPlayerRef()) {
                    Overlay1P::PaintPlayer(ptr.get());
                    Overlay1P::RefreshThirdPerson(ptr.get());
                    SkinApi::ReapplyBody(ptr.get());
                    OverlayReconcile::LogOverlayCensus(ptr.get());
                }
            });
        }
    }

    RE::BSLightingShaderProperty* CountableShapeProp(RE::BSGeometry* a_geom) {
        auto* const prop = LightingPropOf(a_geom);
        if (!prop || !prop->material) {
            return nullptr;
        }
        if (prop->material->GetType() != RE::BSShaderMaterial::Type::kLighting) {
            return nullptr;
        }
        return prop;
    }

    bool ShapeIsInvisible(RE::BSGeometry* a_geom, RE::BSLightingShaderProperty* a_prop) {
        auto* const mat = static_cast<RE::BSLightingShaderMaterialBase*>(a_prop->material);
        if (mat->materialAlpha > 0.0f) {
            return false;
        }
        auto* const alpha = a_geom->GetGeometryRuntimeData().alphaProperty.get();
        return alpha && (alpha->GetAlphaBlending() || alpha->GetAlphaTesting());
    }

    void PaintEyeTint(RE::Actor* a_actor, const HairTint& a_tint, const HairTint& a_sclera,
                      const HairTint& a_second, std::uint8_t a_blend,
                      std::vector<Swapped>& a_record, std::size_t& a_pending) {
        spdlog::debug("EyeDye: asked for iris={} sclera={} second={} blend={}",
                     a_tint.set ? fmt::format("{:02X}{:02X}{:02X}", a_tint.r, a_tint.g,
                                              a_tint.b)
                                : "off",
                     a_sclera.set ? fmt::format("{:02X}{:02X}{:02X}", a_sclera.r,
                                                a_sclera.g, a_sclera.b)
                                  : "off",
                     a_second.set ? fmt::format("{:02X}{:02X}{:02X}", a_second.r,
                                                a_second.g, a_second.b)
                                  : "off",
                     a_blend);
        if (!a_tint.set && !a_sclera.set) {
            spdlog::debug("EyeDye: no iris and no sclera colour on this outfit, so her own "
                         "eyes are left alone.");
            return;
        }
        auto* const base = a_actor ? a_actor->GetActorBase() : nullptr;
        if (!base) {
            return;
        }
        auto* const part =
            base->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kEyes);
        const char* const edid = part ? part->GetFormEditorID() : nullptr;
        if (!edid || !*edid) {
            spdlog::debug("EyeSpike: actor {:08X} has no current eyes head part, or it "
                         "carries no editor id, so there is no name to match.",
                         a_actor->GetFormID());
            return;
        }
        auto* const proc     = a_actor->GetActorRuntimeData().currentProcess;
        auto* const mid      = proc ? proc->middleHigh : nullptr;
        auto* const faceNode = mid ? mid->faceNodeSkinned : nullptr;
        if (!faceNode) {
            spdlog::debug("EyeSpike: actor {:08X} has no face node yet, so the eyes are not "
                         "built. Nothing to dye this pass.",
                         a_actor->GetFormID());
            return;
        }

        const auto& cfg = Settings::GetSingleton();

        bool         irisSet = a_tint.set;
        std::uint8_t rgb[3]{};
        if (irisSet) {
            rgb[0] = a_tint.r;
            rgb[1] = a_tint.g;
            rgb[2] = a_tint.b;
        }
        if (const auto& hex = cfg.eyeDyeSpikeHex;
            cfg.eyeDyeSpike && hex.size() == 6) {
            char*      end = nullptr;
            const auto v   = std::strtoul(hex.c_str(), &end, 16);
            if (end == hex.c_str() + 6) {
                irisSet = true;
                rgb[0] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
                rgb[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
                rgb[2] = static_cast<std::uint8_t>(v & 0xFFu);
            }
        }
        const RE::NiColor tint{ static_cast<float>(rgb[0]) / 255.0f,
                                static_cast<float>(rgb[1]) / 255.0f,
                                static_cast<float>(rgb[2]) / 255.0f };
        DyeTexture::MaskDye maskDye{ irisSet, a_sclera.set, a_sclera.r, a_sclera.g,
                                     a_sclera.b };
        std::uint8_t split[3]{};
        bool         splitSet = false;
        // The setting gates the paint and DyeGrid gates the control, and the two must not drift. bEyeAdvancedColour is
        // off by default, so an ordinary install dyes the iris and the white and nothing here runs
        if (a_second.set && !cfg.eyeAdvancedColour) {
            spdlog::debug(
                "EyeSplit: this outfit has a second eye colour but [Dye] bEyeAdvancedColour is off, so it isn't "
                "painted");
        }
        if (a_second.set && cfg.eyeAdvancedColour) {
            splitSet = true;
            split[0] = a_second.r;
            split[1] = a_second.g;
            split[2] = a_second.b;
        }
        if (splitSet && !irisSet) {
            spdlog::debug("EyeSplit: a second colour is set without an iris colour, so it's dropped");
            splitSet = false;
        }
        if (splitSet) {
            maskDye.splitSet = true;
            maskDye.r2       = split[0];
            maskDye.g2       = split[1];
            maskDye.b2       = split[2];
            if (maskDye.scleraSet) {
                spdlog::debug("EyeSplit: a second eye colour is set, so the sclera colour is dropped for this build");
                maskDye.scleraSet = false;
            }
            spdlog::debug(
                "EyeSplit: first colour {:02X}{:02X}{:02X} on the low-u half, second {:02X}{:02X}{:02X} on the high-u "
                "half",
                         rgb[0], rgb[1], rgb[2], split[0], split[1], split[2]);
        }

        bool found = false;
        RE::BSVisit::TraverseScenegraphGeometries(
            faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                if (!a_geom || a_geom->name != edid) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                found = true;
                auto* const prop = LightingPropOf(a_geom);
                if (!prop) {
                    spdlog::debug("EyeSpike: '{}' matched the eyes part but carries no "
                                 "lighting material, so there is no diffuse to replace.",
                                 edid);
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                if (const auto* const emissive = prop->emissiveColor;
                    prop->flags.any(RE::BSShaderProperty::EShaderPropertyFlag::kOwnEmit) &&
                    emissive && prop->emissiveMult > 0.0f &&
                    (emissive->red > 0.0f || emissive->green > 0.0f ||
                     emissive->blue > 0.0f)) {
                    if (a_sclera.set) {
                        spdlog::debug(
                            "EyeSpike: '{}' glows, so its material isn't touched and only the iris colour reaches the "
                            "emissive",
                                     edid);
                    }
                    if (!irisSet) {
                        return RE::BSVisit::BSVisitControl::kStop;
                    }
                    const auto want = EmissiveAt(tint, *emissive);
                    spdlog::debug(
                        "EyeSpike: '{}' glows ({:.2f},{:.2f},{:.2f}) at x{:.2f}, so the emissive is written "
                        "({:.2f},{:.2f},{:.2f}) and the material left alone",
                                 edid, emissive->red, emissive->green, emissive->blue,
                                 prop->emissiveMult, want.red, want.green, want.blue);
                    Swapped em;
                    if (WriteEmissiveTint(a_geom, prop, want, !cfg.eyeDyeNegativeControl, em,
                                          false)) {
                        a_record.push_back(std::move(em));
                    }
                    return RE::BSVisit::BSVisitControl::kStop;
                }

                Swapped s;
                bool    wait = false;
                spdlog::debug("EyeSpike: before '{}' {}", edid, MaterialReading::Describe(prop));
                const bool write = !cfg.eyeDyeNegativeControl;
                const bool ok = SwapToTintedDiffuse(a_geom, prop, tint, write, s, wait,
                                                    a_actor->GetHandle(),
                                                    DyeTexture::Ramp{}, DyeMaterial{}, 0,
                                                    255, false, cfg.eyeDyeCapPx,
                                                    DyeTexture::ResolveDyeBlend(
                                                        a_blend, DyeTexture::Blend::kOverlay),
                                                    !cfg.eyeDyeSkipRepick, true, maskDye);
                if (ok) {
                    spdlog::debug("EyeSpike: after  '{}' {}", edid, MaterialReading::Describe(prop));
                }
                if (ok) {
                    a_record.push_back(std::move(s));
                }
                if (wait) {
                    ++a_pending;
                }
                spdlog::debug("EyeSpike: '{}' on actor {:08X} rgb={:02X}{:02X}{:02X} -> {}{}{}",
                             edid, a_actor->GetFormID(), rgb[0], rgb[1], rgb[2],
                             ok ? "SWAPPED" : "not swapped",
                             wait ? " (waiting on the texture build)" : "",
                             write ? "" : " [NEGATIVE CONTROL: no texture written]");
                return RE::BSVisit::BSVisitControl::kStop;
            });

        if (!found) {
            spdlog::warn(
                "EyeSpike: the eyes part is '{}' but no geometry under actor {:08X}'s face node has that name, so the "
                "head doesn't follow the naming rule or isn't built yet",
                         edid, a_actor->GetFormID());
        }
    }

    std::mutex           g_flashLock;
    std::vector<Swapped> g_flash;          // guarded by g_flashLock
    RE::FormID           g_flashActor{ 0 };  // whose 3D the records hang off

    // Caller holds g_flashLock.
    void EndFlashLocked() {
        if (g_flash.empty()) {
            g_flashActor = 0;
            return;
        }
        RE::Actor* actor = nullptr;
        if (g_flashActor != 0) {
            actor = RE::TESForm::LookupByID<RE::Actor>(g_flashActor);
        }
        const auto* const root      = actor ? actor->Get3D(false) : nullptr;
        const auto* const rootFirst = actor ? actor->Get3D(true) : nullptr;

        std::size_t put = 0, stale = 0, cloned = 0;
        for (auto& s : g_flash) {
            if (RestoreOne(s, root, rootFirst, cloned) == DyeGate::TeardownAction::kRestore) {
                ++put;
            } else {
                ++stale;
            }
        }
        spdlog::debug("DyeFlash: put back {} shape(s), {} already stale.", put, stale);
        g_flash.clear();
        g_flashActor = 0;
    }

    std::mutex           g_requipLock;
    std::vector<Swapped> g_requip;           // guarded by g_requipLock
    RE::FormID           g_requipActor{ 0 };  // whose 3D the records hang off

    // Caller holds g_requipLock.
    void EndRequipLocked() {
        if (g_requip.empty()) {
            g_requipActor = 0;
            return;
        }
        // Looked up rather than stored, on EndFlashLocked's terms: a flourish
        // outlives many frames and the 3D under it is expected to be gone.
        RE::Actor* actor = nullptr;
        if (g_requipActor != 0) {
            actor = RE::TESForm::LookupByID<RE::Actor>(g_requipActor);
        }
        const auto* const root      = actor ? actor->Get3D(false) : nullptr;
        const auto* const rootFirst = actor ? actor->Get3D(true) : nullptr;

        std::size_t put = 0, stale = 0, cloned = 0;
        for (auto& s : g_requip) {
            if (RestoreOne(s, root, rootFirst, cloned) == DyeGate::TeardownAction::kRestore) {
                ++put;
            } else {
                ++stale;
            }
        }
        spdlog::debug("Requip: put back {} shape(s), {} already stale.", put, stale);
        g_requip.clear();
        g_requipActor = 0;
    }

    RE::NiAVObject* ScabbardFor(RE::NiAVObject* a_clone) {
        auto* const parent = a_clone ? a_clone->parent : nullptr;
        if (!parent) {
            return nullptr;
        }
        for (const auto& child : parent->GetChildren()) {
            auto* const node = child.get();
            if (node && !node->name.empty() &&
                std::string_view{ node->name.c_str() } == "Scb") {
                return node;
            }
        }
        return nullptr;
    }

    // The node a tile's geometry hangs off, for either dimension. Null is a
    // real answer: the slot is not worn, or its clone has not attached yet.
    RE::NiAVObject* FlashNodeFor(RE::BipedAnim* a_biped, const DyeFlash::Key& a_key) {
        if (!a_biped) {
            return nullptr;
        }
        if (a_key.target == DyeTarget::kArmour) {
            return a_key.slotBit < OS::kBitCount
                       ? a_biped->objects[a_key.slotBit].partClone.get()
                       : nullptr;
        }
        for (std::uint32_t slot = 0;
             slot < static_cast<std::uint32_t>(RE::BIPED_OBJECTS::kTotal); ++slot) {
            if (slot < OS::kBitCount && slot != OS::kBitShield) {
                continue;
            }
            const auto& obj = a_biped->objects[slot];
            const auto  cls = ClassOfWeaponForm(obj.item);
            if (!cls || *cls != a_key.weaponClass) {
                continue;
            }
            if (HandForBipedSlot(*cls, slot) != a_key.weaponHand) {
                continue;
            }
            return obj.partClone.get();
        }
        return nullptr;
    }

    RepaintResult Repaint(RE::Actor* a_actor, const Outfit& a_outfit) {
        if (!a_actor) {
            return {};
        }
        Restore(a_actor);

        auto* const biped = a_actor->GetBiped1(false).get();
        if (!biped) {
            std::scoped_lock l(g_lock);
            g_shapes.erase(a_actor->GetFormID());
            return {};
        }

        const std::uint32_t previewSkip =
            (a_actor == RE::PlayerCharacter::GetSingleton()) ? ApparelPreviewKnownSlots()
                                                            : std::uint32_t{ 0 };
        if (previewSkip != 0) {
            spdlog::info("OutfitDye: Apparel Preview owns slot(s) {:08X} on the player, so those "
                         "bits keep their own colours this walk.",
                         previewSkip);
        }

        const auto dyePreview = DyePreviewFor(a_actor);

        std::vector<Swapped>   record;
        std::vector<ShapeInfo> shapes;
        std::unordered_set<RE::BSLightingShaderProperty*> painted;
        // Taken once for the whole pass rather than per slot, so one arming
        // dumps one complete actor rather than one armour slot.
        const bool  dump       = g_passDump.exchange(false, std::memory_order_acq_rel);
        std::size_t seen       = 0;
        std::size_t written    = 0;
        std::size_t skipped    = 0;
        std::size_t shared     = 0;
        std::size_t candidates = 0;
        std::size_t pending    = 0;
        // Read once rather than per shape: the setting is a plain bool behind a
        // singleton and this walk visits every geometry on the actor.
        const bool  census     = Settings::GetSingleton().dyeCensus;
        Census      tally;
        const auto  spikeRung      = Settings::GetSingleton().EffectiveDyeRung();
        const bool  spikeExplicit  = Settings::GetSingleton().dyeSpikeRung != 0;
        const auto diffuseBlend =
            DyeTexture::BlendFromName(Settings::GetSingleton().dyeBlendName);
        const auto pbrBlend =
            DyeTexture::BlendFromName(Settings::GetSingleton().dyePbrBlendName);
        std::size_t spikeSame      = 0;
        std::size_t spikePbrSkipped = 0;
        std::size_t spikePbrDowngraded = 0;
        std::size_t spikePbrOnPbr = 0;
        std::size_t spikeNoEmissive  = 0;
        const bool  emissiveProbe = Settings::GetSingleton().dyeEmissiveProbe;
        std::unordered_map<const void*, std::size_t> emissiveOwners;

        struct WalkKey {
            DyeTarget      target{ DyeTarget::kArmour };
            std::uint32_t  slot{ 0 };                   // biped object, both kinds
            std::uint32_t  viaSlot{ 0 };                // kArmour: the group owner
            std::uintptr_t sourceId{ 0 };               // kArmour only
            WeaponClass    cls{ WeaponClass::Sword };   // kWeapon only
            WeaponHand     hand{ WeaponHand::Both };    // kWeapon only
            std::string    label;
            std::uint32_t  headSlot{ 0 };
            StyleRefKey    headPart;
            std::string    nameFilter;
            bool           snapshot{ true };
        };

        const auto logScabbards = [](RE::Actor* a_actor, RE::NiAVObject* a_clone,
                                     const std::string& a_label) {
            auto* const root = a_actor ? a_actor->Get3D(false) : nullptr;
            if (!root) {
                return;
            }
            const auto under = [](RE::NiAVObject* a_node, RE::NiAVObject* a_top) {
                for (auto* p = a_node; p; p = p->parent) {
                    if (p == a_top) {
                        return true;
                    }
                }
                return false;
            };
            int found = 0;
            RE::BSVisit::TraverseScenegraphObjects(
                root, [&](RE::NiAVObject* a_obj) -> RE::BSVisit::BSVisitControl {
                    if (!a_obj || a_obj->name.empty() ||
                        std::string_view{ a_obj->name.c_str() } != "Scb") {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    ++found;
                    auto* const parent = a_obj->parent;
                    auto* const gp     = parent ? parent->parent : nullptr;
                    spdlog::debug("SCABBARD: '{}' sees an Scb node under '{}' (its parent's "
                                 "parent is '{}'), underThisClone={}.",
                                 a_label,
                                 parent && parent->name.c_str() ? parent->name.c_str() : "?",
                                 gp && gp->name.c_str() ? gp->name.c_str() : "?",
                                 a_clone && under(a_obj, a_clone));
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            if (found == 0) {
                spdlog::debug("SCABBARD: '{}' found no Scb node anywhere on this actor's 3D.",
                             a_label);
            }
        };

        const auto paintNode = [&](RE::NiAVObject* a_node, const OS::SlotDye& a_dyeIn,
                                   const WalkKey& a_key,
                                   RE::NiAVObject* a_extraRoot = nullptr) {
            const OS::SlotDye a_dye = DyePreview::WithPreview(
                a_dyeIn, dyePreview, a_key.target, a_key.viaSlot, a_key.cls, a_key.hand);
            const bool previewHit = DyePreview::Hits(dyePreview, a_key.target, a_key.viaSlot,
                                                     a_key.cls, a_key.hand);
            const bool  paint      = a_dye.Any();
            std::size_t shapeIndex = 0;

            const auto visit =
                [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (!a_key.nameFilter.empty() &&
                        std::string_view{ a_geom->name.c_str() } != a_key.nameFilter) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const prop = CountableShapeProp(a_geom);
                    if (!prop) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    if (a_key.target == DyeTarget::kHeadPart && ShapeIsInvisible(a_geom, prop)) {
                        if (dump) {
                            spdlog::debug("DYEPASS: {} skips '{}': material alpha {:.3f} "
                                          "under an alpha property, so nothing it draws is "
                                          "visible and it gets no stripe",
                                          a_key.label, a_geom->name.c_str(),
                                          static_cast<RE::BSLightingShaderMaterialBase*>(
                                              prop->material)
                                              ->materialAlpha);
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }

                    const auto feature = prop->material->GetFeature();
                    using PFlag        = RE::BSShaderProperty::EShaderPropertyFlag;
                    const bool decal   = prop->flags.all(PFlag::kDecal, PFlag::kDynamicDecal);
                    const bool blood   = decal;
                    const bool dyeable = !blood && IsDyeableFeature(feature);
                    const auto index   = shapeIndex++;
                    ++seen;
                    if (census && a_key.snapshot) {
                        CensusShape(tally, a_geom, prop, feature, a_key.slot);
                    }
                    if (emissiveProbe) {
                        const auto* const ec = prop->emissiveColor;
                        ++emissiveOwners[static_cast<const void*>(ec)];
                        spdlog::debug("DyeEmissive: {} '{}' ptr=0x{:X} mult={:.3f} ownEmit={} "
                                     "rgb={}",
                                     a_key.label, a_geom->name.c_str(),
                                     reinterpret_cast<std::uintptr_t>(ec), prop->emissiveMult,
                                     prop->flags.any(
                                         RE::BSShaderProperty::EShaderPropertyFlag::kOwnEmit),
                                     ec ? fmt::format("({:.3f},{:.3f},{:.3f})", ec->red,
                                                      ec->green, ec->blue)
                                        : std::string{ "null" });
                    }
                    if (a_key.snapshot) {
                        auto reason = blood ? DyeSkipReason::kDecal
                                            : SkipReasonFor(feature);
                        if (a_key.target == DyeTarget::kHeadPart &&
                            reason == DyeSkipReason::kHair) {
                            reason = DyeSkipReason::kHairOwnColour;
                        }
                        shapes.push_back(
                            ShapeInfo{ a_key.target, a_key.cls, a_key.hand,
                                       a_key.target == DyeTarget::kArmour ? a_key.slot : 0u,
                                       a_key.headSlot, a_key.headPart,
                                       index, ReadableShapeName(a_geom->name.c_str()),
                                       dyeable, reason,
                                       feature == RE::BSShaderMaterial::Feature::kEnvironmentMap,
                                       a_key.target == DyeTarget::kArmour ? a_key.sourceId
                                                                          : std::uintptr_t{ 0 } });
                    }
                    if (dump) {
                        const auto  chId = ChannelForShapeIndex(index);
                        const auto& dch  = a_dye.channels[static_cast<std::size_t>(chId)];
                        spdlog::debug("DYEPASS: {} via {} idx {} chan {} feature {} "
                                      "blood={} dyeable={} slotDyed={} chanSet={} "
                                      "rgb={:02X}{:02X}{:02X} name='{}'",
                                      a_key.label, a_key.viaSlot, index,
                                      static_cast<int>(chId), FeatureName(feature), blood,
                                      dyeable, paint, dch.set, dch.r, dch.g, dch.b,
                                      a_geom->name.c_str());
                    }
                    if (!paint) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    if (!dyeable) {
                        ++skipped;
                        spdlog::debug("OutfitDye: skip '{}' on {}, feature {}",
                                      a_geom->name.c_str(), a_key.label, FeatureName(feature));
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }

                    const auto  channel = ChannelForShapeIndex(index);
                    const auto& ch = a_dye.channels[static_cast<std::size_t>(channel)];
                    if (!ch.set) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    if (!painted.insert(prop).second) {
                        ++shared;
                        spdlog::debug("OutfitDye: '{}' on {} shares a property already "
                                      "dyed by a lower slot; leaving it alone.",
                                      a_geom->name.c_str(), a_key.label);
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    ++candidates;

                    Swapped s;
                    const auto tint =
                        RE::NiColor{ ApplyDyeStrength(ch.r, ch.strength) * kTintScale,
                                     ApplyDyeStrength(ch.g, ch.strength) * kTintScale,
                                     ApplyDyeStrength(ch.b, ch.strength) * kTintScale };
                    const auto fin = EffectiveMaterial(ch, false);
                    DyeTexture::Ramp ramp{};
                    ramp.mode      = ch.mode;
                    ramp.secondSet = ch.secondSet;
                    ramp.gloss     = fin.glossSet ? fin.gloss : std::uint8_t{ 128 };
                    ramp.cut       = ch.cut;  // where metal starts, the piece's own byte
                    if (ch.secondSet) {
                        ramp.r2 = ApplyDyeStrength(
                            DyeRamp::NarrowStopByte(ch.r, ch.r2, ch.strength), ch.strength);
                        ramp.g2 = ApplyDyeStrength(
                            DyeRamp::NarrowStopByte(ch.g, ch.g2, ch.strength), ch.strength);
                        ramp.b2 = ApplyDyeStrength(
                            DyeRamp::NarrowStopByte(ch.b, ch.b2, ch.strength), ch.strength);
                    } else {
                        ramp.r2 = ApplyDyeStrength(ch.r, ch.strength);
                        ramp.g2 = ApplyDyeStrength(ch.g, ch.strength);
                        ramp.b2 = ApplyDyeStrength(ch.b, ch.strength);
                    }
                    bool       ok   = false;
                    if (spikeRung != 0) {
                        const bool pbrShape = prop->flags.any(
                            RE::BSShaderProperty::EShaderPropertyFlag::kVertexLighting);
                        const bool pbrOnPbrPath =
                            pbrShape && !spikeExplicit && spikeRung >= 5 &&
                            Settings::GetSingleton().dyePbrOnPbrPath;
                        if (pbrShape && pbrOnPbrPath) {
                            ++spikePbrOnPbr;
                            spdlog::debug(
                                "DyeSpike: '{}' on {} is True PBR, so it's dyed on the PBR path through blend '{}'",
                                         a_geom->name.c_str(), a_key.label,
                                         DyeTexture::BlendName(
                                             DyeTexture::ResolveDyeBlend(ch.blend, pbrBlend)));
                        }
                        if (pbrShape && !pbrOnPbrPath) {
                            if (spikeExplicit) {
                                ++spikePbrSkipped;
                                spdlog::debug("DyeSpike: '{}' on {} is True PBR, so rung {} refuses it",
                                             a_geom->name.c_str(), a_key.label, spikeRung);
                                painted.erase(prop);
                                return RE::BSVisit::BSVisitControl::kContinue;
                            }
                            ++spikePbrDowngraded;
                            spdlog::debug(
                                "DyeSpike: '{}' on {} is True PBR, so keep-shine dyes it with the classic material "
                                "swap until the dye is removed",
                                         a_geom->name.c_str(), a_key.label);
                            ok = SwapToTintMaterial(a_geom, prop, tint, s);
                        } else if (spikeRung >= 5) {
                            bool wait = false;
                            ok = SwapToTintedDiffuse(a_geom, prop, tint, spikeRung == 5, s,
                                                     wait,
                                                     a_actor ? a_actor->GetHandle()
                                                             : RE::ActorHandle{},
                                                     ramp, fin, ch.flake, ch.strength,
                                                     previewHit &&
                                                         static_cast<std::size_t>(channel) ==
                                                             dyePreview.key.channel,
                                                     0,
                                                     DyeTexture::ResolveDyeBlend(
                                                         ch.blend,
                                                         pbrShape ? pbrBlend : diffuseBlend));
                            if (wait) {
                                ++pending;
                                spdlog::debug("DyeSpike: rung 3 waiting on a texture for '{}' "
                                             "on {} rgb={:02X}{:02X}{:02X} strength={} "
                                             "(diffuse {})",
                                             a_geom->name.c_str(), a_key.label, ch.r, ch.g,
                                             ch.b, ch.strength,
                                             ok ? "already swapped" : "not yet");
                            }
                            if (ok) {
                                ++spikeSame;
                                spdlog::debug("DyeSpike: rung 3 {} '{}' on {}, feature {} kept, "
                                             "rgb={:02X}{:02X}{:02X} strength={}",
                                             spikeRung == 5 ? "re-diffused"
                                                            : "cloned (control, no write)",
                                             a_geom->name.c_str(), a_key.label,
                                             FeatureName(feature), ch.r, ch.g, ch.b,
                                             ch.strength);
                            }
                        } else if (spikeRung <= 2) {
                            ok = SwapToSameFeatureTint(a_geom, prop, tint, spikeRung == 1, s);
                            if (ok) {
                                ++spikeSame;
                                spdlog::debug(
                                    "DyeSpike: rung 1 {} '{}' on {}, feature {} kept",
                                    spikeRung == 1 ? "tinted" : "cloned (control, no write)",
                                    a_geom->name.c_str(), a_key.label, FeatureName(feature));
                            }
                        } else {
                            ok = WriteEmissiveTint(a_geom, prop, tint, spikeRung == 3, s);
                            if (ok) {
                                ++spikeSame;
                                spdlog::debug("DyeSpike: rung 2 {} '{}' on {}, feature {} "
                                             "untouched",
                                             spikeRung == 3 ? "emissive-tinted"
                                                            : "recorded (control, no write)",
                                             a_geom->name.c_str(), a_key.label,
                                             FeatureName(feature));
                            } else {
                                ++spikeNoEmissive;
                            }
                        }
                    } else {
                        ok = SwapToTintMaterial(a_geom, prop, tint, s);
                    }
                    if (!ok) {
                        painted.erase(prop);
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    record.push_back(std::move(s));
                    ++written;
                    if (dump) {
                        spdlog::debug("DYEPASS:   -> wrote {} idx {} '{}'", a_key.label, index,
                                      a_geom->name.c_str());
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                };

            RE::BSVisit::TraverseScenegraphGeometries(a_node, visit);
            if (a_extraRoot) {
                RE::BSVisit::TraverseScenegraphGeometries(a_extraRoot, visit);
            }
        };

        const auto walkBiped = [&](RE::BipedAnim* a_biped, bool a_snapshot) {
        std::array<std::uintptr_t, OS::kBitCount> sources{};
        for (std::uint32_t bit = 0; bit < OS::kBitCount; ++bit) {
            sources[bit] = reinterpret_cast<std::uintptr_t>(a_biped->objects[bit].part);
        }
        const auto owners = OS::DyeCloneOwnersFrom(sources);

        for (std::uint32_t bit = 0; bit < OS::kBitCount; ++bit) {
            if ((previewSkip & (std::uint32_t{ 1 } << bit)) != 0) {
                continue;
            }
            const auto& obj  = a_biped->objects[bit];
            auto* const node = obj.partClone.get();
            const auto dye = OS::ResolvedSlotDye(a_outfit, owners, bit);
            const bool paint = dye.Any();

            if (DyeGate::ClassifySlot(paint, node != nullptr,
                                      obj.addon != nullptr || obj.part != nullptr,
                                      OccupantIsForeign(bit, obj.item),
                                      owners[bit] == bit) ==
                DyeGate::SlotPaintState::kForeignOccupant) {
                const auto reason = ForeignReasonFor(obj.item);
                if (a_snapshot && ForeignOccupantEarnsATile(reason)) {
                    shapes.push_back(ShapeInfo{ DyeTarget::kArmour, WeaponClass::Sword,
                                                WeaponHand::Both, bit, 0u, StyleRefKey{},
                                                0, std::string{},
                                                false, reason, false });
                }
                spdlog::debug("OutfitDye: slot {} holds something that is not armour, so its "
                              "dye is not painted and no clone is waited for. tile={}",
                              bit, ForeignOccupantEarnsATile(reason));
                continue;
            }

            if (!node) {
                if (a_snapshot &&
                    DyeGate::ClassifySlot(paint, false,
                                          obj.addon != nullptr || obj.part != nullptr,
                                          false, owners[bit] == bit) ==
                    DyeGate::SlotPaintState::kClonePending) {
                    ++pending;
                    spdlog::debug("OutfitDye: slot {} is dyed and its geometry is staged, but "
                                  "the partClone has not been attached yet.",
                                  bit);
                }
                continue;
            }

            WalkKey key;
            key.target   = DyeTarget::kArmour;
            key.slot     = bit;
            key.viaSlot  = owners[bit];
            key.sourceId = sources[bit];
            key.label    = std::string{ a_snapshot ? "" : "fp " } + "slot " + std::to_string(bit);
            key.snapshot = a_snapshot;
            paintNode(node, dye, key);
        }

        for (std::uint32_t slot = 0; slot < static_cast<std::uint32_t>(
                                                RE::BIPED_OBJECTS::kTotal); ++slot) {
            if (slot < OS::kBitCount && slot != OS::kBitShield) {
                continue;
            }
            if (slot < OS::kBitCount && (previewSkip & (std::uint32_t{ 1 } << slot)) != 0) {
                continue;
            }
            const auto& obj = a_biped->objects[slot];
            const auto  cls = ClassOfWeaponForm(obj.item);
            if (!cls) {
                continue;  // empty, or something this mod does not style
            }
            const auto hand = HandForBipedSlot(*cls, slot);
            const auto dye  = a_outfit.ResolvedWeaponDyeFor(*cls, hand);

            auto* const node = obj.partClone.get();
            if (!node) {
                if (a_snapshot &&
                    DyeGate::ClassifySlot(dye.Any(), false,
                                          obj.addon != nullptr || obj.part != nullptr,
                                          false, true) ==
                    DyeGate::SlotPaintState::kClonePending) {
                    ++pending;
                    spdlog::debug("OutfitDye: weapon slot {} is dyed and its geometry is "
                                  "staged, but the partClone has not been attached yet.",
                                  slot);
                }
                continue;
            }

            WalkKey key;
            key.target  = DyeTarget::kWeapon;
            key.slot    = slot;
            key.viaSlot = slot;  // no grouping: a weapon is always its own owner
            key.cls     = *cls;
            key.hand    = hand;
            key.label   = std::string{ a_snapshot ? "" : "fp " } + "weapon " +
                        ClassJsonName(*cls) + "/" + HandJsonName(hand) + " (biped " +
                        std::to_string(slot) + ")";
            key.snapshot = a_snapshot;
            auto* const scabbard = ScabbardFor(node);
            paintNode(node, dye, key, scabbard);
            if (dump && a_snapshot) {
                logScabbards(a_actor, node, key.label);
                spdlog::debug("SCABBARD: '{}' resolved its own scabbard through the clone's "
                             "parent '{}': {}.",
                             key.label,
                             node->parent && node->parent->name.c_str() ? node->parent->name.c_str()
                                                                        : "?",
                             scabbard ? "found, and it is painted as a shape of this weapon"
                                      : "none, which is right for a drawn weapon or a "
                                        "weapon that has no scabbard");
            }
        }
        };  // walkBiped

        walkBiped(biped, true);

        if (auto* const fpBiped = a_actor->GetBiped1(true).get();
            DyeGate::ShouldWalkSecondBiped(biped, fpBiped)) {
            walkBiped(fpBiped, false);
        }

        {
            auto* const npcBase = a_actor->GetActorBase();
            auto* const proc    = a_actor->GetActorRuntimeData().currentProcess;
            auto* const mid     = proc ? proc->middleHigh : nullptr;
            auto* const faceNode = mid ? mid->faceNodeSkinned : nullptr;
            if (npcBase && faceNode) {
                std::size_t headParts = 0;
                std::size_t headDyed  = 0;
                std::size_t ownRoots  = 0;
                // a_root null: the engine-named geometry under the face node, by
                // exact name. a_root set: one of our roots, walked whole.
                const auto walkPart = [&](std::uint32_t a_slot, RE::BGSHeadPart* a_part,
                                          RE::NiAVObject* a_root) {
                    if (!a_part) {
                        return;
                    }
                    const char* const edid = a_part->GetFormEditorID();
                    if (!edid || !*edid) {
                        return;  // no name, so the engine's stamp cannot be matched
                    }
                    StyleRefKey ref;
                    if (!StyleRef::Make(a_part, ref)) {
                        ref = StyleRefKey{};
                    }
                    ++headParts;
                    WalkKey key;
                    key.target     = DyeTarget::kHeadPart;
                    key.headSlot   = a_slot;
                    key.headPart   = ref;
                    key.nameFilter = a_root ? std::string{} : std::string{ edid };
                    key.label      = fmt::format("head part {} '{}'{}", a_slot, edid,
                                                 a_root ? " (ours)" : "");
                    key.snapshot   = true;
                    const auto& dye = a_outfit.HeadPartDyeFor(a_slot, ref);
                    if (dye.Any()) {
                        ++headDyed;
                    }
                    paintNode(a_root ? a_root : static_cast<RE::NiAVObject*>(faceNode), dye,
                              key);
                };
                const auto walkSlot = [&](std::uint32_t a_slot) {
                    auto* const part = npcBase->GetCurrentHeadPartByType(
                        static_cast<RE::BGSHeadPart::HeadPartType>(a_slot));
                    if (!part) {
                        return;
                    }
                    walkPart(a_slot, part, nullptr);
                    for (auto* const extra : part->extraParts) {
                        walkPart(a_slot, extra, nullptr);
                    }
                };
                const auto hairSlot =
                    static_cast<std::uint32_t>(RE::BGSHeadPart::HeadPartType::kHair);
                auto* const ours = a_actor->IsPlayerRef()
                                       ? nullptr
                                       : NpcHair::AppliedTo(a_actor, HeadPart::Kind::kHair);
                if (ours) {
                    const auto partNamed = [&](std::string_view a_edid) -> RE::BGSHeadPart* {
                        const auto wears = [&](RE::BGSHeadPart* a_p) {
                            const char* const id = a_p ? a_p->GetFormEditorID() : nullptr;
                            return id && a_edid == id;
                        };
                        if (wears(ours)) {
                            return ours;
                        }
                        for (auto* const extra : ours->extraParts) {
                            if (wears(extra)) {
                                return extra;
                            }
                        }
                        return nullptr;
                    };
                    for (const auto& name :
                         NpcHair::AttachedRootNames(a_actor, HeadPart::Kind::kHair)) {
                        const auto  edid = NpcHairNames::EdidOfOwnRoot(name);
                        auto* const part = edid ? partNamed(*edid) : nullptr;
                        auto* const root =
                            faceNode->GetObjectByName(RE::BSFixedString(name.c_str()));
                        if (!part || !root) {
                            spdlog::debug("HeadDye: actor {:08X} recorded root '{}' is not "
                                          "walked: {}.",
                                          a_actor->GetFormID(), name,
                                          !part ? "no part of the style wears that name"
                                                : "it is not under her face node");
                            continue;
                        }
                        ++ownRoots;
                        walkPart(hairSlot, part, root);
                    }
                } else {
                    walkSlot(hairSlot);
                }
                for (const auto& found : HeadPart::DiscoveredSlots()) {
                    walkSlot(found.type);
                }
                spdlog::debug("HeadDye: actor {:08X} walked {} head part(s) on {} slot(s), {} "
                             "of them carrying a colour this outfit set{}.",
                             a_actor->GetFormID(), headParts,
                             1 + HeadPart::DiscoveredSlots().size(), headDyed,
                             ownRoots ? fmt::format(", {} through Fitting Room's own hair "
                                                    "root(s)",
                                                    ownRoots)
                                      : std::string{});
            } else {
                spdlog::debug("HeadDye: actor {:08X} has no face node or no base yet, so no "
                              "head part can be dyed this pass.",
                              a_actor->GetFormID());
            }
        }

        if (census) {
            std::string features;
            for (std::size_t f = 0; f < tally.byFeature.size(); ++f) {
                if (tally.byFeature[f] == 0) {
                    continue;
                }
                if (!features.empty()) {
                    features += ", ";
                }
                features += fmt::format(
                    "{}={}", FeatureName(static_cast<RE::BSShaderMaterial::Feature>(f)),
                    tally.byFeature[f]);
            }
            spdlog::debug(
                "DyeCensus: actor {:08X}, {} shape(s). pbr={} specular={} vertexColours={} dynamicTriShape={}. "
                "Features: {}",
                         a_actor->GetFormID(), tally.shapes, tally.pbr, tally.specular,
                         tally.vertexColours, tally.dynamic,
                         features.empty() ? "none" : features);
            if (tally.vertexPos == tally.shapes) {
                spdlog::debug("DyeCensus: control passed, vertexDesc read live on {} of {} "
                             "shape(s) (VF_VERTEX). The vertexColours count above is real.",
                             tally.vertexPos, tally.shapes);
            } else {
                spdlog::warn(
                    "DyeCensus: VF_VERTEX read on only {} of {} shape(s), so the vertexDesc read is wrong and the "
                    "vertexColours count is meaningless",
                             tally.vertexPos, tally.shapes);
            }
        }

        PaintEyeTint(a_actor, a_outfit.eyeTint, a_outfit.scleraTint, a_outfit.eyeTint2,
                     a_outfit.eyeBlend, record, pending);

        const auto id = a_actor->GetFormID();
        {
            std::scoped_lock l(g_lock);
            g_shapes[id] = std::move(shapes);
            if (record.empty()) {
                g_swapped.erase(id);
            } else {
                g_swapped[id] = std::move(record);
            }
        }

        if (emissiveProbe) {
            std::size_t distinct = 0, sharedEmissive = 0, nulls = 0, maxOwners = 0;
            for (const auto& [ptr, owners] : emissiveOwners) {
                if (!ptr) {
                    nulls = owners;
                    continue;
                }
                ++distinct;
                maxOwners = std::max(maxOwners, owners);
                if (owners > 1) {
                    ++sharedEmissive;
                }
            }
            spdlog::debug(
                "DyeEmissive: actor {:08X}: {} allocation(s), {} shared, busiest holds {}, {} shape(s) with a null "
                "emissiveColor",
                         a_actor->GetFormID(), distinct, sharedEmissive, maxOwners, nulls);
        }
        if (spikeRung != 0) {
            const int  rung    = spikeRung >= 5 ? 3 : (spikeRung <= 2 ? 1 : 2);
            const bool writing = (spikeRung % 2) != 0;
            const char* did    = rung == 3   ? "re-diffused through a baked texture, feature kept"
                                 : rung == 1 ? "cloned at their own feature"
                                             : "tinted through the property, material untouched";
            spdlog::debug(
                "DyeSpike: rung {} mode {} ({}), {} shape(s) {}, {} True PBR on the PBR path, {} swapped classic, {} "
                "refused, {} with no emissiveColor, on actor {:08X}",
                         rung, spikeRung,
                         writing ? "writing the tint" : "NEGATIVE CONTROL", spikeSame, did,
                         spikePbrOnPbr, spikePbrDowngraded, spikePbrSkipped, spikeNoEmissive,
                         a_actor->GetFormID());
        }
        spdlog::debug("OutfitDye: actor {:08X} wrote {} tint material(s) across {} "
                      "shape(s), {} skipped on feature, {} shared with a dyed slot, {} slot(s) "
                      "still waiting for their 3D",
                      id, written, seen, skipped, shared, pending);
        if (candidates > 0 && written == 0 && pending == 0) {
            spdlog::warn(
                "OutfitDye: {} shape(s) on actor {:08X} passed the dye filter but no material was written on rung {}, "
                "so no dye appears",
                         candidates, id, spikeRung);
        }
        return RepaintResult{ written, pending };
    }

    void QueueRepaint(RE::ActorHandle a_actor) {
        auto             ptr   = a_actor.get();
        RE::Actor* const actor = ptr.get();
        if (!actor) {
            return;
        }
        const auto id = actor->GetFormID();
        {
            std::scoped_lock l(g_lock);
            RetryState fresh;
            fresh.walksLeft = DyeGate::kRepaintAttempts;
            fresh.postsLeft = DyeGate::kRepaintPosts;
            fresh.started   = std::chrono::steady_clock::now();
            if (!g_retry.insert_or_assign(id, fresh).second) {
                return;
            }
        }
        PostRepaintAttempt(a_actor, id);
    }

    void EndFlash() {
        std::scoped_lock l(g_flashLock);
        EndFlashLocked();
    }

    void PulseFlash(float a_mult) {
        std::scoped_lock l(g_flashLock);
        if (g_flash.empty()) {
            return;
        }
        for (auto& s : g_flash) {
            auto* const live = s.geom ? LightingPropOf(s.geom.get()) : nullptr;
            if (!live || live != s.prop) {
                continue;
            }
            s.prop->emissiveMult = a_mult;
            s.prop->DoClearRenderPasses();
        }
    }

    bool FlashActive() {
        std::scoped_lock l(g_flashLock);
        return !g_flash.empty();
    }

    // ---- the requip transition, public half -------------------------------

    std::size_t ArmRequip(RE::Actor* a_actor, std::uint32_t a_slotMask, bool a_logEmpty) {
        EndFlash();

        std::scoped_lock l(g_requipLock);
        EndRequipLocked();

        if (!a_actor || a_slotMask == 0) {
            return 0;
        }
        auto* const biped = a_actor->GetBiped1(false).get();
        if (!biped) {
            return 0;
        }

        std::unordered_set<RE::BSGeometry*> seen;
        std::size_t                         armed = 0;
        std::size_t refusedCharacter = 0;
        std::size_t refusedNoEmissive = 0;
        std::size_t neededOwnEmit = 0;

        for (std::uint32_t bit = 0; bit < OS::kBitCount; ++bit) {
            if ((a_slotMask & (1u << bit)) == 0) {
                continue;
            }
            auto* const node = biped->objects[bit].partClone.get();
            if (!node) {
                continue;
            }
            RE::BSVisit::TraverseScenegraphGeometries(
                node, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    auto* const prop = CountableShapeProp(a_geom);
                    if (!prop || !seen.insert(a_geom).second) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    // Skin is worn in these same slots and must not be lit
                    if (!RequipDiff::RequipMayPaint(SkipReasonFor(prop->material->GetFeature()))) {
                        ++refusedCharacter;
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const ec = prop->emissiveColor;
                    if (!ec) {
                        ++refusedNoEmissive;
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    Swapped rec{};
                    rec.kind             = Swapped::Kind::kEmissive;
                    rec.geom             = RE::NiPointer<RE::BSGeometry>(a_geom);
                    rec.prop             = prop;
                    rec.flags            = prop->flags.underlying();
                    rec.origEmissive     = *ec;
                    rec.origEmissiveMult = prop->emissiveMult;
                    if (!prop->flags.any(
                            RE::BSShaderProperty::EShaderPropertyFlag::kOwnEmit)) {
                        ++neededOwnEmit;
                    }
                    g_requip.push_back(std::move(rec));
                    ++armed;
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
        }

        if (armed == 0) {
            if (!a_logEmpty) {
                return 0;
            }
            spdlog::debug("Requip: armed nothing over mask {:#010x}; {} refused as character, "
                         "{} had no emissive colour.",
                         a_slotMask, refusedCharacter, refusedNoEmissive);
            return 0;
        }
        g_requipActor = a_actor->GetFormID();
        spdlog::debug(
            "Requip: armed {} shape(s) over mask {:#010x}; {} refused as character, {} with no emissive colour, {} "
            "needed kOwnEmit",
                     armed, a_slotMask, refusedCharacter, refusedNoEmissive, neededOwnEmit);
        return armed;
    }

    std::vector<RE::NiAVObject*> RequipSlotNodes(RE::Actor* a_actor, std::uint32_t a_slotMask) {
        std::vector<RE::NiAVObject*> nodes;
        if (!a_actor || a_slotMask == 0) {
            return nodes;
        }
        // Third person only, on ArmRequip's and FlashChannel's terms.
        auto* const biped = a_actor->GetBiped1(false).get();
        if (!biped) {
            return nodes;
        }
        for (std::uint32_t bit = 0; bit < OS::kBitCount; ++bit) {
            if ((a_slotMask & (1u << bit)) == 0) {
                continue;
            }
            auto* const node = biped->objects[bit].partClone.get();
            if (!node) {
                continue;
            }
            if (std::find(nodes.begin(), nodes.end(), node) != nodes.end()) {
                continue;
            }
            nodes.push_back(node);
        }
        return nodes;
    }

    void PulseRequip(float a_mix, const RE::NiColor& a_peakColour) {
        std::scoped_lock l(g_requipLock);
        if (g_requip.empty()) {
            return;
        }
        const float mix = a_mix < 0.0f ? 0.0f : (a_mix > 1.0f ? 1.0f : a_mix);
        const float keep = 1.0f - mix;
        for (auto& s : g_requip) {
            auto* const live = s.geom ? LightingPropOf(s.geom.get()) : nullptr;
            if (!live || live != s.prop) {
                continue;
            }
            auto* const ec = s.prop->emissiveColor;
            if (!ec) {
                continue;
            }
            ec->red   = s.origEmissive.red * keep + a_peakColour.red * mix;
            ec->green = s.origEmissive.green * keep + a_peakColour.green * mix;
            ec->blue  = s.origEmissive.blue * keep + a_peakColour.blue * mix;
            s.prop->emissiveMult =
                s.origEmissiveMult * keep + RequipFlourish::kPeakEmissiveMult * mix;
            s.prop->SetFlags(PF::kOwnEmit, true);
            s.prop->DoClearRenderPasses();
        }
    }

    void EndRequip() {
        std::scoped_lock l(g_requipLock);
        EndRequipLocked();
    }

    bool RequipActive() {
        std::scoped_lock l(g_requipLock);
        return !g_requip.empty();
    }

    std::size_t RequipLiveShapes() {
        std::scoped_lock l(g_requipLock);
        RE::Actor* actor = nullptr;
        if (g_requipActor != 0) {
            actor = RE::TESForm::LookupByID<RE::Actor>(g_requipActor);
        }
        const auto* const root      = actor ? actor->Get3D(false) : nullptr;
        const auto* const rootFirst = actor ? actor->Get3D(true) : nullptr;

        std::size_t live = 0;
        for (auto& s : g_requip) {
            auto* const p = s.geom ? LightingPropOf(s.geom.get()) : nullptr;
            if (!p || p != s.prop) {
                continue;
            }
            // Under either root, per RestoreOne: the two are separate scenes and
            // a geometry is in one of them or in neither.
            const bool attached =
                (root != nullptr && IsUnder(s.geom.get(), root)) ||
                (rootFirst != nullptr && IsUnder(s.geom.get(), rootFirst));
            if (attached) {
                ++live;
            }
        }
        return live;
    }

    std::size_t FlashChannel(RE::Actor* a_actor, const DyeFlash::Key& a_key) {
        std::scoped_lock l(g_flashLock);
        EndFlashLocked();

        if (!a_actor) {
            return 0;
        }
        auto* const biped = a_actor->GetBiped1(false).get();
        auto* const node  = FlashNodeFor(biped, a_key);
        if (!node) {
            return 0;
        }

        std::size_t shapeIndex = 0;
        std::size_t lit        = 0;
        const auto  visit =
            [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                auto* const prop = CountableShapeProp(a_geom);
                if (!prop) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto index = shapeIndex++;
                if (static_cast<std::size_t>(ChannelForShapeIndex(index)) != a_key.channel) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto* const ec = prop->emissiveColor;
                if (!ec) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }

                Swapped rec;
                rec.kind             = Swapped::Kind::kEmissive;
                rec.geom             = RE::NiPointer<RE::BSGeometry>(a_geom);
                rec.prop             = prop;
                rec.original         = nullptr;  // no material touched, no ref taken
                rec.flags            = prop->flags.underlying();
                rec.origEmissive     = *ec;
                rec.origEmissiveMult = prop->emissiveMult;
                g_flash.push_back(std::move(rec));

                ec->red   = 1.0f;
                ec->green = 1.0f;
                ec->blue  = 1.0f;
                prop->emissiveMult = DyeFlash::kLitEmissiveMult;
                prop->SetFlags(PF::kOwnEmit, true);
                prop->DoClearRenderPasses();
                ++lit;
                return RE::BSVisit::BSVisitControl::kContinue;
            };

        RE::BSVisit::TraverseScenegraphGeometries(node, visit);
        if (a_key.target == DyeTarget::kWeapon) {
            if (auto* const scabbard = ScabbardFor(node)) {
                RE::BSVisit::TraverseScenegraphGeometries(scabbard, visit);
            }
        }

        if (lit == 0) {
            g_flashActor = 0;
            return 0;
        }
        g_flashActor = a_actor->GetFormID();
        spdlog::debug("DyeFlash: lit {} shape(s) for channel {} on {} {}.", lit,
                     a_key.channel,
                     a_key.target == DyeTarget::kArmour ? "armour slot" : "weapon slot",
                     a_key.slotBit);
        return lit;
    }

    std::size_t FlashObjectLocked(RE::Actor* a_actor, RE::NiAVObject* a_node,
                                  const char* a_label) {
        if (!a_actor || !a_node) {
            return 0;
        }
        std::size_t lit        = 0;
        std::size_t walked     = 0;
        std::size_t noProp     = 0;
        std::size_t noEmissive = 0;
        const auto  visit = [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
            ++walked;
            auto* const prop = CountableShapeProp(a_geom);
            if (!prop) {
                ++noProp;
                return RE::BSVisit::BSVisitControl::kContinue;
            }
            auto* const ec = prop->emissiveColor;
            if (!ec) {
                ++noEmissive;
                return RE::BSVisit::BSVisitControl::kContinue;
            }

            Swapped rec;
            rec.kind             = Swapped::Kind::kEmissive;
            rec.geom             = RE::NiPointer<RE::BSGeometry>(a_geom);
            rec.prop             = prop;
            rec.original         = nullptr;
            rec.flags            = prop->flags.underlying();
            rec.origEmissive     = *ec;
            rec.origEmissiveMult = prop->emissiveMult;
            g_flash.push_back(std::move(rec));

            ec->red   = 1.0f;
            ec->green = 1.0f;
            ec->blue  = 1.0f;
            prop->emissiveMult = DyeFlash::kLitEmissiveMult;
            prop->SetFlags(PF::kOwnEmit, true);
            prop->DoClearRenderPasses();
            ++lit;
            return RE::BSVisit::BSVisitControl::kContinue;
        };

        RE::BSVisit::TraverseScenegraphGeometries(a_node, visit);

        if (lit == 0) {
            spdlog::debug("DyeFlash: lit nothing on {}. {} geometry walked, {} with no "
                         "lighting property, {} with no emissive colour.",
                         a_label, walked, noProp, noEmissive);
            g_flashActor = 0;
            return 0;
        }
        g_flashActor = a_actor->GetFormID();
        spdlog::debug("DyeFlash: lit {} of {} shape(s) on {} ({} had no emissive colour).",
                     lit, walked, a_label, noEmissive);
        return lit;
    }

    std::size_t FlashNode(RE::Actor* a_actor, const char* a_nodeName) {
        std::scoped_lock l(g_flashLock);
        // The old one comes down first, always, for FlashChannel's reason: a
        // request that lights nothing must not leave the previous flash up.
        EndFlashLocked();

        if (!a_actor || !a_nodeName || a_nodeName[0] == '\0') {
            return 0;
        }
        auto* const root = a_actor->Get3D(false);
        if (!root) {
            return 0;
        }
        const RE::BSFixedString wanted{ a_nodeName };
        auto* const             node = root->GetObjectByName(wanted);
        if (!node) {
            return 0;
        }
        const std::string label = std::string{ "node '" } + a_nodeName + "'";
        return FlashObjectLocked(a_actor, node, label.c_str());
    }

    std::size_t FlashHeadPart(RE::Actor* a_actor, const char* a_partEditorId,
                              std::size_t a_channel) {
        std::scoped_lock l(g_flashLock);
        // The old one comes down first, always, for FlashChannel's reason: a
        // request that lights nothing must not leave the previous flash up.
        EndFlashLocked();

        if (!a_actor || !a_partEditorId || a_partEditorId[0] == '\0') {
            return 0;
        }
        auto* const proc     = a_actor->GetActorRuntimeData().currentProcess;
        auto* const mid      = proc ? proc->middleHigh : nullptr;
        auto* const faceNode = mid ? mid->faceNodeSkinned : nullptr;
        if (!faceNode) {
            spdlog::debug("DyeFlash: actor {:08X} has no face node, so head part '{}' "
                         "cannot be lit.",
                         a_actor->GetFormID(), a_partEditorId);
            return 0;
        }

        const std::string_view wanted{ a_partEditorId };
        std::size_t            shapeIndex = 0;
        std::size_t            lit        = 0;
        std::size_t            named      = 0;
        std::size_t            noEmissive = 0;
        const auto             visit =
            [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                if (std::string_view{ a_geom->name.c_str() } != wanted) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                ++named;
                auto* const prop = CountableShapeProp(a_geom);
                if (!prop) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                if (ShapeIsInvisible(a_geom, prop)) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto index = shapeIndex++;
                if (static_cast<std::size_t>(ChannelForShapeIndex(index)) != a_channel) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto* const ec = prop->emissiveColor;
                if (!ec) {
                    ++noEmissive;
                    return RE::BSVisit::BSVisitControl::kContinue;
                }

                Swapped rec;
                rec.kind             = Swapped::Kind::kEmissive;
                rec.geom             = RE::NiPointer<RE::BSGeometry>(a_geom);
                rec.prop             = prop;
                rec.original         = nullptr;
                rec.flags            = prop->flags.underlying();
                rec.origEmissive     = *ec;
                rec.origEmissiveMult = prop->emissiveMult;
                g_flash.push_back(std::move(rec));

                ec->red   = 1.0f;
                ec->green = 1.0f;
                ec->blue  = 1.0f;
                prop->emissiveMult = DyeFlash::kLitEmissiveMult;
                prop->SetFlags(PF::kOwnEmit, true);
                prop->DoClearRenderPasses();
                ++lit;
                return RE::BSVisit::BSVisitControl::kContinue;
            };

        RE::BSVisit::TraverseScenegraphGeometries(faceNode, visit);

        if (lit == 0) {
            spdlog::debug("DyeFlash: lit nothing on head part '{}' channel {}: {} geometry "
                         "wore the name, {} of those had no emissive colour.",
                         a_partEditorId, a_channel, named, noEmissive);
            g_flashActor = 0;
            return 0;
        }
        g_flashActor = a_actor->GetFormID();
        spdlog::debug("DyeFlash: lit {} shape(s) on head part '{}' channel {}.", lit,
                     a_partEditorId, a_channel);
        return lit;
    }

    void Restore(RE::Actor* a_actor) {
        if (!a_actor) {
            return;
        }
        EndFlash();
        std::vector<Swapped> mine;
        {
            std::scoped_lock l(g_lock);
            const auto       it = g_swapped.find(a_actor->GetFormID());
            if (it == g_swapped.end()) {
                return;
            }
            mine = std::move(it->second);
            g_swapped.erase(it);
        }
        const auto* const root      = a_actor->Get3D(false);
        const auto* const rootFirst = a_actor->Get3D(true);

        std::size_t put = 0, stale = 0, cloned = 0;
        for (auto& s : mine) {
            if (RestoreOne(s, root, rootFirst, cloned) == DyeGate::TeardownAction::kRestore) {
                ++put;
            } else {
                ++stale;
            }
        }
        spdlog::debug("OutfitDye: actor {:08X} restored {} material(s), {} skipped as "
                      "stale, {} re-interned as a clone (roots 3rd={} 1st={})",
                      a_actor->GetFormID(), put, stale, cloned, root != nullptr,
                      rootFirst != nullptr);
    }

    void Clear() {
        std::size_t actors = 0, records = 0, put = 0, stale = 0, cloned = 0;
        {
            std::scoped_lock l(g_lock);
            actors = g_swapped.size();
            for (auto& [id, v] : g_swapped) {
                auto* const       actor     = RE::TESForm::LookupByID<RE::Actor>(id);
                const auto* const root      = actor ? actor->Get3D(false) : nullptr;
                const auto* const rootFirst = actor ? actor->Get3D(true) : nullptr;
                for (auto& s : v) {
                    if (RestoreOne(s, root, rootFirst, cloned) ==
                        DyeGate::TeardownAction::kRestore) {
                        ++put;
                    } else {
                        ++stale;
                    }
                    ++records;
                }
            }
            g_swapped.clear();
            g_shapes.clear();
        }
        spdlog::debug(
            "OutfitDye: cleared {} record(s) across {} actor(s); {} restored, {} released as stale, {} re-interned as "
            "a clone",
                      records, actors, put, stale, cloned);
    }

    std::vector<ShapeInfo> SnapshotShapes(RE::FormID a_actor) {
        std::scoped_lock l(g_lock);
        const auto       it = g_shapes.find(a_actor);
        return it == g_shapes.end() ? std::vector<ShapeInfo>{} : it->second;
    }

    void ArmPassDump() { g_passDump.store(true, std::memory_order_release); }

    void SetDyePreview(const DyePreview::State& a_state) {
        {
            std::scoped_lock l(g_dyePreviewLock);
            g_dyePreview = a_state;
        }
        g_dyePreviewOn.store(a_state.armed, std::memory_order_release);
        spdlog::debug("DyePreview: armed on {:08X}, target {} slot {} chan {}, "
                     "rgb={:02X}{:02X}{:02X} mode={} flake={}",
                     a_state.actorId, static_cast<int>(a_state.key.target),
                     a_state.key.slotBit, a_state.key.channel, a_state.channel.r,
                     a_state.channel.g, a_state.channel.b, a_state.channel.mode,
                     a_state.channel.flake);
    }

    void ClearDyePreview() {
        const bool was = g_dyePreviewOn.exchange(false, std::memory_order_acq_rel);
        {
            std::scoped_lock l(g_dyePreviewLock);
            g_dyePreview = {};
        }
        if (was) {
            spdlog::debug("DyePreview: cleared");
        }
    }
}  // namespace OS::OutfitDye
