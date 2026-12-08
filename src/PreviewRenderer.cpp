#include "PreviewRenderer.h"

#include "FuckCompat.h"
#include "FUCK/FUCK_ModelRender.h"  // FUCK::DrawMeshes
#include "PreviewFraming.h"

#include <DirectXMath.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

// The framing is Fitting Room's own; the drawing is FUCK's, which shares one look with RaceMenu Enhancer's portraits
namespace OS::PreviewRenderer {
    namespace {
        struct Camera {
            DirectX::XMFLOAT4X4 viewProj;
            DirectX::XMFLOAT3   eye;
            DirectX::XMFLOAT3   lightDir;
        };

        Camera FrameCamera(const std::array<float, 3>& a_min, const std::array<float, 3>& a_max,
                           PreviewFraming::Pose a_pose, std::optional<bool> a_headAtMax, bool a_fromBehind, float a_orbitDegrees,
                           bool a_tightFar = false) {
            const DirectX::XMFLOAT3 center{ (a_min[0] + a_max[0]) * 0.5f,
                                            (a_min[1] + a_max[1]) * 0.5f,
                                            (a_min[2] + a_max[2]) * 0.5f };
            auto frame = PreviewFraming::FrameFor(a_min, a_max, a_pose, a_headAtMax, a_fromBehind, a_orbitDegrees);
            // A ring's card ends just past the hand, so the other hand, behind it in line, is clipped away rather than drawn through
            if (a_tightFar) {
                frame.farZ = frame.distance + PreviewFraming::kRingFarReach;
            }

            const DirectX::XMFLOAT3 eyeDir{ frame.eyeDir.x, frame.eyeDir.y,
                                            frame.eyeDir.z };
            const DirectX::XMFLOAT3 up{ frame.up.x, frame.up.y, frame.up.z };
            const auto centerVec = DirectX::XMLoadFloat3(&center);
            const auto eye       = DirectX::XMVectorMultiplyAdd(
                DirectX::XMLoadFloat3(&eyeDir),
                DirectX::XMVectorReplicate(frame.distance), centerVec);
            // Right-handed, as the game's world is, so a ring's on the hand it's worn on rather than the picture being mirrored
            const auto view =
                DirectX::XMMatrixLookAtRH(eye, centerVec, DirectX::XMLoadFloat3(&up));
            const float fov = DirectX::XMConvertToRadians(PreviewFraming::kFovDegrees);
            const auto  proj =
                DirectX::XMMatrixPerspectiveFovRH(fov, 1.0f, frame.nearZ, frame.farZ);

            Camera out;
            DirectX::XMStoreFloat4x4(&out.viewProj, view * proj);
            DirectX::XMStoreFloat3(&out.eye, eye);
            out.lightDir = { frame.lightDir.x, frame.lightDir.y, frame.lightDir.z };
            return out;
        }

        double MsSince(std::chrono::steady_clock::time_point a_t0) {
            return std::chrono::duration<double, std::milli>(
                       std::chrono::steady_clock::now() - a_t0)
                .count();
        }
    }  // namespace

