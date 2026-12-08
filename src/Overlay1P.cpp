#include "Overlay1P.h"

#include "LegacyGeometry.h"
#include "NifModelLoader.h"  // the template load, through BSResourceNiBinaryStream
#include "OverlayApi.h"      // Layers, Available, PushNodeProperties
#include "OverlayPlan.h"     // Location
#include "VersionCheck.h"    // IdOk, membership rather than "REL gave me an address"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace OS::Overlay1P {
    namespace {
        constexpr const char* kBodyMesh =
            "meshes\\actors\\character\\character assets\\body_overlay.nif";
        constexpr const char* kHandMesh =
            "meshes\\actors\\character\\character assets\\hands_overlay.nif";
        // FEET_MESH, the third of skee's templates. Only the third person root
        // ever wants it: the first person renders no feet.
        constexpr const char* kFeetMesh =
            "meshes\\actors\\character\\character assets\\feet_overlay.nif";

        constexpr REL::RelocationID kNiAVObjectClone{ 68835, 70187 };
        using NiClone_t = RE::NiAVObject* (*)(RE::NiAVObject*);

        [[nodiscard]] bool CloneIdOk() {
            static const bool ok = [] {
                const bool good = OS::VersionCheck::IdOk(kNiAVObjectClone);
                if (!good) {
                    spdlog::error(
                        "Overlay1P: NiAVObject::Clone isn't in this Address Library, so first person gets no overlay "
                        "clones from us");
                }
                return good;
            }();
            return ok;
        }

        [[nodiscard]] bool RttiChainNames(RE::NiObject* a_object, std::string_view a_class) {
            if (!a_object) {
                return false;
            }
            for (const auto* rtti = a_object->GetRTTI(); rtti; rtti = rtti->GetBaseRTTI()) {
                const char* name = rtti->GetName();
                if (name && std::string_view{ name } == a_class) {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] RE::NiGeometry* AsLegacyGeometry(RE::NiAVObject* a_object) {
            return RttiChainNames(a_object, "NiGeometry")
                       ? static_cast<RE::NiGeometry*>(a_object)
                       : nullptr;
        }

        [[nodiscard]] RE::BSLightingShaderProperty* LightingOf(RE::BSGeometry* a_geometry) {
            if (!a_geometry) {
                return nullptr;
            }
            return netimmerse_cast<RE::BSLightingShaderProperty*>(
                a_geometry->GetGeometryRuntimeData()
                    .shaderProperty
                    .get());
        }

        [[nodiscard]] RE::BSLightingShaderMaterialBase* MaterialOf(
            RE::BSLightingShaderProperty* a_property) {
            return a_property
                       ? static_cast<RE::BSLightingShaderMaterialBase*>(a_property->material)
                       : nullptr;
        }

        [[nodiscard]] RE::BSGeometry* FirstSkinTint(RE::NiAVObject* a_node) {
            if (!a_node) {
                return nullptr;
            }
            RE::BSGeometry* found = nullptr;
            RE::BSVisit::TraverseScenegraphGeometries(
                a_node, [&](RE::BSGeometry* a_geometry) -> RE::BSVisit::BSVisitControl {
                    auto* const material = MaterialOf(LightingOf(a_geometry));
                    if (material &&
                        material->GetFeature() ==
                            RE::BSShaderMaterial::Feature::kFaceGenRGBTint) {
                        found = a_geometry;
                        return RE::BSVisit::BSVisitControl::kStop;
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            return found;
        }

        // What one clone takes off skee's template.
        struct TemplateProps {
            RE::NiPointer<RE::BSShaderProperty> shader;
            RE::NiPointer<RE::NiAlphaProperty>  alpha;
        };

        [[nodiscard]] TemplateProps LoadTemplateProps(const char* a_mesh) {
            TemplateProps out;
            const auto    root = NifModelLoader::Load(a_mesh);
            if (!root) {
                return out;
            }
            for (auto& child : root->GetChildren()) {
                auto* const legacy = AsLegacyGeometry(child.get());
                if (!legacy) {
                    continue;
                }
                out.shader = RE::NiPointer<RE::BSShaderProperty>{
                    netimmerse_cast<RE::BSShaderProperty*>(LegacyGeometry::ShaderProperty(legacy))
                };
                out.alpha = RE::NiPointer<RE::NiAlphaProperty>{
                    netimmerse_cast<RE::NiAlphaProperty*>(LegacyGeometry::AlphaProperty(legacy))
                };
                break;
            }
            return out;
        }

        [[nodiscard]] bool BuildClone(RE::NiNode* a_root, RE::BSGeometry* a_source,
                                      const std::string& a_node, const char* a_mesh) {
            const auto props = LoadTemplateProps(a_mesh);
            if (!props.shader) {
                spdlog::warn("Overlay1P: '{}' gave no shader property, so '{}' is not built. "
                             "That mesh is RaceMenu's and lives in its BSA.",
                             a_mesh, a_node);
                return false;
            }

            static const auto clone = reinterpret_cast<NiClone_t>(kNiAVObjectClone.address());

            const RE::NiPointer<RE::NiAVObject> made{ clone(a_source) };
            auto* const                        geometry = made ? made->AsGeometry() : nullptr;
            if (!geometry) {
                spdlog::warn("Overlay1P: the engine clone of the skin shape gave no geometry, "
                             "so '{}' is not built.",
                             a_node);
                return false;
            }

            made->name = a_node.c_str();

            auto&       runtime = geometry->GetGeometryRuntimeData();
            const auto& source  = a_source->GetGeometryRuntimeData();

            runtime.shaderProperty = props.shader;
            if (props.alpha) {
                runtime.alphaProperty = props.alpha;
            }

            runtime.skinInstance = source.skinInstance;
            runtime.vertexDesc   = source.vertexDesc;
            made->local          = a_source->local;

            if (auto* const dst = netimmerse_cast<RE::BSLightingShaderProperty*>(
                    props.shader.get())) {
                if (auto* const src = LightingOf(a_source)) {
                    using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
                    using Bit  = RE::BSShaderProperty::EShaderPropertyFlag8;
                    dst->SetFlags(Bit::kVertexColors,
                                  src->flags.all(Flag::kVertexColors));
                    dst->SetFlags(Bit::kModelSpaceNormals,
                                  src->flags.all(Flag::kModelSpaceNormals));
                }

                auto* const dstMaterial = MaterialOf(dst);
                auto* const srcMaterial = MaterialOf(LightingOf(a_source));
                if (dstMaterial && srcMaterial && dstMaterial->textureSet &&
                    srcMaterial->textureSet) {
                    for (int slot = 1; slot < RE::BSTextureSet::Textures::kTotal; ++slot) {
                        const auto which = static_cast<RE::BSTextureSet::Texture>(slot);
                        if (const char* path = srcMaterial->textureSet->GetTexturePath(which)) {
                            dstMaterial->textureSet->SetTexturePath(which, path);
                        }
                    }
                    dstMaterial->ClearTextures();
                    dstMaterial->OnLoadTextureSet(0, dstMaterial->textureSet.get());
                }

                dst->DoClearRenderPasses();
            }

            a_root->AttachChild(made.get(), false);
            return true;
        }

        struct LocationPlan {
            OverlayPlan::Location          location;
            RE::BIPED_OBJECTS::BIPED_OBJECT slot;
            const char*                    mesh;
        };

        // The first person renders the body and the hands and nothing else, so
        // feet and face have no slot to paint there.
        constexpr LocationPlan kPlan[] = {
            { OverlayPlan::Location::kBody, RE::BIPED_OBJECTS::kBody, kBodyMesh },
            { OverlayPlan::Location::kHands, RE::BIPED_OBJECTS::kHands, kHandMesh },
        };

        constexpr LocationPlan kPlanThirdPerson[] = {
            { OverlayPlan::Location::kBody, RE::BIPED_OBJECTS::kBody, kBodyMesh },
            { OverlayPlan::Location::kHands, RE::BIPED_OBJECTS::kHands, kHandMesh },
            { OverlayPlan::Location::kFeet, RE::BIPED_OBJECTS::kFeet, kFeetMesh },
        };

        auto& g_ours = *new std::vector<RE::NiPointer<RE::NiAVObject>>();

        void ForgetDetached() {
            std::erase_if(g_ours, [](const RE::NiPointer<RE::NiAVObject>& a_clone) {
                return !a_clone || !a_clone->parent;
            });
        }

        [[nodiscard]] bool IsOurs(const RE::NiAVObject* a_clone) {
            for (const auto& held : g_ours) {
                if (held.get() == a_clone) {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] bool IsStaleOurs(RE::NiAVObject* a_clone, RE::BSGeometry* a_source) {
            if (!a_clone || !a_source || !IsOurs(a_clone)) {
                return false;
            }
            auto* const geometry = a_clone->AsGeometry();
            if (!geometry) {
                return false;
            }
            return geometry->GetGeometryRuntimeData().skinInstance !=
                   a_source->GetGeometryRuntimeData().skinInstance;
        }

        int YieldToForeignTwins(RE::NiAVObject* a_root, bool a_firstPerson) {
            int yielded = 0;
            for (const auto& held : g_ours) {
                if (!held || !held->parent) {
                    continue;
                }
                bool inRoot = false;
                bool twin   = false;
                RE::BSVisit::TraverseScenegraphGeometries(
                    a_root, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                        if (a_geom == held.get()) {
                            inRoot = true;
                        } else if (a_geom->name == held->name && !IsOurs(a_geom)) {
                            twin = true;
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
                if (inRoot && twin) {
                    held->parent->DetachChild(held.get());
                    ++yielded;
                }
            }
            if (yielded > 0) {
                ForgetDetached();
                spdlog::info("Overlay{}P: {} of our overlay clone(s) stepped aside for the ones "
                             "skee installed under the same name on this attach.",
                             a_firstPerson ? 1 : 3, yielded);
            }
            return yielded;
        }

        int PaintRoot(RE::Actor* a_actor, bool a_firstPerson,
                      std::span<const LocationPlan> a_plan) {
            auto* const player = RE::PlayerCharacter::GetSingleton();
            if (!a_actor || a_actor != player || !OverlayApi::Available() || !CloneIdOk()) {
                return 0;
            }
            auto* const root3d = player->Get3D(a_firstPerson);
            auto* const root   = root3d ? root3d->AsNode() : nullptr;
            if (!root) {
                return 0;  // that person's 3D is not loaded; nothing to hang a clone on
            }
            const auto& biped = player->GetBiped1(a_firstPerson);
            auto* const anim  = biped.get();
            if (!anim) {
                return 0;
            }

            ForgetDetached();
            YieldToForeignTwins(root, a_firstPerson);
            int built   = 0;
            int rebuilt = 0;
            for (const auto& plan : a_plan) {
                auto* const worn =
                    anim->objects[static_cast<std::size_t>(plan.slot)].partClone.get();
                auto* const source = FirstSkinTint(worn);
                if (!source) {
                    continue;
                }
                for (const auto& layer : OverlayApi::Layers()) {
                    if (layer.location != plan.location) {
                        continue;
                    }
                    const RE::BSFixedString name{ layer.node.c_str() };
                    if (auto* const existing = root->GetObjectByName(name)) {
                        if (!IsStaleOurs(existing, source)) {
                            continue;
                        }
                        root->DetachChild(existing);
                        ++rebuilt;
                    }
                    if (BuildClone(root, source, layer.node, plan.mesh)) {
                        ++built;
                        if (auto* const made = root->GetObjectByName(name)) {
                            g_ours.emplace_back(made);
                        }
                    }
                }
            }

            if (rebuilt > 0) {
                spdlog::info(
                    "Overlay{}P: {} of our clone(s) shared a skin the slot no longer wears, so they were rebuilt",
                             a_firstPerson ? 1 : 3, rebuilt);
            }
            if (built > rebuilt && !a_firstPerson) {
                spdlog::info(
                    "Overlay3P: built {} overlay clone(s) on the player's third person root, as skee installed none",
                             built);
            } else if (built > rebuilt) {
                spdlog::info("Overlay1P: built {} overlay clone(s) on the player's first person root",
                             built);
            }
            if (built > 0) {
                OverlayApi::PushNodeProperties(a_actor);
            }
            return built;
        }
    }  // namespace

    int PaintPlayer(RE::Actor* a_actor) {
        return PaintRoot(a_actor, true, kPlan);
    }

    int PaintPlayerThirdPerson(RE::Actor* a_actor) {
        return PaintRoot(a_actor, false, kPlanThirdPerson);
    }

    int DropOurs() {
        int dropped = 0;
        for (const auto& held : g_ours) {
            if (!held || !held->parent) {
                continue;
            }
            held->parent->DetachChild(held.get());
            ++dropped;
        }
        g_ours.clear();
        if (dropped > 0) {
            spdlog::info("Overlay1P: dropped {} of our overlay clone(s) at the load boundary",
                         dropped);
        }
        return dropped;
    }

    int RefreshThirdPerson(RE::Actor* a_actor) {
        ForgetDetached();
        auto* const player = RE::PlayerCharacter::GetSingleton();
        auto* const root3d = player ? player->Get3D(false) : nullptr;
        if (!root3d) {
            return 0;
        }
        bool any = false;
        for (const auto& held : g_ours) {
            if (held && held->parent == root3d) {
                any = true;
                break;
            }
        }
        return any ? PaintRoot(a_actor, false, kPlanThirdPerson) : 0;
    }
}  // namespace OS::Overlay1P
