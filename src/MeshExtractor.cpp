#include "MeshExtractor.h"

#include "FuckCompat.h"
#include "FUCK/FUCK_ModelRender.h"  // FUCK::ReadMeshMaterial, the material reading FUCK's renders share

#include "LegacyGeometry.h"
#include "PreviewFilter.h"       // the scene's name rules, pure and tested
#include "PreviewGrid.h"         // FoldPath, the subsystem's one fold
#include "PreviewSwapCapture.h"  // LoaderOk, the swap feature's one gate
#include "SkinBindPose.h"        // where a skinned mesh stands, pure and tested
#include "SkinPlan.h"            // FileName: the skin pack rule a by-name swap uses
#include "TextureLoad.h"         // the engine's own loader by path, shared

#include <Windows.h>  // the SEH vocabulary

#include <DirectXPackedVector.h>

#include <algorithm>
#include <optional>
#include <cmath>
#include <span>
#include <string_view>
#include <unordered_map>

namespace OS::MeshExtractor {
    namespace {
        // ---- small maths ------------------------------------------------

        RE::NiPoint3 TransformNormal(const RE::NiTransform& a_xf, float a_x, float a_y,
                                     float a_z) {
            // Rotation only: a normal takes the transform's rotation and
            // ignores its translation and (uniform) scale, then renormalises.
            const auto& r = a_xf.rotate.entry;
            RE::NiPoint3 n{ r[0][0] * a_x + r[0][1] * a_y + r[0][2] * a_z,
                            r[1][0] * a_x + r[1][1] * a_y + r[1][2] * a_z,
                            r[2][0] * a_x + r[2][1] * a_y + r[2][2] * a_z };
            const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            if (len > 1.0e-6f) {
                n.x /= len;
                n.y /= len;
                n.z /= len;
            }
            return n;
        }

        void IncludeBoundsPoint(std::array<float, 3>& a_min, std::array<float, 3>& a_max,
                                bool& a_have, const RE::NiPoint3& a_p) {
            if (!a_have) {
                a_min = { a_p.x, a_p.y, a_p.z };
                a_max = { a_p.x, a_p.y, a_p.z };
                a_have = true;
                return;
            }
            a_min[0] = (std::min)(a_min[0], a_p.x);
            a_min[1] = (std::min)(a_min[1], a_p.y);
            a_min[2] = (std::min)(a_min[2], a_p.z);
            a_max[0] = (std::max)(a_max[0], a_p.x);
            a_max[1] = (std::max)(a_max[1], a_p.y);
            a_max[2] = (std::max)(a_max[2], a_p.z);
        }

        std::string GetNodeName(RE::NiAVObject* a_object) {
            const char* n = a_object ? a_object->name.c_str() : nullptr;
            return n ? n : "";
        }

        // ---- the tree walk (spec lines 515-534) -------------------------

        struct GeometryCandidate {
            RE::BSGeometry* geometry{ nullptr };
            RE::NiGeometry* legacy{ nullptr };
            std::string     namePath;
            RE::NiTransform transform;
            bool            hidden{ false };
        };

        [[nodiscard]] bool RttiChainNames(const RE::NiObject* a_object,
                                          std::string_view    a_class) {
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

        struct LegacyFacts {
            std::uint32_t code{ 0 };  // SEH code; 0 means the read completed
            bool          hasData{ false };
            const char*   dataRtti{ nullptr };
            std::uint32_t verts{ 0 };
            bool          hasPos{ false };
            bool          hasNrm{ false };
            bool          hasUV{ false };
            std::uint32_t keep{ 0 };
            std::uint32_t triPoints{ 0 };
            bool          hasTris{ false };
            const char*   litRtti{ nullptr };
            const char*   alphaRtti{ nullptr };
            bool          hasSkin{ false };
            const char*   skinRtti{ nullptr };
            std::uint32_t parts{ 0 };
            std::uint32_t partVerts{ 0 };
            bool          partPos{ false };
        };

        __declspec(noinline) void ReadLegacyFactsSEH(RE::NiGeometry* a_geometry,
                                                     LegacyFacts*    a_out) {
            __try {
                auto* data     = LegacyGeometry::ModelData(a_geometry);
                a_out->hasData = data != nullptr;
                if (data) {
                    const auto* drtti = data->GetRTTI();
                    a_out->dataRtti   = drtti ? drtti->GetName() : nullptr;
                    a_out->verts      = data->vertices;
                    a_out->hasPos     = data->vertex != nullptr;
                    a_out->hasNrm     = data->normal != nullptr;
                    a_out->hasUV      = data->texture != nullptr;
                    a_out->keep = static_cast<std::uint32_t>(data->keepFlags.underlying());
                    // Only a triangle list has these two; a NiTriStripsData
                    // stores strips and the offsets mean something else there.
                    if (a_out->dataRtti &&
                        std::string_view{ a_out->dataRtti } == "NiTriShapeData") {
                        a_out->triPoints = LegacyGeometry::NumTrianglePoints(data);
                        a_out->hasTris   = LegacyGeometry::Triangles(data) != nullptr;
                    }
                }
                if (auto* lit = LegacyGeometry::ShaderProperty(a_geometry)) {
                    const auto* lrtti = lit->GetRTTI();
                    a_out->litRtti    = lrtti ? lrtti->GetName() : nullptr;
                }
                if (auto* alpha = LegacyGeometry::AlphaProperty(a_geometry)) {
                    const auto* artti = alpha->GetRTTI();
                    a_out->alphaRtti  = artti ? artti->GetName() : nullptr;
                }
                auto* skin     = LegacyGeometry::SkinInstance(a_geometry);
                a_out->hasSkin = skin != nullptr;
                if (skin) {
                    const auto* srtti = skin->GetRTTI();
                    a_out->skinRtti   = srtti ? srtti->GetName() : nullptr;
                    auto* part        = skin->skinPartition.get();
                    if (part) {
                        a_out->parts     = part->numPartitions;
                        a_out->partVerts = part->vertexCount;
                        if (part->numPartitions > 0) {
                            a_out->partPos = part->partitions[0].vertexDesc.HasFlag(
                                RE::BSGraphics::Vertex::Flags::VF_VERTEX);
                        }
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                a_out->code = static_cast<std::uint32_t>(GetExceptionCode());
            }
        }

        void ReportLegacyGeometry(RE::NiGeometry* a_geometry, const std::string& a_path,
                                  [[maybe_unused]] const char* a_rttiName) {
            LegacyFacts facts{};
            ReadLegacyFactsSEH(a_geometry, &facts);
            if (facts.code != 0) {
                spdlog::warn("MeshExtractor: preview.legacy-geometry '{}' faulted 0x{:08X} reading its runtime data",
                             a_path, facts.code);
                return;
            }
        }


        void CollectGeometries(RE::NiAVObject* a_object, const std::string& a_parentPath,
                               bool a_parentHidden, const RE::NiTransform& a_parentTransform,
                               std::vector<GeometryCandidate>& a_out,
                               std::uint32_t& a_legacy) {
            if (!a_object) {
                return;
            }
            const std::string nodeName = GetNodeName(a_object);
            const std::string namePath =
                a_parentPath.empty() ? nodeName : a_parentPath + "/" + nodeName;
            // A weapon's scabbard (Scb) left out, as the game shows it only on the hip, and it hides the blade on a card
            const bool scabbard        = _stricmp(nodeName.c_str(), "Scb") == 0;
            const bool hiddenByNode    = a_parentHidden || a_object->GetAppCulled() || scabbard;
            const RE::NiTransform xf   = a_parentTransform * a_object->local;

            if (auto* geometry = a_object->AsGeometry()) {
                a_out.push_back({ geometry, nullptr, namePath, xf, hiddenByNode });
                return;
            }
            if (auto* node = a_object->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    if (child) {
                        CollectGeometries(child.get(), namePath, hiddenByNode, xf, a_out,
                                          a_legacy);
                    }
                }
                return;
            }
            if (auto* legacy = AsLegacyGeometry(a_object)) {
                ++a_legacy;
                a_out.push_back({ nullptr, legacy, namePath, xf, hiddenByNode });
            }
        }

        void FindHeadAnchor(RE::NiAVObject* a_object, const RE::NiTransform& a_parent,
                            NodeAnchor& a_out) {
            if (!a_object || a_out.valid) {
                return;
            }
            const RE::NiTransform xf = a_parent * a_object->local;
            if (PreviewFilter::IsHeadBoneName(PreviewGrid::FoldPath(GetNodeName(a_object)))) {
                a_out = { true, xf.translate.x, xf.translate.y, xf.translate.z };
                return;
            }
            if (auto* node = a_object->AsNode()) {
                for (auto& child : node->GetChildren()) {
                    if (child) {
                        FindHeadAnchor(child.get(), xf, a_out);
                        if (a_out.valid) {
                            return;
                        }
                    }
                }
            }
        }

        // ---- the bind pose ------------------------------------------------

        [[nodiscard]] SkinBindPose::Transform ToPure(const RE::NiTransform& a_xf) {
            SkinBindPose::Transform out{};
            const auto&             r = a_xf.rotate.entry;
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t col = 0; col < 3; ++col) {
                    out.rotate[row * 3 + col] = r[row][col];
                }
            }
            out.translate = { a_xf.translate.x, a_xf.translate.y, a_xf.translate.z };
            out.scale     = a_xf.scale;
            return out;
        }