    bool RenderThumbnail(ID3D11Device* a_device, ID3D11DeviceContext* a_ctx,
                         const std::vector<MeshExtractor::RenderMesh>& a_meshes,
                         std::uint32_t a_size, PreviewFraming::Pose a_pose,
                         float a_bgLift, PreviewFraming::Crop a_crop, bool a_mayShowBack,
                         std::vector<std::uint8_t>& a_outRgba,
                         Timings& a_outTimings) {
        if (!a_device || !a_ctx || a_meshes.empty() || a_size == 0) {
            return false;
        }

        // Merged scene bounds for one camera fit, from the meshes that have
        // real bounds; a mesh with none inherits the union of the others.
        std::array<float, 3> bmin{ -15.0f, -15.0f, -15.0f };
        std::array<float, 3> bmax{ 15.0f, 15.0f, 15.0f };
        bool                 have = false;
        // The mannequin's box and the item's box, kept apart for the crop.
        std::array<float, 3> mannMin{}, mannMax{}, itemMin{}, itemMax{};
        bool                 haveMann = false;
        bool                 haveItem = false;
        std::array<float, 3> headMin{}, headMax{};
        bool                 haveHead = false;
        for (const auto& m : a_meshes) {
            if (!m.HaveBounds) {
                continue;
            }
            if (!have) {
                bmin = m.BoundsMin;
                bmax = m.BoundsMax;
                have = true;
            } else {
                for (int i = 0; i < 3; ++i) {
                    bmin[i] = (std::min)(bmin[i], m.BoundsMin[i]);
                    bmax[i] = (std::max)(bmax[i], m.BoundsMax[i]);
                }
            }
            const bool refPart =
                m.Mannequin && !m.MannequinHead && !m.MannequinFeet;
            auto&      hit = refPart ? haveMann : haveItem;
            auto&      mn  = refPart ? mannMin : itemMin;
            auto&      mx  = refPart ? mannMax : itemMax;
            if (m.Mannequin && !refPart) {
                if (m.MannequinHead) {
                    if (!haveHead) {
                        headMin  = m.BoundsMin;
                        headMax  = m.BoundsMax;
                        haveHead = true;
                    } else {
                        for (int i = 0; i < 3; ++i) {
                            headMin[i] = (std::min)(headMin[i], m.BoundsMin[i]);
                            headMax[i] = (std::max)(headMax[i], m.BoundsMax[i]);
                        }
                    }
                }
                continue;
            }
            if (!hit) {
                mn  = m.BoundsMin;
                mx  = m.BoundsMax;
                hit = true;
                continue;
            }
            for (int i = 0; i < 3; ++i) {
                mn[i] = (std::min)(mn[i], m.BoundsMin[i]);
                mx[i] = (std::max)(mx[i], m.BoundsMax[i]);
            }
        }
        // Worn on the back, like a backpack, it's sat behind the body, so it's shot from behind. Only in the unnamed slots, as a robe's
        // skirt or a hanging gauntlet sits as far back and is worn facing forward. Only below the
        // head, as long hair or a helmet's neck guard sits as far back and is still worn facing forward
        const float itemMidZ   = (itemMin[2] + itemMax[2]) * 0.5f;
        const float headFloorZ = haveHead ? headMin[2] : mannMax[2];
        const bool  fromBehind = a_mayShowBack && a_pose == PreviewFraming::Pose::kUpright && haveMann && haveItem && itemMidZ < headFloorZ &&
                                (itemMin[1] + itemMax[1]) * 0.5f <
                                    (mannMin[1] + mannMax[1]) * 0.5f - (mannMax[1] - mannMin[1]) * 0.15f;

        if (fromBehind) {
            // One window for everything worn on the back, a shield, a cloak or a pack, so they read as a set: head to thigh on the body,
            // its depth taking in the piece behind it
            const auto ref    = PreviewFraming::ReferenceBody(mannMin, mannMax);
            const auto window = PreviewFraming::Fractional(ref.first, ref.second, PreviewFraming::kBackView);
            bmin              = window.first;
            bmax              = window.second;
            bmin[1]           = (std::min)(bmin[1], itemMin[1]);
            bmax[1]           = (std::max)(bmax[1], itemMax[1]);
        } else if (a_pose == PreviewFraming::Pose::kEyes && !haveMann) {
            const auto cropped = PreviewFraming::EyeHalf(bmin, bmax);
            bmin               = cropped.first;
            bmax               = cropped.second;
        } else if (haveMann && haveItem) {
            const auto crop = a_crop == PreviewFraming::Crop::kWhole
                                  ? PreviewFraming::CropByHeight(
                                        mannMin[2],
                                        PreviewFraming::ReferenceBody(mannMin, mannMax)
                                            .second[2],
                                        itemMin[2], itemMax[2])
                                  : a_crop;
            const auto ref = PreviewFraming::ReferenceBody(mannMin, mannMax);
            const PreviewFraming::Box head{ headMin, headMax, haveHead };
            const PreviewFraming::Box item{ itemMin, itemMax, haveItem };
            const auto                window =
                PreviewFraming::WindowFor(ref.first, ref.second, crop, head, item);
            spdlog::debug(
                "PreviewRenderer: preview.boxes crop={} mann=({:.2f},{:.2f},{:.2f})"
                "..({:.2f},{:.2f},{:.2f}) ref z {:.2f}..{:.2f} item=({:.2f},{:.2f},"
                "{:.2f})..({:.2f},{:.2f},{:.2f}) head={} z {:.2f}..{:.2f} y {:.2f}"
                "..{:.2f} window z {:.2f}..{:.2f}",
                static_cast<int>(crop), mannMin[0], mannMin[1], mannMin[2], mannMax[0],
                mannMax[1], mannMax[2], ref.first[2], ref.second[2], itemMin[0],
                itemMin[1], itemMin[2], itemMax[0], itemMax[1], itemMax[2], haveHead,
                headMin[2], headMax[2], headMin[1], headMax[1], window.first[2],
                window.second[2]);
            bmin              = window.first;
            bmax              = window.second;
        }

        const auto renderStart = std::chrono::steady_clock::now();
        // A ring's card draws the hand alone, the rest of the mannequin left out of the picture though still framed by
        const bool ringCard = a_crop == PreviewFraming::Crop::kRing;

        std::vector<FUCK::MeshDraw> draws;
        draws.reserve(a_meshes.size());
        for (const auto& m : a_meshes) {
            if (ringCard && m.Mannequin && !m.MannequinHands) {
                continue;
            }
            FUCK::MeshDraw draw;
            draw.vertexBuffer     = m.VertexBuffer.Get();
            draw.indexBuffer      = m.IndexBuffer.Get();
            draw.indexCount       = m.IndexCount;
            draw.diffuse          = m.Diffuse.Get();
            draw.useAlpha         = m.UseAlpha;
            draw.blendAlpha       = m.BlendAlpha;
            draw.alpha            = m.MaterialAlpha;
            draw.cutoff           = m.AlphaCutoff;
            draw.specularStrength = m.SpecularStrength;
            draw.specularPower    = m.SpecularPower;
            draw.emissive[0]      = m.EmissiveColor[0];
            draw.emissive[1]      = m.EmissiveColor[1];
            draw.emissive[2]      = m.EmissiveColor[2];
            draw.emissiveStrength = m.EmissiveStrength;
            draw.useTint          = m.UseHairTint;
            // A card shows hair as its texture is, untinted: the colour a head part's material carries (a race default, or the
            // last character's) darkened some hairs to near black, and is no part of the style
            draw.tint[0]          = 1.0f;
            draw.tint[1]          = 1.0f;
            draw.tint[2]          = 1.0f;
            draw.twoSided         = m.TwoSided;
            draw.vertexColours    = true;
            draw.vertexAlpha      = m.VertexAlpha;
            draw.glow             = m.Glow.Get();
            draw.envMap           = m.EnvMap.Get();
            draw.envMask          = m.EnvMask.Get();
            draw.envMaskInAlpha   = m.EnvMaskInAlpha;
            draw.envScale         = m.EnvScale;
            draw.envUntinted      = m.EnvUntinted;
            draw.normalMap        = m.NormalMap.Get();
            draw.uvOffset[0]      = m.UvTransform[0];
            draw.uvOffset[1]      = m.UvTransform[1];
            draw.uvScale[0]       = m.UvTransform[2];
            draw.uvScale[1]       = m.UvTransform[3];
            if (m.Effect.on) {
                draw.effect = true;
                std::copy_n(m.Effect.colour.begin(), 4, draw.effectColour);
                draw.effectScale       = m.Effect.scale;
                draw.palette           = m.Effect.palette.Get();
                draw.paletteAlpha      = m.Effect.paletteAlpha;
                draw.falloff           = m.Effect.falloff;
                draw.falloffAngles[0]  = m.Effect.falloffData[0];
                draw.falloffAngles[1]  = m.Effect.falloffData[1];
                draw.falloffOpacity[0] = m.Effect.falloffData[2];
                draw.falloffOpacity[1] = m.Effect.falloffData[3];
                draw.additive          = m.Effect.additive;
            }
            draws.push_back(draw);
        }

        // Which end the item's head is at, for a pose that puts it at the top
        std::optional<bool> headAtMax;
        if (a_pose == PreviewFraming::Pose::kHeadEnd || a_pose == PreviewFraming::Pose::kHeadEndTurned ||
            a_pose == PreviewFraming::Pose::kShield || a_pose == PreviewFraming::Pose::kAmmo) {
            std::vector<std::array<float, 3>> points;
            for (const auto& m : a_meshes) {
                if (!m.Mannequin) {
                    points.insert(points.end(), m.Points.begin(), m.Points.end());
                }
            }
            headAtMax = PreviewFraming::HeadAtMax(bmin, bmax, points);
        }
        const auto camera   = FrameCamera(bmin, bmax, a_pose, headAtMax, fromBehind, ringCard    ? PreviewFraming::kRingOrbitDegrees
                                          : a_crop == PreviewFraming::Crop::kChest ? PreviewFraming::kChestOrbitDegrees
                                                                                   : 0.0f,
                                          ringCard);
        a_outRgba.resize(static_cast<std::size_t>(a_size) * a_size * 4u);

        FUCK::MeshDrawRequest request;
        request.meshes    = draws.data();
        request.meshCount = static_cast<std::uint32_t>(draws.size());
        std::memcpy(request.viewProj, &camera.viewProj, sizeof(request.viewProj));
        request.eye[0]       = camera.eye.x;
        request.eye[1]       = camera.eye.y;
        request.eye[2]       = camera.eye.z;
        request.lightDir[0]  = camera.lightDir.x;
        request.lightDir[1]  = camera.lightDir.y;
        request.lightDir[2]  = camera.lightDir.z;
        request.pixels       = a_size;
        request.supersample  = 3;  // a small piece's fine detail, an amulet's chain, holds up enlarged
        request.backdropLift = a_bgLift;
        request.exposure     = PreviewFraming::IsWeaponPose(a_pose) ? PreviewFraming::kWeaponExposure : PreviewFraming::kCardExposure;
        request.saturation   = PreviewFraming::kCardSaturation;
        request.contrast     = PreviewFraming::kCardContrast;
        request.rgba         = a_outRgba.data();
        const bool ok        = FUCK::DrawMeshes(request);

        a_outTimings.renderMs   = MsSince(renderStart);
        a_outTimings.readbackMs = 0.0;
        return ok;
    }
}  // namespace OS::PreviewRenderer