        [[nodiscard]] RE::NiTransform FromPure(const SkinBindPose::Transform& a_xf) {
            RE::NiTransform out{};
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t col = 0; col < 3; ++col) {
                    out.rotate.entry[row][col] = a_xf.rotate[row * 3 + col];
                }
            }
            out.translate = { a_xf.translate[0], a_xf.translate[1], a_xf.translate[2] };
            out.scale     = a_xf.scale;
            return out;
        }

        [[nodiscard]] RE::NiTransform WorldOf(RE::NiAVObject* a_object) {
            RE::NiTransform out{};
            // A depth cap rather than trust: a malformed file with a parent cycle
            // would otherwise hang the render thread inside a card build.
            constexpr int kMaxDepth = 64;
            int           depth     = 0;
            for (RE::NiAVObject* node = a_object; node && depth < kMaxDepth;
                 node = node->parent, ++depth) {
                out = node->local * out;
            }
            return out;
        }

        void CollectBindProducts(RE::NiSkinInstance*                   a_skin,
                                 std::vector<SkinBindPose::Transform>& a_out) {
            a_out.clear();
            if (!a_skin || !a_skin->bones) {
                return;
            }
            auto* data = a_skin->skinData.get();
            if (!data || !data->boneData || data->bones == 0) {
                return;
            }
            constexpr std::uint32_t kMaxBones = 512;
            const std::uint32_t     count     = (std::min)(data->bones, kMaxBones);
            a_out.reserve(count);
            for (std::uint32_t i = 0; i < count; ++i) {
                auto* bone = a_skin->bones[i];
                if (!bone) {
                    continue;
                }
                a_out.push_back(ToPure(WorldOf(bone) * data->boneData[i].skinToBone));
            }
        }

        // Whether a shape's shader shades it by its vertex colours, as the game does only when it asks, e.g. a ring darkened in its
        // recesses. Otherwise only their alpha is read, for a shape that fades by them. Hair keeps white, as its tint reads the
        // green and has always been drawn whole
        [[nodiscard]] bool TakesVertexColours(RE::BSGeometry* a_geometry) {
            auto* const shader = a_geometry ? a_geometry->GetGeometryRuntimeData().shaderProperty.get() : nullptr;
            if (!shader || !shader->flags.any(RE::BSShaderProperty::EShaderPropertyFlag::kVertexColors)) {
                return false;
            }
            auto* const lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(shader);
            return !(lighting && lighting->material &&
                     lighting->material->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint);
        }

        // ---- the material (Wardrobe's resolver, minus what cannot port) --

        struct MaterialInfo {
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> Diffuse;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> Glow;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> EnvMap;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> EnvMask;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> NormalMap;  // a tangent space one
            bool                 EnvMaskInAlpha{ false };
            float                EnvScale{ 0.0f };
            bool                 EnvUntinted{ false };
            std::array<float, 4> UvTransform{ 0.0f, 0.0f, 1.0f, 1.0f };
            bool                 UseAlpha{ false };
            bool                 BlendAlpha{ false };
            float                MaterialAlpha{ 1.0f };
            float                AlphaCutoff{ 0.0f };
            float                SpecularStrength{ 0.10f };
            float                SpecularPower{ 42.0f };
            std::array<float, 3> EmissiveColor{ 0.0f, 0.0f, 0.0f };
            float                EmissiveStrength{ 0.0f };
            bool                 UseHairTint{ false };
            std::array<float, 3> HairTint{ 1.0f, 1.0f, 1.0f };
            bool                 TwoSided{ true };
            bool                 VertexAlpha{ false };
            EffectLook           Effect;
        };

        ID3D11ShaderResourceView* TextureSrv(RE::NiTexture* a_texture) {
            auto* src = netimmerse_cast<RE::NiSourceTexture*>(a_texture);
            if (!src || !src->rendererTexture) {
                return nullptr;
            }
            auto* rd = reinterpret_cast<RE::NiTexture::RendererData*>(src->rendererTexture);
            return rd ? reinterpret_cast<ID3D11ShaderResourceView*>(rd->resourceView)
                      : nullptr;
        }

        // The look FUCK reads for its own renders, so a card and a portrait draw a material alike, an effect shell's glow included.
        // What's the cards' own is laid on after: the grey of a body drawn as the mannequin, and the diffuse counts
        MaterialInfo ResolveMaterialFrom(RE::NiProperty* a_shader, RE::NiProperty* a_alpha,
                                         ExtractStats& a_stats, bool a_greyBody) {
            MaterialInfo   info;
            FUCK::MeshDraw read;
            if (FUCK::ReadMeshMaterial(a_shader, a_alpha, read)) {
                if (!a_greyBody) {
                    info.Diffuse = static_cast<ID3D11ShaderResourceView*>(read.diffuse);
                    if (info.Diffuse) {
                        ++a_stats.diffuseResolved;
                    } else {
                        ++a_stats.diffuseMissing;
                    }
                    info.EnvMap         = static_cast<ID3D11ShaderResourceView*>(read.envMap);
                    info.EnvMask        = static_cast<ID3D11ShaderResourceView*>(read.envMask);
                    info.EnvMaskInAlpha = read.envMaskInAlpha;
                    info.EnvScale       = read.envScale;
                    info.EnvUntinted    = read.envUntinted;
                    // A model space map only turns right by the shape's own place, which a card's meshes are baked out of, so it's
                    // left off, as bodies, which carry them, are drawn smooth
                    if (!read.normalMapModelSpace) {
                        info.NormalMap = static_cast<ID3D11ShaderResourceView*>(read.normalMap);
                    }
                }
                info.UvTransform      = { read.uvOffset[0], read.uvOffset[1], read.uvScale[0], read.uvScale[1] };
                info.Glow             = static_cast<ID3D11ShaderResourceView*>(read.glow);
                info.UseAlpha         = read.useAlpha;
                info.BlendAlpha       = read.blendAlpha;
                info.MaterialAlpha    = read.alpha;
                info.AlphaCutoff      = read.cutoff;
                info.SpecularStrength = read.specularStrength;
                info.SpecularPower    = read.specularPower;
                info.EmissiveColor    = { read.emissive[0], read.emissive[1], read.emissive[2] };
                info.EmissiveStrength = read.emissiveStrength;
                info.UseHairTint      = read.useTint;
                info.HairTint         = { read.tint[0], read.tint[1], read.tint[2] };
                info.TwoSided         = read.twoSided;
                info.VertexAlpha      = read.vertexAlpha;
                if (read.effect && !a_greyBody) {
                    info.Effect.on           = true;
                    info.Effect.colour       = { read.effectColour[0], read.effectColour[1], read.effectColour[2], read.effectColour[3] };
                    info.Effect.scale        = read.effectScale;
                    info.Effect.palette      = static_cast<ID3D11ShaderResourceView*>(read.palette);
                    info.Effect.paletteAlpha = read.paletteAlpha;
                    info.Effect.falloff      = read.falloff;
                    info.Effect.falloffData  = { read.falloffAngles[0], read.falloffAngles[1], read.falloffOpacity[0], read.falloffOpacity[1] };
                    info.Effect.additive     = read.additive;
                }
                return info;
            }

            // Neither a lighting nor an effect shader, so only how it's see-through is read
            auto* alphaProperty = netimmerse_cast<RE::NiAlphaProperty*>(a_alpha);
            if (alphaProperty) {
                const bool testing  = alphaProperty->GetAlphaTesting();
                const bool blending = alphaProperty->GetAlphaBlending();
                info.UseAlpha   = info.UseAlpha || testing || blending;
                info.BlendAlpha =
                    info.BlendAlpha ||
                    PreviewFilter::DrawsInAlphaPass(
                        blending, testing,
                        static_cast<int>(alphaProperty->GetSrcBlendMode()),
                        static_cast<int>(alphaProperty->GetDestBlendMode()));
                if (testing) {
                    const float threshold = alphaProperty->alphaThreshold > 0
                                                ? alphaProperty->alphaThreshold / 255.0f
                                                : 0.04f;
                    info.AlphaCutoff = (std::clamp)(threshold, 0.005f, 0.95f);
                } else if (blending) {
                    info.AlphaCutoff = 0.005f;
                }
            }
            return info;
        }

        MaterialInfo ResolveMaterial(RE::BSGeometry* a_geometry, ExtractStats& a_stats,
                                     bool a_greyBody) {
            auto& rt = a_geometry->GetGeometryRuntimeData();
            return ResolveMaterialFrom(rt.shaderProperty.get(),
                                       rt.alphaProperty.get(),
                                       a_stats, a_greyBody);
        }

        // ---- the texture swap, the card's own diffuse ----------

        // One of the swap's textures, TX00 its diffuse and TX01 its normal map
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> LoadSwapTexture(
            const PreviewGrid::TextureSwapEntry& a_swap, std::size_t a_index) {
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> out;
            if (!OS::PreviewSwapCapture::LoaderOk() || a_swap.texPaths[a_index].empty()) {
                return out;
            }
            const std::string folded = PreviewGrid::FoldPath(a_swap.texPaths[a_index]);
            const auto        normalised = PreviewGrid::NormalizeTexturePath(folded);
            const std::string rooted     = "Data\\Textures\\" + normalised;
            if (normalised.size() != folded.size()) {
                static bool s_said = false;
                if (!s_said) {
                    s_said = true;
                    spdlog::info(
                        "MeshExtractor: swap texture paths here start with 'textures\\' and are normalised (first: "
                        "'{}' -> '{}')",
                                 a_swap.texPaths[a_index], rooted);
                }
            }
            const auto tex = OS::TextureLoad::LoadRooted(rooted);
            if (!tex) {
                return out;  // faulted or no loader; TextureLoad said which
            }
            out = TextureSrv(tex.get());
            return out;
        }

        // ---- dynamic positions, with OOB 3 fixed ------------------------

        // Copied out under the shape's own lock, as the game rewrites them on its own threads as the face morphs or talks, and a
        // read across that write tore the face. A copy rather than a view, so nothing reads the live buffer after the lock is let go
        std::vector<DirectX::XMFLOAT4> GetDynamicPositions(RE::BSTriShape* a_shape,
                                                           std::uint32_t a_vertexCount) {
            auto* dynamicShape = a_shape ? a_shape->AsDynamicTriShape() : nullptr;
            if (!dynamicShape || a_vertexCount == 0) {
                return {};
            }
            auto&               dyn = dynamicShape->GetDynamicTrishapeRuntimeData();
            RE::BSSpinLockGuard held(dyn.lock);
            if (!dyn.dynamicData) {
                return {};
            }
            const auto requiredBytes =
                static_cast<std::size_t>(a_vertexCount) * sizeof(DirectX::XMFLOAT4);
            if (dyn.dataSize < requiredBytes) {
                return {};
            }
            const auto* first = static_cast<const DirectX::XMFLOAT4*>(dyn.dynamicData);
            return { first, first + a_vertexCount };
        }

        // ---- everything one geometry needs, gathered up front -----------

        struct SourceGeometry {
            RE::BSGraphics::TriShape*          RendererGeometry{ nullptr };
            RE::NiTransform                    Transform;
            std::uint32_t                      VertexStride{ 0 };
            std::uint32_t                      VertexCount{ 0 };
            std::uint32_t                      TriangleCount{ 0 };
            std::uint32_t                      PositionOffset{ 0 };
            std::uint32_t                      UVOffset{ 0 };
            std::uint32_t                      NormalOffset{ 0 };
            std::uint32_t                      ColourOffset{ 0 };
            bool                               HasUV{ false };
            bool                               HasNormal{ false };
            bool                               HasColour{ false };
            bool                               TakesColour{ false };  // its shader asks for its vertex colours, not only their alpha
            bool                               FullPrecision{ true };
            bool                               HasPosition{ true };
            std::vector<DirectX::XMFLOAT4>     DynamicPositions;  // a copy, taken under the shape's lock
        };

        bool BuildBuffers(ID3D11Device* a_device, const std::vector<PreviewVertex>& a_vertices,
                          const std::vector<std::uint32_t>& a_indices, RenderMesh& a_out) {
            if (a_vertices.empty() || a_indices.empty()) {
                return false;
            }
            // Every nth vertex, up to about 512, as the shape's outline is all a weapon's pose needs
            const std::size_t stride = std::max<std::size_t>(1, a_vertices.size() / 512);
            a_out.Points.clear();
            a_out.Points.reserve(a_vertices.size() / stride + 1);
            for (std::size_t i = 0; i < a_vertices.size(); i += stride) {
                a_out.Points.push_back({ a_vertices[i].Px, a_vertices[i].Py, a_vertices[i].Pz });
            }
            D3D11_BUFFER_DESC vbDesc{};
            vbDesc.ByteWidth =
                static_cast<UINT>(a_vertices.size() * sizeof(PreviewVertex));
            vbDesc.Usage     = D3D11_USAGE_DEFAULT;
            vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vbData{};
            vbData.pSysMem = a_vertices.data();
            if (FAILED(a_device->CreateBuffer(&vbDesc, &vbData,
                                              a_out.VertexBuffer.GetAddressOf()))) {
                return false;
            }
            D3D11_BUFFER_DESC ibDesc{};
            ibDesc.ByteWidth =
                static_cast<UINT>(a_indices.size() * sizeof(std::uint32_t));
            ibDesc.Usage     = D3D11_USAGE_DEFAULT;
            ibDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA ibData{};
            ibData.pSysMem = a_indices.data();
            if (FAILED(a_device->CreateBuffer(&ibDesc, &ibData,
                                              a_out.IndexBuffer.GetAddressOf()))) {
                a_out.VertexBuffer.Reset();
                return false;
            }
            a_out.IndexCount = static_cast<std::uint32_t>(a_indices.size());
            return true;
        }

        // ---- the renderer-data path, spec Appendix C with both clamps ----

        bool BuildFromRendererData(ID3D11Device* a_device, ID3D11DeviceContext* a_ctx,
                                   const SourceGeometry& a_source, RenderMesh& a_out) {
            auto* renderer = a_source.RendererGeometry;
            if (!renderer || a_source.VertexStride == 0 || a_source.TriangleCount == 0) {
                return false;
            }
            auto* vb = reinterpret_cast<ID3D11Buffer*>(renderer->vertexBuffer);
            auto* ib = reinterpret_cast<ID3D11Buffer*>(renderer->indexBuffer);
            if (!vb || !ib) {
                return false;
            }

            D3D11_BUFFER_DESC vbDesc{};
            vb->GetDesc(&vbDesc);

            // Fix (OOB 2): the vertex count can never exceed what the buffer
            // holds, whatever the NIF declared.
            const std::uint32_t maxVerts = vbDesc.ByteWidth / a_source.VertexStride;
            std::uint32_t       vertexCount =
                (std::min)(a_source.VertexCount != 0 ? a_source.VertexCount : maxVerts,
                           maxVerts);
            if (!a_source.HasPosition) {
                vertexCount = (std::min)(
                    vertexCount,
                    static_cast<std::uint32_t>(a_source.DynamicPositions.size()));
            }
            if (vertexCount == 0) {
                return false;
            }

            D3D11_BUFFER_DESC staging = vbDesc;
            staging.Usage          = D3D11_USAGE_STAGING;
            staging.BindFlags      = 0;
            staging.MiscFlags      = 0;
            staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

            Microsoft::WRL::ComPtr<ID3D11Buffer> stagingVB;
            if (FAILED(a_device->CreateBuffer(&staging, nullptr,
                                              stagingVB.GetAddressOf()))) {
                return false;
            }
            a_ctx->CopyResource(stagingVB.Get(), vb);  // stall 1 of 2

            D3D11_MAPPED_SUBRESOURCE mappedVB{};
            if (FAILED(a_ctx->Map(stagingVB.Get(), 0, D3D11_MAP_READ, 0, &mappedVB))) {
                return false;
            }

            std::vector<PreviewVertex> vertices(vertexCount);
            std::array<float, 3>       boundsMin{};
            std::array<float, 3>       boundsMax{};
            bool                       haveBounds = false;

            for (std::uint32_t i = 0; i < vertexCount; ++i) {
                const auto* v = static_cast<const std::uint8_t*>(mappedVB.pData) +
                                static_cast<std::size_t>(i) * a_source.VertexStride;
                RE::NiPoint3 raw;
                if (a_source.FullPrecision) {
                    const float* pf =
                        reinterpret_cast<const float*>(v + a_source.PositionOffset);
                    raw = { pf[0], pf[1], pf[2] };
                } else {
                    // Four half floats; the fourth is bitangent X, not a
                    // position component.
                    const auto* ph = reinterpret_cast<const std::uint16_t*>(
                        v + a_source.PositionOffset);
                    raw = { DirectX::PackedVector::XMConvertHalfToFloat(ph[0]),
                            DirectX::PackedVector::XMConvertHalfToFloat(ph[1]),
                            DirectX::PackedVector::XMConvertHalfToFloat(ph[2]) };
                }
                if (i < a_source.DynamicPositions.size()) {
                    const auto& d = a_source.DynamicPositions[i];
                    raw = { d.x, d.y, d.z };
                }

                const RE::NiPoint3 p = a_source.Transform * raw;
                IncludeBoundsPoint(boundsMin, boundsMax, haveBounds, p);
                vertices[i].Px = p.x;
                vertices[i].Py = p.y;
                vertices[i].Pz = p.z;

                if (a_source.HasUV) {
                    const auto* uv =
                        reinterpret_cast<const std::uint16_t*>(v + a_source.UVOffset);
                    vertices[i].U = DirectX::PackedVector::XMConvertHalfToFloat(uv[0]);
                    vertices[i].V = DirectX::PackedVector::XMConvertHalfToFloat(uv[1]);
                }
                if (a_source.HasNormal) {
                    const std::uint8_t* n = v + a_source.NormalOffset;
                    const RE::NiPoint3  tn =
                        TransformNormal(a_source.Transform, (n[0] / 255.0f) * 2.0f - 1.0f,
                                        (n[1] / 255.0f) * 2.0f - 1.0f,
                                        (n[2] / 255.0f) * 2.0f - 1.0f);
                    vertices[i].Nx = tn.x;
                    vertices[i].Ny = tn.y;
                    vertices[i].Nz = tn.z;
                }
                if (a_source.HasColour) {
                    const std::uint8_t* c = v + a_source.ColourOffset;
                    if (a_source.TakesColour) {
                        vertices[i].R = c[0] / 255.0f;
                        vertices[i].G = c[1] / 255.0f;
                        vertices[i].B = c[2] / 255.0f;
                    }
                    vertices[i].A = c[3] / 255.0f;
                }
            }
            a_ctx->Unmap(stagingVB.Get(), 0);

            D3D11_BUFFER_DESC ibDesc{};
            ib->GetDesc(&ibDesc);
            D3D11_BUFFER_DESC ibStaging = ibDesc;
            ibStaging.Usage          = D3D11_USAGE_STAGING;
            ibStaging.BindFlags      = 0;
            ibStaging.MiscFlags      = 0;
            ibStaging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

            Microsoft::WRL::ComPtr<ID3D11Buffer> stagingIB;
            if (FAILED(a_device->CreateBuffer(&ibStaging, nullptr,
                                              stagingIB.GetAddressOf()))) {
                return false;
            }
            a_ctx->CopyResource(stagingIB.Get(), ib);  // stall 2 of 2

            D3D11_MAPPED_SUBRESOURCE mappedIB{};
            if (FAILED(a_ctx->Map(stagingIB.Get(), 0, D3D11_MAP_READ, 0, &mappedIB))) {
                return false;
            }

            const auto availableIndices =
                static_cast<std::uint32_t>(ibDesc.ByteWidth / sizeof(std::uint16_t));
            const std::uint32_t indexCount =
                (std::min)(a_source.TriangleCount * 3u, availableIndices);

            std::vector<std::uint32_t> indices(indexCount);
            const auto* src = static_cast<const std::uint16_t*>(mappedIB.pData);
            for (std::uint32_t i = 0; i < indexCount; ++i) {
                const std::uint32_t index = src[i];
                indices[i] = index < vertexCount ? index : 0u;  // degenerate, never OOB
            }
            a_ctx->Unmap(stagingIB.Get(), 0);

            if (!BuildBuffers(a_device, vertices, indices, a_out)) {
                return false;
            }
            if (haveBounds) {
                a_out.BoundsMin  = boundsMin;
                a_out.BoundsMax  = boundsMax;
                a_out.HaveBounds = true;
            }
            return true;
        }

        bool AttributePresent(RE::BSGraphics::VertexDesc a_desc,
                              RE::BSGraphics::Vertex::Attribute a_attr) {
            using V = RE::BSGraphics::Vertex;
            switch (a_attr) {
                case V::VA_POSITION:  return a_desc.HasFlag(V::VF_VERTEX);
                case V::VA_TEXCOORD0: return a_desc.HasFlag(V::VF_UV);
                case V::VA_TEXCOORD1: return a_desc.HasFlag(V::VF_UV_2);
                case V::VA_NORMAL:    return a_desc.HasFlag(V::VF_NORMAL);
                case V::VA_BINORMAL:
                    return a_desc.HasFlag(V::VF_NORMAL) &&
                           a_desc.HasFlag(V::VF_TANGENT);
                case V::VA_COLOR:    return a_desc.HasFlag(V::VF_COLORS);
                case V::VA_SKINNING: return a_desc.HasFlag(V::VF_SKINNED);
                case V::VA_LANDDATA: return a_desc.HasFlag(V::VF_LANDDATA);
                case V::VA_EYEDATA:  return a_desc.HasFlag(V::VF_EYEDATA);
                default:             return false;
            }
        }

        std::uint32_t AttributeSpan(RE::BSGraphics::VertexDesc a_desc,
                                    RE::BSGraphics::Vertex::Attribute a_attr) {
            // An attribute that is not there occupies nothing, and its offset
            // is noise. Answering 0 says "absent" instead of inventing a width.
            if (!AttributePresent(a_desc, a_attr)) {
                return 0u;
            }
            const std::uint32_t stride = a_desc.GetSize();
            const std::uint32_t start  = a_desc.GetAttributeOffset(a_attr);
            std::uint32_t       next   = stride;
            const RE::BSGraphics::Vertex::Attribute all[] = {
                RE::BSGraphics::Vertex::VA_POSITION,
                RE::BSGraphics::Vertex::VA_TEXCOORD0,
                RE::BSGraphics::Vertex::VA_TEXCOORD1,
                RE::BSGraphics::Vertex::VA_NORMAL,
                RE::BSGraphics::Vertex::VA_BINORMAL,
                RE::BSGraphics::Vertex::VA_COLOR,
                RE::BSGraphics::Vertex::VA_SKINNING,
                RE::BSGraphics::Vertex::VA_LANDDATA,
                RE::BSGraphics::Vertex::VA_EYEDATA
            };
            for (const auto attr : all) {
                if (attr == a_attr || !AttributePresent(a_desc, attr)) {
                    continue;
                }
                const auto off = a_desc.GetAttributeOffset(attr);
                if (off > start && off < next) {
                    next = off;
                }
            }
            return next > start ? next - start : 0u;
        }

        bool PositionIsFullFloat(RE::BSGraphics::VertexDesc a_desc,
                                 std::uint32_t a_posOffset) {
            const std::uint32_t stride = a_desc.GetSize();
            std::uint32_t       next   = stride;
            const RE::BSGraphics::Vertex::Attribute others[] = {
                RE::BSGraphics::Vertex::VA_TEXCOORD0,
                RE::BSGraphics::Vertex::VA_TEXCOORD1,
                RE::BSGraphics::Vertex::VA_NORMAL,
                RE::BSGraphics::Vertex::VA_BINORMAL,
                RE::BSGraphics::Vertex::VA_COLOR,
                RE::BSGraphics::Vertex::VA_SKINNING,
                RE::BSGraphics::Vertex::VA_EYEDATA
            };
            for (const auto attr : others) {
                const auto off = a_desc.GetAttributeOffset(attr);
                if (off > a_posOffset && off < next) {
                    next = off;
                }
            }
            return next - a_posOffset >= 12;
        }

        struct MorphNormalReport {
            std::uint32_t vertices{ 0 };
            std::uint32_t noNormal{ 0 };
            std::uint32_t degenerate{ 0 };
            std::uint32_t rotated{ 0 };
        };

        bool NormaliseInPlace(RE::NiPoint3& a_n) {
            const float len =
                std::sqrt(a_n.x * a_n.x + a_n.y * a_n.y + a_n.z * a_n.z);
            if (len <= 1.0e-12f) {
                return false;
            }
            a_n.x /= len;
            a_n.y /= len;
            a_n.z /= len;
            return true;
        }

        void MeasureAndCorrectMorphedNormals(
            std::vector<PreviewVertex>&        a_vertices,
            const std::vector<std::uint32_t>&  a_indices,
            const std::vector<RE::NiPoint3>&   a_basePositions,
            const std::vector<std::uint32_t>&  a_shapeIndex,
            const std::vector<std::uint8_t>&   a_hadNormal,
            bool a_apply, MorphNormalReport& a_report) {
            if (a_vertices.empty() || a_indices.size() < 3 ||
                a_basePositions.size() != a_vertices.size() ||
                a_shapeIndex.size() != a_vertices.size() ||
                a_hadNormal.size() != a_vertices.size()) {
                return;
            }

            std::uint32_t slots = 0;
            for (const auto s : a_shapeIndex) {
                slots = (std::max)(slots, s + 1u);
            }
            if (slots == 0) {
                return;
            }
            const RE::NiPoint3        zero{ 0.0f, 0.0f, 0.0f };
            std::vector<RE::NiPoint3> accBase(slots, zero);
            std::vector<RE::NiPoint3> accMorph(slots, zero);

            const auto faceNormal = [](const RE::NiPoint3& a, const RE::NiPoint3& b,
                                       const RE::NiPoint3& c) {
                const RE::NiPoint3 e1{ b.x - a.x, b.y - a.y, b.z - a.z };
                const RE::NiPoint3 e2{ c.x - a.x, c.y - a.y, c.z - a.z };
                return RE::NiPoint3{ e1.y * e2.z - e1.z * e2.y,
                                     e1.z * e2.x - e1.x * e2.z,
                                     e1.x * e2.y - e1.y * e2.x };
            };

            const std::size_t triCount = a_indices.size() / 3;
            for (std::size_t t = 0; t < triCount; ++t) {
                const std::uint32_t i0 = a_indices[t * 3 + 0];
                const std::uint32_t i1 = a_indices[t * 3 + 1];
                const std::uint32_t i2 = a_indices[t * 3 + 2];
                if (i0 >= a_vertices.size() || i1 >= a_vertices.size() ||
                    i2 >= a_vertices.size()) {
                    continue;
                }
                const RE::NiPoint3 fb = faceNormal(
                    a_basePositions[i0], a_basePositions[i1], a_basePositions[i2]);
                const RE::NiPoint3 fm = faceNormal(
                    RE::NiPoint3{ a_vertices[i0].Px, a_vertices[i0].Py, a_vertices[i0].Pz },
                    RE::NiPoint3{ a_vertices[i1].Px, a_vertices[i1].Py, a_vertices[i1].Pz },
                    RE::NiPoint3{ a_vertices[i2].Px, a_vertices[i2].Py, a_vertices[i2].Pz });
                const std::uint32_t corners[3] = { i0, i1, i2 };
                for (const std::uint32_t v : corners) {
                    const std::uint32_t s = a_shapeIndex[v];
                    accBase[s].x += fb.x;
                    accBase[s].y += fb.y;
                    accBase[s].z += fb.z;
                    accMorph[s].x += fm.x;
                    accMorph[s].y += fm.y;
                    accMorph[s].z += fm.z;
                }
            }

            for (std::size_t v = 0; v < a_vertices.size(); ++v) {
                RE::NiPoint3 nb = accBase[a_shapeIndex[v]];
                RE::NiPoint3 nm = accMorph[a_shapeIndex[v]];
                if (!NormaliseInPlace(nb) || !NormaliseInPlace(nm)) {
                    ++a_report.degenerate;
                    continue;
                }

                const float bm = std::clamp(nb.x * nm.x + nb.y * nm.y + nb.z * nm.z,
                                            -1.0f, 1.0f);
                if (a_hadNormal[v] == 0) {
                    ++a_report.noNormal;
                }

                if (!a_apply) {
                    continue;
                }
                if (a_hadNormal[v] == 0) {
                    a_vertices[v].Nx = nm.x;
                    a_vertices[v].Ny = nm.y;
                    a_vertices[v].Nz = nm.z;
                    ++a_report.rotated;
                    continue;
                }
                if (bm > 0.999999f) {
                    continue;  // the preset did not deform here
                }
                RE::NiPoint3 axis{ nb.y * nm.z - nb.z * nm.y,
                                   nb.z * nm.x - nb.x * nm.z,
                                   nb.x * nm.y - nb.y * nm.x };
                const float sinT = std::sqrt(axis.x * axis.x + axis.y * axis.y +
                                             axis.z * axis.z);
                if (sinT <= 1.0e-6f) {
                    continue;
                }
                axis.x /= sinT;
                axis.y /= sinT;
                axis.z /= sinT;
                RE::NiPoint3 n{ a_vertices[v].Nx, a_vertices[v].Ny, a_vertices[v].Nz };
                const float cosT = bm;
                const float kv   = axis.x * n.x + axis.y * n.y + axis.z * n.z;
                const RE::NiPoint3 kxv{ axis.y * n.z - axis.z * n.y,
                                        axis.z * n.x - axis.x * n.z,
                                        axis.x * n.y - axis.y * n.x };
                RE::NiPoint3 rot{
                    n.x * cosT + kxv.x * sinT + axis.x * kv * (1.0f - cosT),
                    n.y * cosT + kxv.y * sinT + axis.y * kv * (1.0f - cosT),
                    n.z * cosT + kxv.z * sinT + axis.z * kv * (1.0f - cosT)
                };
                if (!NormaliseInPlace(rot)) {
                    continue;
                }
                a_vertices[v].Nx = rot.x;
                a_vertices[v].Ny = rot.y;
                a_vertices[v].Nz = rot.z;
                ++a_report.rotated;
            }

            a_report.vertices = static_cast<std::uint32_t>(a_vertices.size());
        }

        // The material assignments both extraction paths share, in one
        // place so they cannot drift.
        void AssignMaterial(const MaterialInfo& a_material, RenderMesh& a_out) {
            a_out.Diffuse          = a_material.Diffuse;
            a_out.Glow             = a_material.Glow;
            a_out.EnvMap           = a_material.EnvMap;
            a_out.EnvMask          = a_material.EnvMask;
            a_out.EnvMaskInAlpha   = a_material.EnvMaskInAlpha;
            a_out.EnvScale         = a_material.EnvScale;
            a_out.EnvUntinted      = a_material.EnvUntinted;
            a_out.NormalMap        = a_material.NormalMap;
            a_out.UvTransform      = a_material.UvTransform;
            a_out.UseAlpha         = a_material.UseAlpha;
            a_out.BlendAlpha       = a_material.BlendAlpha;
            a_out.MaterialAlpha    = a_material.MaterialAlpha;
            a_out.AlphaCutoff      = a_material.AlphaCutoff;
            a_out.SpecularStrength = a_material.SpecularStrength;
            a_out.SpecularPower    = a_material.SpecularPower;
            a_out.Effect           = a_material.Effect;
            a_out.EmissiveColor    = a_material.EmissiveColor;
            a_out.EmissiveStrength = a_material.EmissiveStrength;
            a_out.UseHairTint      = a_material.UseHairTint;
            a_out.HairTint         = a_material.HairTint;
            a_out.TwoSided         = a_material.TwoSided;
            a_out.VertexAlpha      = a_material.VertexAlpha;
        }

        // An effect shell kept as a plain shape is drawn solid, as its alpha is the shell's glow rather than a cut. One drawn by its
        // own shader keeps its blend, as that's what makes it glow
        void ForceOpaque(RenderMesh& a_out) {
            if (a_out.Effect.on) {
                return;
            }
            a_out.UseAlpha    = false;
            a_out.BlendAlpha  = false;
            a_out.AlphaCutoff = 0.0f;
        }

        bool BuildFromSkinPartition(ID3D11Device* a_device, const GeometryCandidate& a_cand,
                                    RE::NiSkinPartition& a_part,
                                    std::span<const DirectX::XMFLOAT4> a_dynamicPositions,
                                    RenderMesh& a_out, ExtractStats& a_stats,
                                    std::span<const std::array<float, 3>> a_morph) {
            if (a_part.numPartitions != 0) {
                const auto& p0 = a_part.partitions[0];
                a_stats.skinSpan =
                    AttributeSpan(p0.vertexDesc, RE::BSGraphics::Vertex::VA_SKINNING);
                a_stats.bonesPerVertex = p0.bonesPerVertex;
                a_stats.skinBones      = p0.numBones;
            }
            std::vector<PreviewVertex> vertices;
            std::vector<std::uint32_t> indices;
            std::array<float, 3>       boundsMin{};
            std::array<float, 3>       boundsMax{};
            bool                       haveBounds = false;

            bool lacksNormals = false;
            for (std::uint32_t pi = 0; pi < a_part.numPartitions; ++pi) {
                const auto& p = a_part.partitions[pi];
                if (p.buffData && p.triList && p.triangles != 0 &&
                    !p.buffData->vertexDesc.HasFlag(
                        RE::BSGraphics::Vertex::Flags::VF_NORMAL)) {
                    lacksNormals = true;
                    break;
                }
            }
            const bool                 collectNormals = !a_morph.empty() || lacksNormals;
            std::vector<RE::NiPoint3>  basePositions;
            std::vector<std::uint32_t> shapeIndexOf;
            std::vector<std::uint8_t>  hadNormal;

            for (std::uint32_t pi = 0; pi < a_part.numPartitions; ++pi) {
                auto& p    = a_part.partitions[pi];
                auto* buff = p.buffData;
                if (!buff || !p.triList || p.triangles == 0) {
                    continue;
                }
                if (!buff->rawVertexData) {
                    continue;
                }
                const std::uint32_t stride = buff->vertexDesc.GetSize();
                if (stride == 0) {
                    continue;
                }
                const bool hasPos =
                    buff->vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_VERTEX);
                const bool hasUV =
                    buff->vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_UV);
                const bool hasNrm =
                    buff->vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_NORMAL);
                if (!hasPos && a_dynamicPositions.empty()) {
                    continue;
                }
                const std::uint32_t posOffset = buff->vertexDesc.GetAttributeOffset(
                    RE::BSGraphics::Vertex::VA_POSITION);
                const std::uint32_t uvOffset = buff->vertexDesc.GetAttributeOffset(
                    RE::BSGraphics::Vertex::VA_TEXCOORD0);
                const std::uint32_t nrmOffset = buff->vertexDesc.GetAttributeOffset(
                    RE::BSGraphics::Vertex::VA_NORMAL);
                const bool hasCol =
                    buff->vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_COLORS);
                const bool takesCol = hasCol && TakesVertexColours(a_cand.geometry);
                const std::uint32_t colOffset = buff->vertexDesc.GetAttributeOffset(
                    RE::BSGraphics::Vertex::VA_COLOR);
                const bool fullPrec =
                    hasPos && PositionIsFullFloat(buff->vertexDesc, posOffset);

                const auto    safeTriangles = static_cast<std::uint32_t>(p.triangles);
                std::uint32_t maxIndex      = 0;
                for (std::uint32_t t = 0; t < safeTriangles * 3u; ++t) {
                    maxIndex =
                        (std::max)(maxIndex, static_cast<std::uint32_t>(p.triList[t]));
                }
                std::uint32_t vertCount = maxIndex + 1;
                if (auto* vb = reinterpret_cast<ID3D11Buffer*>(buff->vertexBuffer)) {
                    D3D11_BUFFER_DESC desc{};
                    vb->GetDesc(&desc);
                    vertCount = (std::min)(vertCount, desc.ByteWidth / stride);
                } else {
                    vertCount = (std::min)(vertCount, a_part.vertexCount);
                }
                if (!hasPos) {
                    // The morph buffer is the only position source, so it
                    // also caps the count.
                    vertCount = (std::min)(
                        vertCount,
                        static_cast<std::uint32_t>(a_dynamicPositions.size()));
                }
                if (vertCount == 0) {
                    continue;
                }

                const std::uint8_t* raw  = buff->rawVertexData;
                const auto          base = static_cast<std::uint32_t>(vertices.size());
                const bool shapeIndexed = vertCount > p.vertices;
                for (std::uint32_t i = 0; i < vertCount; ++i) {
                    const auto*  v = raw + static_cast<std::size_t>(i) * stride;
                    RE::NiPoint3 rawPos;
                    if (i < a_dynamicPositions.size()) {
                        const auto& d = a_dynamicPositions[i];
                        rawPos = { d.x, d.y, d.z };
                    } else if (fullPrec) {
                        const float* pf = reinterpret_cast<const float*>(v + posOffset);
                        rawPos = { pf[0], pf[1], pf[2] };
                    } else {
                        const auto* ph =
                            reinterpret_cast<const std::uint16_t*>(v + posOffset);
                        rawPos = { DirectX::PackedVector::XMConvertHalfToFloat(ph[0]),
                                   DirectX::PackedVector::XMConvertHalfToFloat(ph[1]),
                                   DirectX::PackedVector::XMConvertHalfToFloat(ph[2]) };
                    }
                    const RE::NiPoint3  preMorph = rawPos;
                    const bool          mapped =
                        !shapeIndexed && p.vertexMap && i < p.vertices;
                    const std::uint32_t shapeIndex = mapped ? p.vertexMap[i] : i;
                    if (!a_morph.empty() && shapeIndex < a_morph.size()) {
                        const auto& d = a_morph[shapeIndex];
                        rawPos.x += d[0];
                        rawPos.y += d[1];
                        rawPos.z += d[2];
                    }
                    const std::uint32_t normalKey =
                        (shapeIndexed || mapped) ? shapeIndex : base + i;
                    const RE::NiPoint3 pos = a_cand.transform * rawPos;
                    PreviewVertex out{};
                    out.Px = pos.x;
                    out.Py = pos.y;
                    out.Pz = pos.z;
                    IncludeBoundsPoint(boundsMin, boundsMax, haveBounds, pos);
                    if (hasUV) {
                        const auto* uv =
                            reinterpret_cast<const std::uint16_t*>(v + uvOffset);
                        out.U = DirectX::PackedVector::XMConvertHalfToFloat(uv[0]);
                        out.V = DirectX::PackedVector::XMConvertHalfToFloat(uv[1]);
                    }
                    if (hasNrm) {
                        const std::uint8_t* n  = v + nrmOffset;
                        const RE::NiPoint3  tn = TransformNormal(
                            a_cand.transform, (n[0] / 255.0f) * 2.0f - 1.0f,
                            (n[1] / 255.0f) * 2.0f - 1.0f, (n[2] / 255.0f) * 2.0f - 1.0f);
                        out.Nx = tn.x;
                        out.Ny = tn.y;
                        out.Nz = tn.z;
                    }
                    if (hasCol) {
                        if (takesCol) {
                            out.R = v[colOffset] / 255.0f;
                            out.G = v[colOffset + 1] / 255.0f;
                            out.B = v[colOffset + 2] / 255.0f;
                        }
                        out.A = v[colOffset + 3] / 255.0f;
                    }
                    if (collectNormals) {
                        basePositions.push_back(a_cand.transform * preMorph);
                        shapeIndexOf.push_back(normalKey);
                        hadNormal.push_back(hasNrm ? std::uint8_t{ 1 }
                                                   : std::uint8_t{ 0 });
                    }
                    vertices.push_back(out);
                }
                for (std::uint32_t t = 0; t < safeTriangles * 3u; ++t) {
                    const std::uint32_t idx = p.triList[t];
                    indices.push_back(base + (idx < vertCount ? idx : 0u));
                }
            }

            if (collectNormals) {
                MorphNormalReport report{};
                MeasureAndCorrectMorphedNormals(vertices, indices, basePositions,
                                                shapeIndexOf, hadNormal, true, report);
            }

            if (!BuildBuffers(a_device, vertices, indices, a_out)) {
                return false;
            }
            if (haveBounds) {
                a_out.BoundsMin  = boundsMin;
                a_out.BoundsMax  = boundsMax;
                a_out.HaveBounds = true;
            }
            return true;
        }

        [[nodiscard]] GeometryCandidate PlaceAtBindPose(const GeometryCandidate& a_cand,
                                                        RE::NiSkinInstance* a_skin,
                                                        bool          a_headCorrected,
                                                        ExtractStats& a_stats) {
            GeometryCandidate placed = a_cand;
            std::vector<SkinBindPose::Transform> products;
            CollectBindProducts(a_skin, products);
            const auto decision = SkinBindPose::Decide(products);
            if (a_headCorrected) {
                if (decision.verdict == SkinBindPose::Verdict::kApply) {
                    ++a_stats.bindDeferred;
                }
            } else if (decision.verdict == SkinBindPose::Verdict::kApply) {
                placed.transform = FromPure(decision.correction);
                ++a_stats.bindCorrected;
            } else if (decision.verdict == SkinBindPose::Verdict::kPosed) {
                ++a_stats.bindPosed;
            }
            return placed;
        }

        // ---- the fourth source path: a legacy shape's own arrays ---------

        bool BuildFromLegacyGeometry(ID3D11Device* a_device, const GeometryCandidate& a_cand,
                                     RE::NiGeometryData& a_data, RenderMesh& a_out,
                                     std::span<const std::array<float, 3>> a_morph) {
            const auto  vertexCount = static_cast<std::uint32_t>(a_data.vertices);
            const auto* positions   = a_data.vertex;
            if (vertexCount == 0 || !positions) {
                return false;
            }
            const auto* normals = a_data.normal;
            const auto* uvs     = a_data.texture;

            if (!RttiChainNames(&a_data, "NiTriShapeData")) {
                return false;
            }
            const std::uint32_t  points    = LegacyGeometry::NumTrianglePoints(&a_data);
            const std::uint16_t* triangles = LegacyGeometry::Triangles(&a_data);
            if (points < 3 || !triangles) {
                return false;
            }
            constexpr std::uint32_t kMaxPoints = 3u * 4'000'000u;
            const std::uint32_t     safePoints = (std::min)(points, kMaxPoints);

            std::vector<PreviewVertex> vertices(vertexCount);
            std::array<float, 3>       boundsMin{};
            std::array<float, 3>       boundsMax{};
            bool                       haveBounds = false;

            const bool                 collectNormals = !normals || !a_morph.empty();
            std::vector<RE::NiPoint3>  basePositions;
            std::vector<std::uint32_t> shapeIndexOf;
            std::vector<std::uint8_t>  hadNormal;
            if (collectNormals) {
                basePositions.reserve(vertexCount);
                shapeIndexOf.reserve(vertexCount);
                hadNormal.reserve(vertexCount);
            }

            for (std::uint32_t i = 0; i < vertexCount; ++i) {
                RE::NiPoint3 raw = positions[i];
                const RE::NiPoint3 preMorph = raw;
                if (!a_morph.empty() && i < a_morph.size()) {
                    const auto& d = a_morph[i];
                    raw.x += d[0];
                    raw.y += d[1];
                    raw.z += d[2];
                }
                const RE::NiPoint3 pos = a_cand.transform * raw;
                PreviewVertex&     out = vertices[i];
                out.Px = pos.x;
                out.Py = pos.y;
                out.Pz = pos.z;
                IncludeBoundsPoint(boundsMin, boundsMax, haveBounds, pos);
                if (uvs) {
                    out.U = uvs[i].x;
                    out.V = uvs[i].y;
                }
                if (normals) {
                    const RE::NiPoint3 tn = TransformNormal(a_cand.transform, normals[i].x,
                                                            normals[i].y, normals[i].z);
                    out.Nx = tn.x;
                    out.Ny = tn.y;
                    out.Nz = tn.z;
                }
                if (collectNormals) {
                    basePositions.push_back(a_cand.transform * preMorph);
                    shapeIndexOf.push_back(i);
                    hadNormal.push_back(normals ? std::uint8_t{ 1 } : std::uint8_t{ 0 });
                }
            }

            std::vector<std::uint32_t> indices;
            indices.reserve(safePoints);
            for (std::uint32_t t = 0; t < safePoints; ++t) {
                const std::uint32_t idx = triangles[t];
                indices.push_back(idx < vertexCount ? idx : 0u);
            }

            if (collectNormals) {
                MorphNormalReport report{};
                MeasureAndCorrectMorphedNormals(vertices, indices, basePositions,
                                                shapeIndexOf, hadNormal, true, report);
            }

            if (!BuildBuffers(a_device, vertices, indices, a_out)) {
                return false;
            }
            if (haveBounds) {
                a_out.BoundsMin  = boundsMin;
                a_out.BoundsMax  = boundsMax;
                a_out.HaveBounds = true;
            }
            return true;
        }

        // ---- one geometry, end to end ------------------------------------

        bool ExtractOne(ID3D11Device* a_device, ID3D11DeviceContext* a_ctx,
                        const GeometryCandidate& a_cand, RenderMesh& a_out,
                        ExtractStats& a_stats, bool a_headPartScene,
                        bool a_greyBody, bool a_keepEffect, bool a_keepBlend,
                        bool a_filtersExempt, bool a_headCorrected,
                        std::span<const std::array<float, 3>> a_morph) {
            auto* geometry = a_cand.geometry;
            RE::NiProperty* shaderProp = nullptr;
            RE::NiProperty* alphaProp  = nullptr;
            if (geometry) {
                auto& geomRt = geometry->GetGeometryRuntimeData();
                shaderProp   = geomRt.shaderProperty.get();
                alphaProp    = geomRt.alphaProperty.get();
            } else if (a_cand.legacy) {
                shaderProp = LegacyGeometry::ShaderProperty(a_cand.legacy);
                alphaProp  = LegacyGeometry::AlphaProperty(a_cand.legacy);
            } else {
                return false;
            }

            const bool isEffect =
                netimmerse_cast<RE::BSEffectShaderProperty*>(shaderProp) != nullptr;
            if (isEffect && !a_keepEffect) {
                ++a_stats.effectSkipped;
                return false;
            }

            if (!a_keepEffect) {
                // The blend skip yields first. It is the weakest of the three
                // signals, so the rescue's first rung puts exactly these back.
                if (auto* const blend = netimmerse_cast<RE::NiAlphaProperty*>(alphaProp);
                    !a_keepBlend && blend && PreviewFilter::IsOverlayBlend(
                                 blend->GetAlphaBlending(), blend->GetAlphaTesting(),
                                 static_cast<int>(blend->GetSrcBlendMode()),
                                 static_cast<int>(blend->GetDestBlendMode()))) {
                    ++a_stats.blendSkipped;
                    return false;
                }
                if (PreviewFilter::IsFxName(PreviewGrid::FoldPath(a_cand.namePath))) {
                    ++a_stats.fxNameSkipped;
                    return false;
                }
            }

            if (a_headPartScene) {
                auto* lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(shaderProp);
                if (!lighting) {
                    ++a_stats.effectSkipped;
                    return false;
                }
                // The UBE eye "outer" layer blends additively; the standard
                // blend state renders that as a dark shell over the iris.
                // Only one with no alpha test to shape it, as a hair's bangs blended some other way but cut are drawn solid by
                // their cut, and were left out with it
                if (auto* const blend = netimmerse_cast<RE::NiAlphaProperty*>(alphaProp);
                    blend && PreviewFilter::IsOverlayBlend(
                                 blend->GetAlphaBlending(), blend->GetAlphaTesting(),
                                 static_cast<int>(blend->GetSrcBlendMode()),
                                 static_cast<int>(blend->GetDestBlendMode()))) {
                    ++a_stats.blendSkipped;
                    return false;
                }
            }

            // A face in an item's NIF is left out. Skin, like the bare feet a pair of sandals carries, is kept and drawn grey
            // like the mannequin, as without it the item shows a gap where the body should be
            bool greyBody = a_greyBody;
            if (!a_headPartScene && !a_filtersExempt) {
                using SFlag = RE::BSShaderProperty::EShaderPropertyFlag;
                auto* lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(shaderProp);
                if (lighting && lighting->flags.any(SFlag::kFace)) {
                    ++a_stats.faceFiltered;
                    return false;
                }
                if (lighting && lighting->flags.any(SFlag::kFaceGenRGBTint)) {
                    greyBody = true;
                }
            }

            if (!geometry) {
                auto* data = LegacyGeometry::ModelData(a_cand.legacy);
                if (!data) {
                    return false;
                }
                const GeometryCandidate placed = PlaceAtBindPose(
                    a_cand, LegacyGeometry::SkinInstance(a_cand.legacy), a_headCorrected,
                    a_stats);
                if (!BuildFromLegacyGeometry(a_device, placed, *data, a_out, a_morph)) {
                    ++a_stats.legacyDeclined;
                    if (a_stats.legacyDeclined <= 4) {
                        const auto* rtti = a_cand.legacy->GetRTTI();
                        ReportLegacyGeometry(a_cand.legacy, a_cand.namePath,
                                             rtti ? rtti->GetName() : nullptr);
                    }
                    return false;
                }
                ++a_stats.legacyPath;
                AssignMaterial(ResolveMaterialFrom(shaderProp, alphaProp, a_stats, greyBody),
                               a_out);
                if (isEffect) {
                    ForceOpaque(a_out);
                    ++a_stats.effectKept;
                }
                return true;
            }

            auto&          geomRt = geometry->GetGeometryRuntimeData();
            SourceGeometry source;
            source.RendererGeometry = geomRt.rendererData;
            source.Transform        = a_cand.transform;

            if (auto* triShape = geometry->AsTriShape()) {
                auto& triRt = triShape->GetTrishapeRuntimeData();
                source.VertexStride  = geomRt.vertexDesc.GetSize();
                source.VertexCount   = triRt.vertexCount;
                source.TriangleCount = triRt.triangleCount;
                source.PositionOffset =
                    geomRt.vertexDesc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION);
                source.UVOffset =
                    geomRt.vertexDesc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_TEXCOORD0);
                source.NormalOffset =
                    geomRt.vertexDesc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_NORMAL);
                source.ColourOffset =
                    geomRt.vertexDesc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_COLOR);
                source.FullPrecision =
                    PositionIsFullFloat(geomRt.vertexDesc, source.PositionOffset);
                source.DynamicPositions = GetDynamicPositions(triShape, source.VertexCount);
            }

            if (!source.RendererGeometry) {
                auto* skin = geomRt.skinInstance.get();
                auto* part = skin ? skin->skinPartition.get() : nullptr;
                if (!part || part->numPartitions == 0) {
                    return false;
                }
                ++a_stats.skinPath;
                const GeometryCandidate placed =
                    PlaceAtBindPose(a_cand, skin, a_headCorrected, a_stats);
                // The dynamic positions ride in from the shape: a dynamic tri
                // shape's positions live there, not in the partition buffer. A copy, taken under its lock
                const auto dynamicPositions =
                    GetDynamicPositions(geometry->AsTriShape(), part->vertexCount);
                if (!BuildFromSkinPartition(a_device, placed, *part, dynamicPositions,
                                            a_out, a_stats, a_morph)) {
                    return false;
                }
                AssignMaterial(ResolveMaterial(geometry, a_stats, greyBody), a_out);
                if (isEffect) {
                    ForceOpaque(a_out);
                    ++a_stats.effectKept;
                }
                return true;
            }
            ++a_stats.rendererPath;

            // Fallbacks Wardrobe also applies: a NIF that declares no counts
            // gets them from the buffers themselves (already clamped there).
            auto* srcVb =
                reinterpret_cast<ID3D11Buffer*>(source.RendererGeometry->vertexBuffer);
            auto* srcIb =
                reinterpret_cast<ID3D11Buffer*>(source.RendererGeometry->indexBuffer);
            if (source.VertexStride > 0 && source.VertexCount == 0 && srcVb) {
                D3D11_BUFFER_DESC desc{};
                srcVb->GetDesc(&desc);
                source.VertexCount = desc.ByteWidth / source.VertexStride;
            }
            if (source.TriangleCount == 0 && srcIb) {
                D3D11_BUFFER_DESC desc{};
                srcIb->GetDesc(&desc);
                source.TriangleCount =
                    (desc.ByteWidth / sizeof(std::uint16_t)) / 3;
            }
            source.HasPosition =
                geomRt.vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_VERTEX);
            source.HasUV = geomRt.vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_UV);
            source.HasNormal =
                geomRt.vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_NORMAL);
            source.HasColour =
                geomRt.vertexDesc.HasFlag(RE::BSGraphics::Vertex::Flags::VF_COLORS);
            source.TakesColour = source.HasColour && TakesVertexColours(geometry);

            if (!BuildFromRendererData(a_device, a_ctx, source, a_out)) {
                return false;
            }
            AssignMaterial(ResolveMaterial(geometry, a_stats, greyBody), a_out);
            if (isEffect) {
                ForceOpaque(a_out);
                ++a_stats.effectKept;
            }
            return true;
        }

        // Everything after the load is a bare dereference of memory whose shape a third party chose, so the whole
        // per-geometry body sits under SEH, not just the parse
        __declspec(noinline) bool ExtractOneSEH(ID3D11Device* a_device,
                                                ID3D11DeviceContext* a_ctx,
                                                const GeometryCandidate* a_cand,
                                                RenderMesh* a_out, ExtractStats* a_stats,
                                                std::uint32_t* a_code,
                                                bool a_headPartScene,
                                                bool a_greyBody,
                                                bool a_keepEffect,
                                                bool a_keepBlend,
                                                bool a_filtersExempt,
                                                bool a_headCorrected,
                                                const std::array<float, 3>* a_morph,
                                                std::size_t a_morphCount) {
            *a_code = 0;
            __try {
                return ExtractOne(a_device, a_ctx, *a_cand, *a_out, *a_stats,
                                  a_headPartScene, a_greyBody, a_keepEffect, a_keepBlend,
                                  a_filtersExempt, a_headCorrected,
                                  std::span<const std::array<float, 3>>(a_morph,
                                                                       a_morphCount));
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                *a_code = static_cast<std::uint32_t>(GetExceptionCode());
                return false;
            }
        }
    }  // namespace

    bool Extract(ID3D11Device* a_device, ID3D11DeviceContext* a_ctx,
                 RE::NiAVObject* a_root, std::vector<RenderMesh>& a_out,
                 ExtractStats& a_stats, std::uint32_t a_slotMask,
                 bool a_headPartScene,
                 const std::vector<PreviewGrid::TextureSwapEntry>* a_swaps,
                 std::string_view a_modelPath,
                 const PreviewScopes::ScopeSet* a_scopes, bool a_mannequin,
                 bool a_mannequinHead, bool a_mannequinFeet,
                 const NodeAnchor* a_alignTo, NodeAnchor* a_anchorOut,
                 bool a_keepEffect, bool a_bodySubject,
                 std::span<const ShapeMorph> a_morphs, bool a_texturedBody,
                 bool a_keepBlend) {
        std::vector<std::string>      foldedShapes;
        std::vector<std::string_view> shapeViews;
        foldedShapes.reserve(a_morphs.size());
        shapeViews.reserve(a_morphs.size());
        for (const auto& m : a_morphs) {
            foldedShapes.push_back(PreviewGrid::FoldPath(m.shape));
        }
        for (const auto& s : foldedShapes) {
            shapeViews.emplace_back(s);
        }
        const bool filtersExempt = a_mannequin || a_bodySubject;
        // Grey by not asking for a diffuse (ResolveMaterial), unless this
        // subject is being photographed for its skin.
        const bool greyBody = (a_mannequin || a_bodySubject) && !a_texturedBody;
        bool swapsByName = false;
        if (a_swaps) {
            for (const auto& e : *a_swaps) {
                if (!e.whenTex0Name.empty()) {
                    swapsByName = true;
                    break;
                }
            }
        }
        if (!a_device || !a_ctx || !a_root) {
            return false;
        }
        std::vector<GeometryCandidate> candidates;
        std::uint32_t                  legacy = 0;
        CollectGeometries(a_root, std::string{}, false, RE::NiTransform{}, candidates,
                          legacy);
        a_stats.legacyGeometry += legacy;

        if (a_anchorOut) {
            FindHeadAnchor(a_root, RE::NiTransform{}, *a_anchorOut);
        }
        // The shapes' mean height, from their bounds, for telling where a model's art already sits
        // Where a shape's middle sits, up and down, in the model: its bound's centre through the shape's own transform. Its scale too, as
        // some hair is authored a tenth size under a shape scaled by 10 (evg's ponytail base and bangs), whose bare centre reads ~12 for a
        // shape that sits at the head, ~120
        const auto shapeMidZ = [](const GeometryCandidate& a_cand, float& a_z) -> bool {
            if (!a_cand.geometry) {
                return false;
            }
            const auto& bound = a_cand.geometry->GetModelData().modelBound;
            if (!(bound.radius > 0.0f)) {
                return false;
            }
            const auto& t = a_cand.transform;
            a_z = t.translate.z + t.scale * (t.rotate.entry[2][0] * bound.center.x + t.rotate.entry[2][1] * bound.center.y +
                                             t.rotate.entry[2][2] * bound.center.z);
            return true;
        };

        const auto meanShapeZ = [&]() -> std::optional<float> {
            float       zSum = 0.0f;
            std::size_t n    = 0;
            for (const auto& cand : candidates) {
                if (float z = 0.0f; shapeMidZ(cand, z)) {
                    zSum += z;
                    ++n;
                }
            }
            if (n == 0) {
                return std::nullopt;
            }
            return zSum / static_cast<float>(n);
        };

        // The geometry test must not hide behind "HAS NO SKELETON"
        bool headCorrected = false;
        if (a_alignTo && a_alignTo->valid) {
            NodeAnchor mine;
            FindHeadAnchor(a_root, RE::NiTransform{}, mine);
            bool movedBySkeleton = false;
            if (mine.valid) {
                const float dx = a_alignTo->x - mine.x;
                const float dy = a_alignTo->y - mine.y;
                const float dz = a_alignTo->z - mine.z;
                // Not when the art already sits at the mannequin's head and only the model's own head node is elsewhere, as some
                // hair carries its node apart from its strands, and moving them by it lifted the hair clear above the head
                const auto mean       = meanShapeZ();
                const bool artAtHead  = mean && std::abs(*mean - a_alignTo->z) < std::abs(*mean - mine.z);
                if (!artAtHead && PreviewFilter::ShouldAlignToHead(dx, dy, dz)) {
                    for (auto& cand : candidates) {
                        cand.transform.translate.x += dx;
                        cand.transform.translate.y += dy;
                        cand.transform.translate.z += dz;
                    }
                    ++a_stats.aligned;
                    movedBySkeleton = true;
                    headCorrected   = true;
                }
            }
            // Shape by shape, as one NIF can carry both: head-local layers (near 0) lifted onto the head, and those already authored at
            // the head left where they are, e.g. modular SMP hair whose physics strands sit at the head and its base layers at 0, which
            // the model's mean put nearer 0 and so lifted the strands clear above the head
            if (!movedBySkeleton && (a_headPartScene || a_mannequinHead)) {
                bool lifted = false;
                for (auto& cand : candidates) {
                    float z = cand.transform.translate.z;
                    shapeMidZ(cand, z);
                    if (std::abs(z) < std::abs(z - a_alignTo->z)) {
                        cand.transform.translate.x += a_alignTo->x;
                        cand.transform.translate.y += a_alignTo->y;
                        cand.transform.translate.z += a_alignTo->z;
                        lifted = true;
                    }
                }
                if (lifted) {
                    ++a_stats.aligned;
                    headCorrected = true;
                }
            }
        }

        const std::string foldedModel =
            a_scopes ? PreviewGrid::FoldPath(a_modelPath) : std::string{};

        const std::size_t before = a_out.size();
        // The swap SRVs, loaded once per entry and shared by every mesh the
        // entry paints (an eye TNAM covers the whole model).
        std::unordered_map<const PreviewGrid::TextureSwapEntry*,
                           Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>>
            swapSrvs;
        std::unordered_map<const PreviewGrid::TextureSwapEntry*,
                           Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>>
            swapNormals;  // and their normal maps alike
        std::uint32_t swapIndex = 0;
        for (std::size_t candIndex = 0; candIndex < candidates.size(); ++candIndex) {
            const auto&         cand      = candidates[candIndex];
            const std::uint32_t thisIndex = swapIndex;
            if (cand.geometry) {
                ++swapIndex;
            }
            std::string tex0Name;
            if (swapsByName && cand.geometry) {
                auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                    cand.geometry->GetGeometryRuntimeData()
                        .shaderProperty
                        .get());
                auto* const material =
                    prop ? static_cast<RE::BSLightingShaderMaterialBase*>(prop->material)
                         : nullptr;
                const char* tex0 =
                    material && material->textureSet
                        ? material->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse)
                        : nullptr;
                if (tex0 && *tex0) {
                    tex0Name = SkinPlan::FileName(tex0);
                }
            }
            const auto* swap = (a_swaps && cand.geometry)
                                   ? PreviewGrid::SwapFor(*a_swaps, thisIndex, tex0Name)
                                   : nullptr;
            ++a_stats.geometries;
            if (cand.hidden) {
                ++a_stats.nodeCulled;
                continue;
            }
            const auto             folded = PreviewGrid::FoldPath(cand.namePath);
            const auto             slash  = folded.rfind('/');
            const std::string_view leaf =
                slash == std::string::npos
                    ? std::string_view{ folded }
                    : std::string_view{ folded }.substr(slash + 1);
            const bool handsHidden = !filtersExempt && PreviewFilter::IsHandsLeaf(leaf) &&
                                     (a_slotMask & PreviewFilter::kHandsSlotBit) == 0;
            const bool feetHidden = !filtersExempt && PreviewFilter::IsFeetLeaf(leaf) &&
                                    (a_slotMask & PreviewFilter::kFeetSlotBit) == 0;
            // The authored per-path fixups, asked before the built-in name
            // rules so a Show can rescue what they over-match.
            const auto verdict =
                a_scopes ? PreviewScopes::VerdictFor(*a_scopes, foldedModel, folded)
                         : PreviewScopes::Verdict::kNoOpinion;
            if (verdict == PreviewScopes::Verdict::kHide) {
                ++a_stats.scopeFiltered;
                continue;
            }
            const bool rescued = verdict == PreviewScopes::Verdict::kShow;
            if ((!rescued && PreviewFilter::PathHasHelperToken(folded)) ||
                (!filtersExempt && PreviewFilter::IsEmbeddedBodyLeaf(leaf)) ||
                PreviewFilter::IsPhysicsProxyLeaf(leaf) || PreviewFilter::IsBloodLeaf(leaf) || handsHidden ||
                feetHidden) {
                ++a_stats.nameFiltered;
                continue;
            }
            const auto choice = PreviewFilter::ChooseShapeMorph(shapeViews, leaf);
            if (choice.drop) {
                ++a_stats.nameFiltered;
                continue;
            }
            const auto morph = choice.index == PreviewFilter::kNoShapeMorph
                                   ? std::span<const std::array<float, 3>>{}
                                   : a_morphs[choice.index].deltas;
            RenderMesh    mesh;
            std::uint32_t code = 0;
            if (ExtractOneSEH(a_device, a_ctx, &cand, &mesh, &a_stats, &code,
                              a_headPartScene, greyBody,
                              a_keepEffect, a_keepBlend, filtersExempt, headCorrected,
                              morph.data(), morph.size())) {
                if (swap) {
                    if (swap->texPaths[0].empty()) {
                        mesh.Diffuse.Reset();
                        ++a_stats.swapApplied;
                    } else {
                        auto it = swapSrvs.find(swap);
                        if (it == swapSrvs.end()) {
                            it = swapSrvs.emplace(swap, LoadSwapTexture(*swap, 0))
                                     .first;
                        }
                        if (it->second) {
                            mesh.Diffuse = it->second;
                            ++a_stats.swapApplied;
                            // Its own normal map with it, as the shape's would draw another texture's relief over the new one.
                            // None when it has none, rather than the old
                            auto normal = swapNormals.find(swap);
                            if (normal == swapNormals.end()) {
                                normal = swapNormals.emplace(swap, LoadSwapTexture(*swap, 1)).first;
                            }
                            mesh.NormalMap = normal->second;
                        } else {
                            ++a_stats.swapNoDiffuse;
                        }
                    }
                }
                mesh.Mannequin     = a_mannequin;
                mesh.MannequinHead = a_mannequinHead;
                mesh.MannequinFeet = a_mannequinFeet;
                mesh.MannequinHands = a_mannequin && folded.find("hand") != std::string::npos;  // e.g. femalehands_1.nif/handfemale3rd
                a_out.push_back(std::move(mesh));
                ++a_stats.extracted;
            } else if (code == 0) {
            } else {
                ++a_stats.faulted;
                spdlog::warn(
                    "MeshExtractor: geometry '{}' faulted with 0x{:08X} and was "
                    "skipped; the item should be recorded as a persistent failure.",
                    cand.namePath, code);
            }
        }
        return a_out.size() > before;
    }
}  // namespace OS::MeshExtractor
