#include "DyeTexture.h"
#include "GpuAccess.h"
#include "RendererData.h"

#include "DyeKey.h"      // the ramp half of the cache key, kept pure and tested
#include "DyeRamp.h"     // CutFor and WindowFor, the metal split's cut, tested
#include "DyeQuality.h"  // Which mip, how many bytes, has it settled
#include "EditorWindow.h"  // PumpPreviews, the preview grid's per-present tick
#include "Requip.h"        // Tick, the requip transition's per-present clock
#include "OutfitDye.h"   // QueueRepaint, armed when a build completes
#include "PreviewFrame.h"  // the preview grid's Present counter, bumped in the thunk
#include "Settings.h"    // the cache's VRAM budget and the two caps

#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace OS::DyeTexture {
    namespace {
        using RendererData = OS::RendererData;  // the SDK-typed mirror, RendererData.h

        constexpr char kCommon[] = R"(
float3 Recolour(float3 src, float3 tint)
{
    float lum = dot(src, float3(0.2126, 0.7152, 0.0722));
    float m   = max(max(tint.r, tint.g), max(tint.b, 1e-4));
    return lum * (tint / m);
}

float LumSpec(float3 c)
{
    return dot(c, float3(0.30, 0.59, 0.11));
}

float3 ClipColour(float3 c)
{
    float l = LumSpec(c);
    float n = min(min(c.r, c.g), c.b);
    float x = max(max(c.r, c.g), c.b);
    if (n < 0.0) {
        c = l + (c - l) * (l / max(l - n, 1e-5));
    }
    if (x > 1.0) {
        c = l + (c - l) * ((1.0 - l) / max(x - l, 1e-5));
    }
    return c;
}

float3 SetLum(float3 c, float l)
{
    return ClipColour(c + (l - LumSpec(c)));
}

float3 BlendCurve(float3 d, float3 t, uint flags)
{
    if ((flags & 2048u) != 0u) {
        return d * t;
    }
    if ((flags & 4096u) != 0u) {
        return 1.0 - (1.0 - d) * (1.0 - t);
    }
    if ((flags & 8192u) != 0u) {
        return lerp(2.0 * d * t, 1.0 - 2.0 * (1.0 - d) * (1.0 - t), step(0.5, d));
    }
    if ((flags & 16384u) != 0u) {
        return SetLum(t, LumSpec(d));
    }
    if ((flags & 32768u) != 0u) {
        return SetLum(d, LumSpec(t));
    }
    return d * d + 2.0 * t * d * (1.0 - d);
}

float3 RgbToHsv(float3 c)
{
    float4 k = float4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
    float4 p = lerp(float4(c.bg, k.wz), float4(c.gb, k.xy), step(c.b, c.g));
    float4 q = lerp(float4(p.xyw, c.r), float4(c.r, p.yzx), step(p.x, c.r));
    float d = q.x - min(q.w, q.y);
    return float3(abs(q.z + (q.w - q.y) / (6.0 * d + 1e-10)), d / (q.x + 1e-10), q.x);
}

float3 HsvToRgb(float3 c)
{
    float4 k = float4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    float3 p = abs(frac(c.xxx + k.xyz) * 6.0 - k.www);
    return c.z * lerp(k.xxx, saturate(p - k.xxx), c.y);
}

float3 BlendStops(float3 stopA, float3 stopB, float t, bool spectral)
{
    if (!spectral) {
        return lerp(stopA, stopB, t);
    }
    float3 a = RgbToHsv(stopA);
    float3 b = RgbToHsv(stopB);
    float dh = b.x - a.x;
    // The long arc, so the sweep passes through the hues BETWEEN the two stops
    // the other way round rather than the few degrees directly between them.
    dh = (dh > 0.0) ? dh - 1.0 : dh + 1.0;
    float h = frac(a.x + dh * t + 1.0);
    if (a.y < 1e-3) { h = frac(b.x + dh * (t - 1.0) + 1.0); }
    return HsvToRgb(float3(h, lerp(a.y, b.y, t), lerp(a.z, b.z, t)));
}

float3 RampAt(float3 src, float3 stopA, float3 stopB, float t, float sheen, bool spectral)
{
    float lum  = dot(src, float3(0.2126, 0.7152, 0.0722));
    float3 hue = BlendStops(stopA, stopB, t, spectral);
    float mA   = max(max(stopA.r, stopA.g), max(stopA.b, 1e-4));
    float mBlend = max(max(hue.r, hue.g), max(hue.b, 1e-4));
    // sheen 0 -> divide by the blend's own max (old, intensity-flat).
    // sheen 1 -> divide by stop A's max (the stops' brightness ratio survives).
    float mDiv = lerp(mBlend, mA, saturate(sheen));
    return saturate(lum * (hue / mDiv));
}

float RampTFromLuminance(float3 src, float lo, float hi)
{
    float lum = dot(src, float3(0.2126, 0.7152, 0.0722));
    return smoothstep(lo, max(hi, lo + 1e-4), lum);
}

float2 AutoWindow(float3 avgColour, float loMul, float hiMul)
{
    float m  = dot(avgColour, float3(0.2126, 0.7152, 0.0722));
    float lo = clamp(m * loMul, 0.0, 0.90);
    float hi = clamp(m * hiMul, lo + 0.02, 1.0);
    return float2(lo, hi);
}
)";

        constexpr char kShader[] = R"(
Texture2D<float4>   Src : register(t0);
Texture2D<float4>   Msk : register(t1);
RWTexture2D<float4> Dst : register(u0);

cbuffer Params : register(b0)
{
    float3 gTint;
    uint   gFlags;   // bit 0: sRGB on write.  bit 1: recolour.  bit 2: run the ramp
    uint   gSrcMip;
    float3 gStopB;   // the second stop, in the bytes pad[3] was already rounding to
    float  gRampLo;  // the ramp's window, from the INI
    float  gRampHi;
    float  gRampAxis;  // 0 elevation, 1 azimuth, 2 luminance (cube only)
    float  gSheen;     // 0 = intensity-flat (old), 1 = the stops' brightness ratio survives
    float  gIrisRadius;  // the derived disc: fraction of the marked region's short side
    float  gIrisSoft;    // its feather, either side of that radius
    float  gMaskBroad;   // coverage above which a mask is a region, not an iris
};

Buffer<float4> Disc : register(t2);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint w, h;
    Dst.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) { return; }

    float4 d = Src.Load(int3(id.xy, gSrcMip & 0xFFFFu));
    float3 o;
    if ((gFlags & 32u) != 0u) {
        uint2 cell = id.xy >> 1;
        uint  h    = cell.x * 374761393u + cell.y * 668265263u;
        h          = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        float intensity = gTint.x;
        float isFlake   = step(1.0 - (0.02 + 0.06 * intensity), float(h & 0xFFFFu) / 65535.0);
        o = d.rgb;
        if (isFlake > 0.5) {
            float2 tilt = float2(float((h >> 4) & 0xFFu), float((h >> 12) & 0xFFu)) / 255.0;
            float3 n    = d.rgb * 2.0 - 1.0;
            n.xy += (tilt - 0.5) * (1.2 * intensity);
            n = normalize(n);
            o = n * 0.5 + 0.5;
        }
        Dst[id.xy] = float4(o, d.a);  // alpha is the spec mask; never touched
        return;
    }
    if ((gFlags & 16u) != 0u) {
        uint2 cell = id.xy >> 1;
        uint  h    = cell.x * 374761393u + cell.y * 668265263u;
        h          = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        float r         = float(h & 0xFFFFu) / 65535.0;
        float intensity = gTint.x;
        float isFlake   = step(1.0 - (0.02 + 0.06 * intensity), r);
        float body      = 1.0 - 0.45 * intensity;
        o = min(d.rgb * lerp(body, 1.6, isFlake), 1.0);
    } else {
        // ---- the PER-EYE SPLIT, bit 10 -----------------------------------
        float3 tint = gTint;
        if ((gFlags & 1024u) != 0u && float(id.x) + 0.5 >= 0.5 * float(w)) {
            tint = gStopB;
        }
        if ((gFlags & 2u) != 0u) {
            float lo = gRampLo;
            float hi = gRampHi;
            if ((gFlags & 64u) != 0u) {
                float2 w2 = AutoWindow(Src.Load(int3(0, 0, gSrcMip >> 16)).rgb, gRampLo,
                                       gRampHi);
                lo = w2.x;
                hi = w2.y;
            }
            o = ((gFlags & 4u) != 0u)
                    ? RampAt(d.rgb, tint, gStopB,
                             RampTFromLuminance(d.rgb, lo, hi), gSheen,
                             (gFlags & 8u) != 0u)
                    : Recolour(d.rgb, tint);
        } else {
            o = BlendCurve(d.rgb, tint, gFlags);
        }
    }
    // ---- the IRIS MASK, bit 7 ------------------------------------------
    if ((gFlags & 128u) != 0u) {
        uint mw, mh, mlv;
        Msk.GetDimensions(0u, mw, mh, mlv);
        float lodf = max(0.0, log2(max(float(mw) / float(w), 1.0)));
        uint  mmip = min(uint(lodf + 0.5), mlv - 1u);
        uint2 msz  = uint2(max(mw >> mmip, 1u), max(mh >> mmip, 1u));
        float2 uv  = (float2(id.xy) + 0.5) / float2(w, h);
        int2   mxy = int2(min(uint2(uv * float2(msz)), msz - 1u));
        float t = 1.0;
        if ((gFlags & 65536u) != 0u) {
            // ---- the METAL SPLIT, bit 16 (2026-09-04) ----------------------
            float4 ms  = Msk.Load(int3(mxy, mmip));
            float  v   = ((gFlags & 131072u) != 0u) ? ms.r : ms.a;
            float4 cut = Disc.Load(0);
            if (cut.w < 1.5) {
                t = 1.0;
            } else if (cut.y < gRampHi) {
                t = (cut.z >= 0.5) ? 1.0 : 0.0;
            } else {
                float c    = cut.x + saturate(gIrisRadius) * cut.y;
                float half = min(cut.y * gRampLo * 0.5, (c - cut.x) * 0.5);
                t = smoothstep(c - half, max(c + half, c - half + 1e-4), v);
            }
        } else {
            float maskA = Msk.Load(int3(mxy, mmip)).a;
            float meanA = Msk.Load(int3(0, 0, mlv - 1u)).a;
            t = (mlv < 4u || meanA > 0.5)
                    ? 1.0
                    : smoothstep(meanA * gRampLo,
                                 max(meanA * gRampHi, meanA * gRampLo + 1e-4),
                                 maskA);
            float4 disc = Disc.Load(0);
            if (disc.w > 0.5) {
                float d2 = length(uv - disc.xy);
                float r  = max(disc.z, 1e-4);
                t = 1.0 - smoothstep(r * (1.0 - gIrisSoft),
                                     max(r * (1.0 + gIrisSoft), r * (1.0 - gIrisSoft) + 1e-4),
                                     d2);
            }
        }
        float3 inside  = ((gFlags & 512u) != 0u) ? d.rgb : o;
        float3 outside = d.rgb;
        if ((gFlags & 256u) != 0u) {
            outside = ((gFlags & 2u) != 0u) ? Recolour(d.rgb, gStopB)
                                            : BlendCurve(d.rgb, gStopB, gFlags);
        }
        o = lerp(outside, inside, t);
    }
    if ((gFlags & 1u) != 0u) {
        float3 lo = o * 12.92;
        float3 hi = 1.055 * pow(max(o, 1e-5), 1.0 / 2.4) - 0.055;
        o = lerp(hi, lo, step(o, 0.0031308));
    }
    Dst[id.xy] = float4(o, d.a);
}
)";

        constexpr char kMaskShader[] = R"(
Texture2D<float4> Msk : register(t0);
RWBuffer<float4>  Out : register(u0);

cbuffer Params : register(b0)
{
    float3 gTint;
    uint   gFlags;
    uint   gSrcMip;
    float3 gStopB;
    float  gRampLo;
    float  gRampHi;
    float  gRampAxis;
    float  gSheen;
    float  gIrisRadius;
    float  gIrisSoft;
    float  gMaskBroad;
};

[numthreads(1, 1, 1)]
void main()
{
    uint w, h, lv;
    Msk.GetDimensions(0u, w, h, lv);
    Out[0] = float4(0.0, 0.0, 0.0, 0.0);

    // ---- the METAL SPLIT, bit 16 (2026-09-04) ----------------------------
    if ((gFlags & 65536u) != 0u) {
        uint mip = 0u;
        while (mip + 1u < lv && max(w >> mip, h >> mip) > 256u) { mip += 1u; }
        uint2 sz   = uint2(max(w >> mip, 1u), max(h >> mip, 1u));
        uint2 step = max(sz / 64u, uint2(1u, 1u));
        uint hist[32];
        for (uint i = 0u; i < 32u; i += 1u) { hist[i] = 0u; }
        uint  n   = 0u;
        float sum = 0.0;
        for (uint y = 0u; y < sz.y; y += step.y) {
            for (uint x = 0u; x < sz.x; x += step.x) {
                float4 s = Msk.Load(int3(int(x), int(y), int(mip)));
                float  v = ((gFlags & 131072u) != 0u) ? s.r : s.a;
                uint   b = min(uint(saturate(v) * 32.0), 31u);
                hist[b] += 1u;
                n += 1u;
                sum += v;
            }
        }
        if (n == 0u) { return; }
        float mean = sum / float(n);
        float mt = 0.0;
        for (uint i = 0u; i < 32u; i += 1u) { mt += float(hist[i]) * ((float(i) + 0.5) / 32.0); }
        mt /= float(n);
        float bestVar = 0.0;
        float bestMu0 = 0.0;
        float bestGap = 0.0;
        float w0 = 0.0;
        float m0 = 0.0;
        for (uint i = 0u; i < 31u; i += 1u) {
            float p = float(hist[i]) / float(n);
            float c = (float(i) + 0.5) / 32.0;
            w0 += p;
            m0 += p * c;
            if (w0 <= 0.0 || w0 >= 1.0) { continue; }
            float w1  = 1.0 - w0;
            float mu0 = m0 / w0;
            float mu1 = (mt - m0) / w1;
            float bv  = w0 * w1 * (mu0 - mu1) * (mu0 - mu1);
            if (bv > bestVar) {
                bestVar = bv;
                bestMu0 = mu0;
                bestGap = mu1 - mu0;
            }
        }
        float cutAt = bestMu0 + saturate(gIrisRadius) * bestGap;
        uint  above = 0u;
        for (uint i = 0u; i < 32u; i += 1u) {
            if ((float(i) + 0.5) / 32.0 >= cutAt) { above += hist[i]; }
        }
        float frac = float(above) / float(n);
        Out[0] = float4(bestMu0, bestGap, mean, 2.0 + saturate(frac) * 0.5);
        return;
    }

    if (lv < 4u) { return; }               // no mip chain, no mean to read

    uint mip = 0u;
    while (mip + 1u < lv && max(w >> mip, h >> mip) > 64u) { mip += 1u; }
    uint2 sz = uint2(max(w >> mip, 1u), max(h >> mip, 1u));
    float meanA = Msk.Load(int3(0, 0, lv - 1u)).a;

    uint  covered = 0u;
    uint4 box = uint4(sz.x, sz.y, 0u, 0u);   // minX minY maxX maxY
    for (uint y = 0u; y < sz.y; y += 1u) {
        for (uint x = 0u; x < sz.x; x += 1u) {
            if (Msk.Load(int3(int(x), int(y), int(mip))).a > meanA) {
                covered += 1u;
                box.x = min(box.x, x); box.y = min(box.y, y);
                box.z = max(box.z, x); box.w = max(box.w, y);
            }
        }
    }
    if (covered == 0u) { return; }
    float coverage = float(covered) / float(sz.x * sz.y);
    if (coverage <= gMaskBroad) { return; }  // already an iris; the alpha is used as-is

    float2 lo = (float2(box.xy)) / float2(sz);
    float2 hi = (float2(box.zw) + 1.0) / float2(sz);
    float2 centre = (lo + hi) * 0.5;
    float  side   = min(hi.x - lo.x, hi.y - lo.y);
    Out[0] = float4(centre, side * gIrisRadius, 1.0);
}
)";

        constexpr char kCubeShader[] = R"(
Texture2DArray<float4>   Src : register(t0);
RWTexture2DArray<float4> Dst : register(u0);

cbuffer Params : register(b0)
{
    float3 gTint;
    uint   gFlags;
    uint   gSrcMip;
    float3 gStopB;
    float  gRampLo;
    float  gRampHi;
    float  gRampAxis;
    float  gSheen;  // 0 = intensity-flat (old), 1 = the stops' brightness ratio survives
    float  gIrisRadius;
    float  gIrisSoft;
    float  gMaskBroad;
};

// Which DIRECTION a cube texel stands for. Standard D3D cube face layout:
// +X, -X, +Y, -Y, +Z, -Z in slice order.
float3 CubeTexelDir(uint3 id, uint w, uint h)
{
    float2 uv = (float2(id.xy) + 0.5) / float2(w, h) * 2.0 - 1.0;
    float u = uv.x;
    float v = uv.y;
    if (id.z == 0) { return normalize(float3( 1.0,   -v,   -u)); }
    if (id.z == 1) { return normalize(float3(-1.0,   -v,    u)); }
    if (id.z == 2) { return normalize(float3(   u,  1.0,    v)); }
    if (id.z == 3) { return normalize(float3(   u, -1.0,   -v)); }
    if (id.z == 4) { return normalize(float3(   u,   -v,  1.0)); }
    return normalize(float3(-u, -v, -1.0));
}

float RampTFromDirection(float3 dir, float lo, float hi, float axis)
{
    float k = (axis < 0.5) ? dir.y
                           : dir.x * rsqrt(max(dot(dir.xz, dir.xz), 1e-6));
    return smoothstep(lo, max(hi, lo + 1e-4), saturate(k * 0.5 + 0.5));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint w, h, faces;
    Dst.GetDimensions(w, h, faces);
    if (id.x >= w || id.y >= h || id.z >= faces) { return; }

    float4 d = Src.Load(int4(id.xy, id.z, gSrcMip & 0xFFFFu));
    float lo = gRampLo;
    float hi = gRampHi;
    if ((gFlags & 64u) != 0u) {
        float2 aw = AutoWindow(Src.Load(int4(0, 0, 0, gSrcMip >> 16)).rgb, gRampLo, gRampHi);
        lo = aw.x;
        hi = aw.y;
    }
    float t = (gRampAxis >= 1.5)
                  ? RampTFromLuminance(d.rgb, lo, hi)
                  : RampTFromDirection(CubeTexelDir(id, w, h), lo, hi, gRampAxis);
    float3 o = ((gFlags & 4u) != 0u)
                   ? RampAt(d.rgb, gTint, gStopB, t, gSheen, (gFlags & 8u) != 0u)
                   : Recolour(d.rgb, gTint);
    if ((gFlags & 1u) != 0u) {
        float3 lo = o * 12.92;
        float3 hi = 1.055 * pow(max(o, 1e-5), 1.0 / 2.4) - 0.055;
        o = lerp(hi, lo, step(o, 0.0031308));
    }
    Dst[id] = float4(o, d.a);
}
)";

        struct Params {
            float         tint[3]{ 0.5f, 0.5f, 0.5f };
            std::uint32_t flags{ 0 };  // bit 0 sRGB, bit 1 hue blend
            std::uint32_t srcMip{ 0 };
            float stopB[3]{ 0.5f, 0.5f, 0.5f };
            float rampLo{ 0.15f };
            float rampHi{ 0.85f };
            float rampAxis{ 0.0f };
            float sheen{ 1.0f };
            float irisRadius{ 0.24f };
            float irisSoft{ 0.25f };
            float maskBroad{ 0.25f };
            float pad4{ 0.0f };
        };
        static_assert(sizeof(Params) == 64);  // four constant registers

        struct Request {
            std::string                        slot;   // path|blend|quality
            std::string                        owner;  // path|blend, the SlotState
            std::string                        key;
            DyeQuality::Quality                quality{ DyeQuality::Quality::kPreview };
            RE::NiPointer<RE::NiSourceTexture> source;  // held across the hop
            // The iris mask, held across the hop exactly as the source is.
            // Null for an unmasked build, which is every build before eyes.
            RE::NiPointer<RE::NiSourceTexture> mask;
            // Which side of the disc takes colour; only read when mask is set.
            MaskDye                            maskDye;
            RE::NiColor                        tint;
            Ramp                               ramp;
            Blend                              blend{ Blend::kSoftLight };
            std::uint32_t                      capPx{ 0 };
            std::vector<RE::ActorHandle>       waiters;
        };

        struct Entry {
            RE::NiPointer<RE::NiSourceTexture> tex;
            std::uint64_t                      bytes{ 0 };
        };
        auto& g_cache = *new std::unordered_map<std::string, Entry>();
        // Insertion order, for evicting the oldest first.
        auto& g_order = *new std::vector<std::string>();
        // Builds currently inside Pump, so a walk on the game thread cannot
        // enqueue a second copy of one already being made.
        auto& g_inFlight = *new std::unordered_set<std::string>();
        auto& g_pending = *new std::vector<Request>();
        auto& g_refused = *new std::unordered_set<std::string>();

        struct SlotState {
            std::string                        colour;  // path|RRGGBB|blend|ramp, no quality
            std::uint64_t                      changedAtMs{ 0 };
            RE::NiPointer<RE::NiSourceTexture> source;
            RE::NiPointer<RE::NiSourceTexture> mask;
            MaskDye                            maskDye;
            RE::NiColor                        tint;
            Ramp                               ramp;
            Blend                              blend{ Blend::kSoftLight };
            std::uint32_t                      capPx{ 0 };
            std::vector<RE::ActorHandle>       waiters;
            bool                               commitQueued{ false };
            // Every request for this colour so far was a hover preview's, so the settle sweep must not promote it (per
            // the spec)
            bool                               previewOnly{ false };
        };
        auto& g_slots = *new std::unordered_map<std::string, SlotState>();

        auto& g_retired = *new std::vector<std::string>();

        std::mutex  g_lock;
        Stats       g_stats;
        std::uint64_t g_bytes{ 0 };

        ID3D11ComputeShader* g_cs{ nullptr };
        ID3D11ComputeShader* g_csCube{ nullptr };
        ID3D11Buffer*        g_cb{ nullptr };
        bool                 g_compileFailed{ false };

        ID3D11ComputeShader*       g_csMask{ nullptr };
        ID3D11Buffer*              g_disc{ nullptr };
        ID3D11UnorderedAccessView* g_discUav{ nullptr };
        ID3D11ShaderResourceView*  g_discSrv{ nullptr };
        ID3D11Buffer*              g_discStaging{ nullptr };

        // ---- which thread is the render thread, and is it the game's? -------
        std::atomic<unsigned long> g_renderTid{ 0 };
        std::atomic<unsigned long> g_gameTid{ 0 };

        void ReportThreads(const char* a_who, std::atomic<unsigned long>& a_slot) {
            const auto tid = ::GetCurrentThreadId();
            unsigned long expected = 0;
            if (!a_slot.compare_exchange_strong(expected, tid)) {
                return;  // already reported for this side
            }
            const auto other = (&a_slot == &g_renderTid ? g_gameTid : g_renderTid)
                                   .load(std::memory_order_relaxed);
            spdlog::debug("DyeTexture: {} thread is {}.", a_who, tid);
            if (other != 0) {
                spdlog::debug("DyeTexture: ===== render and game threads are {} (render={} "
                             "game={}). The pump {} be queued as an ordinary task. =====",
                             g_renderTid.load() == g_gameTid.load() ? "THE SAME" : "DIFFERENT",
                             g_renderTid.load(), g_gameTid.load(),
                             g_renderTid.load() == g_gameTid.load() ? "CAN" : "CANNOT");
            }
        }

        using PresentFn = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT);
        PresentFn        g_originalPresent{ nullptr };
        std::atomic<bool> g_hookInstalled{ false };

        HRESULT __stdcall PresentThunk(IDXGISwapChain* a_chain, UINT a_sync, UINT a_flags) {
            OS::PreviewFrame::BeginPresentFrame();
            // The pump runs before the frame is presented and it must not throw
            Pump();
            OS::EditorWindow::PumpPreviews();
            OS::Requip::Tick();
            return g_originalPresent(a_chain, a_sync, a_flags);
        }

        // Installed lazily, from the first request. Costs nothing while rung 3
        // is off, and by the time an actor is being dyed the renderer is up.
        void EnsurePresentHook() {
            if (g_hookInstalled.load(std::memory_order_acquire)) {
                return;
            }
            auto* const chain = OS::Gpu::SwapChain();
            if (!chain) {
                return;
            }
            if (g_hookInstalled.exchange(true, std::memory_order_acq_rel)) {
                return;  // another thread won the race
            }

            // Slot 8 of IDXGISwapChain: IUnknown 0-2, IDXGIObject 3-6,
            // IDXGIDeviceSubObject 7, then Present.
            auto** const vtbl = *reinterpret_cast<void***>(chain);
            constexpr std::size_t kPresentSlot = 8;

            DWORD old{ 0 };
            if (!::VirtualProtect(&vtbl[kPresentSlot], sizeof(void*), PAGE_READWRITE, &old)) {
                spdlog::error(
                    "DyeTexture: couldn't unprotect the swap chain vtable, so dyes only pump with the editor open and "
                    "the preview grid can't build");
                g_hookInstalled.store(false, std::memory_order_release);
                return;
            }
            g_originalPresent = reinterpret_cast<PresentFn>(vtbl[kPresentSlot]);
            vtbl[kPresentSlot] = reinterpret_cast<void*>(&PresentThunk);
            ::VirtualProtect(&vtbl[kPresentSlot], sizeof(void*), old, &old);

            spdlog::debug("DyeTexture: Present hooked (chain={} original={}), so the pump now "
                         "runs with the editor closed.",
                         static_cast<void*>(chain),
                         reinterpret_cast<void*>(g_originalPresent));
        }

        const char* QualityTag(DyeQuality::Quality a_q) {
            return a_q == DyeQuality::Quality::kCommit ? "c" : "p";
        }

        std::string CapSuffix(std::uint32_t a_capPx) {
            return a_capPx == 0 ? std::string{} : fmt::format("|x{}", a_capPx);
        }

        std::string ColourOf(const char* a_identity, const RE::NiColor& a_tint,
                             Blend a_blend, const Ramp& a_ramp, std::uint32_t a_capPx,
                             const char* a_maskName, const MaskDye& a_maskDye) {
            const auto r = static_cast<int>(a_tint.red * 255.0f + 0.5f);
            const auto g = static_cast<int>(a_tint.green * 255.0f + 0.5f);
            const auto b = static_cast<int>(a_tint.blue * 255.0f + 0.5f);
            const char* const name = a_identity;
            const auto& cfgK = Settings::GetSingleton();
            return fmt::format("{}|{:02X}{:02X}{:02X}|{}{}{}{}{}{}{}", name ? name : "<unnamed>",
                               r, g, b, BlendTag(a_blend),
                               OS::DyeKey::RampSuffix(a_ramp.mode, a_ramp.secondSet, a_ramp.r2,
                                                      a_ramp.g2, a_ramp.b2, a_ramp.gloss),
                               CapSuffix(a_capPx), OS::DyeKey::MaskSuffix(a_maskName),
                               (a_maskName && *a_maskName)
                                   ? OS::DyeKey::MaskDyeSuffix(a_maskDye.irisSet,
                                                               a_maskDye.scleraSet,
                                                               a_maskDye.r, a_maskDye.g,
                                                               a_maskDye.b,
                                                               a_maskDye.splitSet,
                                                               a_maskDye.r2, a_maskDye.g2,
                                                               a_maskDye.b2)
                                   : std::string{},
                               (a_maskName && *a_maskName)
                                   ? OS::DyeKey::IrisDiscSuffix(cfgK.dyeEyeIrisRadius,
                                                                cfgK.dyeEyeIrisSoft,
                                                                cfgK.dyeEyeMaskBroad)
                                   : std::string{},
                               (a_maskName && *a_maskName && a_maskDye.region)
                                   ? OS::DyeKey::EnvMaskSuffix(cfgK.dyeMetalMaskFeather,
                                                               cfgK.dyeMetalMaskGap,
                                                               a_maskDye.red,
                                                               a_maskDye.cut)
                                   : std::string{});
        }

        std::string KeyOf(const std::string& a_colour, DyeQuality::Quality a_q) {
            return a_colour + "|" + QualityTag(a_q);
        }

        std::string SlotOf(const char* a_identity, Blend a_blend,
                           std::uint32_t a_capPx, const char* a_maskName) {
            const char* const name = a_identity;
            return fmt::format("{}|{}{}{}", name ? name : "<unnamed>", BlendTag(a_blend),
                               CapSuffix(a_capPx), OS::DyeKey::MaskSuffix(a_maskName));
        }

        std::string QueueSlotOf(const std::string& a_slot, DyeQuality::Quality a_q) {
            return a_slot + "|" + QualityTag(a_q);
        }

        std::uint64_t NowMs() {
            return static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch())
                    .count());
        }

        void LogStatsLocked(const char* a_where);

        void EvictLocked(std::uint64_t a_budgetBytes, const std::string& a_protect) {
            if (g_bytes <= a_budgetBytes) {
                return;
            }
            std::size_t   freed{ 0 };
            std::uint64_t freedBytes{ 0 };
            for (auto it = g_order.begin();
                 it != g_order.end() && g_bytes > a_budgetBytes;) {
                if (*it == a_protect) {
                    ++it;
                    continue;
                }
                const auto found = g_cache.find(*it);
                if (found == g_cache.end()) {
                    it = g_order.erase(it);
                    continue;
                }
                if (found->second.tex && found->second.tex->GetRefCount() <= 1) {
                    g_bytes -= found->second.bytes;
                    freedBytes += found->second.bytes;
                    ++freed;
                    g_cache.erase(found);
                    it = g_order.erase(it);
                } else {
                    ++it;
                }
            }
            if (freed != 0) {
                g_stats.evicted += freed;
                spdlog::debug("DyeTexture: evicted {} unused texture(s), {:.1f} MiB, now "
                             "holding {:.1f} MiB of a {:.0f} MiB budget.",
                             freed, static_cast<double>(freedBytes) / (1024.0 * 1024.0),
                             static_cast<double>(g_bytes) / (1024.0 * 1024.0),
                             static_cast<double>(a_budgetBytes) / (1024.0 * 1024.0));
            }
        }

        bool IsSrgb(DXGI_FORMAT a_fmt) {
            switch (a_fmt) {
                case DXGI_FORMAT_BC1_UNORM_SRGB:
                case DXGI_FORMAT_BC2_UNORM_SRGB:
                case DXGI_FORMAT_BC3_UNORM_SRGB:
                case DXGI_FORMAT_BC7_UNORM_SRGB:
                case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
                case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
                case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
                    return true;
                default:
                    return false;
            }
        }

        RE::NiSourceTexture* Forge(const RE::NiSourceTexture* a_model, RendererData* a_rd,
                                   const std::string& a_key) {
            void* const mem = RE::malloc(sizeof(RE::NiSourceTexture));
            if (!mem) {
                return nullptr;
            }
            std::memcpy(mem, static_cast<const void*>(a_model), sizeof(RE::NiSourceTexture));
            auto* const t = static_cast<RE::NiSourceTexture*>(mem);

            t->_refCount = 0;  // the cache's NiPointer brings this to 1
            t->prev            = nullptr;
            t->next            = nullptr;
            t->resourceStream  = nullptr;  // nothing streams this off disk
            t->rendererTexture = reinterpret_cast<RE::BSGraphics::Texture*>(a_rd);
            std::memset(&t->name, 0, sizeof(t->name));
            t->name = a_key.c_str();
            return t;
        }

        ID3D11ComputeShader* CompileOne(ID3D11Device* a_device, const char* a_body,
                                        const char* a_name) {
            // Both shaders are prefixed with the shared arithmetic rather than #include, because D3DCompile has no
            // include handler here and the two must not be allowed to disagree
            const std::string src = std::string{ kCommon } + a_body;
            ID3DBlob*         code{ nullptr };
            ID3DBlob*         errors{ nullptr };
            const HRESULT     hr = ::D3DCompile(src.data(), src.size(), a_name, nullptr, nullptr,
                                            "main", "cs_5_0", 0, 0, &code, &errors);
            if (FAILED(hr) || !code) {
                spdlog::error("DyeTexture: D3DCompile('{}') failed hr=0x{:08X} msg='{}'", a_name,
                              static_cast<unsigned>(hr),
                              errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
                if (errors) {
                    errors->Release();
                }
                return nullptr;
            }
            if (errors) {
                errors->Release();
            }
            ID3D11ComputeShader* cs{ nullptr };
            const HRESULT hrs = a_device->CreateComputeShader(code->GetBufferPointer(),
                                                              code->GetBufferSize(), nullptr,
                                                              &cs);
            code->Release();
            if (FAILED(hrs) || !cs) {
                spdlog::error("DyeTexture: CreateComputeShader('{}') failed hr=0x{:08X}", a_name,
                              static_cast<unsigned>(hrs));
                return nullptr;
            }
            return cs;
        }

        bool EnsureDiscBuffer(ID3D11Device* a_device) {
            if (g_disc && g_discUav && g_discSrv && g_discStaging) {
                return true;
            }
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth = 16;  // one float4
            bd.Usage     = D3D11_USAGE_DEFAULT;
            bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
            if (FAILED(a_device->CreateBuffer(&bd, nullptr, &g_disc)) || !g_disc) {
                spdlog::warn(
                    "DyeTexture: couldn't create the iris analysis buffer, so a whole-eye mask takes the dye whole");
                return false;
            }
            D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};
            ud.Format             = DXGI_FORMAT_R32G32B32A32_FLOAT;
            ud.ViewDimension      = D3D11_UAV_DIMENSION_BUFFER;
            ud.Buffer.NumElements = 1;
            D3D11_SHADER_RESOURCE_VIEW_DESC sd2{};
            sd2.Format             = DXGI_FORMAT_R32G32B32A32_FLOAT;
            sd2.ViewDimension      = D3D11_SRV_DIMENSION_BUFFER;
            sd2.Buffer.NumElements = 1;
            D3D11_BUFFER_DESC st{};
            st.ByteWidth      = 16;
            st.Usage          = D3D11_USAGE_STAGING;
            st.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(a_device->CreateUnorderedAccessView(g_disc, &ud, &g_discUav)) ||
                FAILED(a_device->CreateShaderResourceView(g_disc, &sd2, &g_discSrv)) ||
                FAILED(a_device->CreateBuffer(&st, nullptr, &g_discStaging))) {
                spdlog::warn("DyeTexture: the iris analysis views could not be created; "
                             "the mask is used exactly as authored.");
                if (g_discUav) { g_discUav->Release(); g_discUav = nullptr; }
                if (g_discSrv) { g_discSrv->Release(); g_discSrv = nullptr; }
                if (g_discStaging) { g_discStaging->Release(); g_discStaging = nullptr; }
                g_disc->Release();
                g_disc = nullptr;
                return false;
            }
            return true;
        }

        bool EnsureShader(ID3D11Device* a_device) {
            if (g_cs && g_csCube && g_cb) {
                EnsureDiscBuffer(a_device);  // idempotent, and never fatal
                return true;
            }
            if (g_compileFailed) {
                return false;
            }
            g_cs     = CompileOne(a_device, kShader, "DyeTexture2D");
            g_csCube = CompileOne(a_device, kCubeShader, "DyeTextureCube");
            g_csMask = CompileOne(a_device, kMaskShader, "DyeTextureMaskScan");
            if (!g_cs || !g_csCube) {
                g_compileFailed = true;
                if (g_cs) { g_cs->Release(); g_cs = nullptr; }
                if (g_csCube) { g_csCube->Release(); g_csCube = nullptr; }
                return false;
            }

            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth = sizeof(Params);
            bd.Usage     = D3D11_USAGE_DEFAULT;
            bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            if (FAILED(a_device->CreateBuffer(&bd, nullptr, &g_cb)) || !g_cb) {
                g_compileFailed = true;
                spdlog::error("DyeTexture: constant buffer creation failed.");
                g_cs->Release();
                g_cs = nullptr;
                g_csCube->Release();
                g_csCube = nullptr;
                return false;
            }
            EnsureDiscBuffer(a_device);
            return true;
        }

        void ControlCappedRead(ID3D11Device* a_device, ID3D11DeviceContext* a_ctx,
                               ID3D11Texture2D* a_dst, const DyeQuality::Level& a_level,
                               const std::string& a_key) {
            D3D11_TEXTURE2D_DESC stg{};
            stg.Width            = 1;
            stg.Height           = 1;
            stg.MipLevels        = 1;
            stg.ArraySize        = 1;
            stg.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
            stg.SampleDesc.Count = 1;
            stg.Usage            = D3D11_USAGE_STAGING;
            stg.CPUAccessFlags   = D3D11_CPU_ACCESS_READ;

            ID3D11Texture2D* readback{ nullptr };
            if (FAILED(a_device->CreateTexture2D(&stg, nullptr, &readback)) || !readback) {
                spdlog::warn("DyeTexture: the capped-read control could not allocate, so the "
                             "mip read is unverified for this session.");
                return;
            }

            const UINT points[3][2]{ { 0u, 0u },
                                     { a_level.width / 2u, a_level.height / 2u },
                                     { a_level.width - 1u, a_level.height - 1u } };
            int nonZero = 0;
            for (const auto& pt : points) {
                D3D11_BOX box{};
                box.left   = pt[0];
                box.top    = pt[1];
                box.front  = 0;
                box.right  = pt[0] + 1;
                box.bottom = pt[1] + 1;
                box.back   = 1;
                a_ctx->CopySubresourceRegion(readback, 0, 0, 0, 0, a_dst, 0, &box);

                D3D11_MAPPED_SUBRESOURCE m{};
                if (FAILED(a_ctx->Map(readback, 0, D3D11_MAP_READ, 0, &m)) || !m.pData) {
                    spdlog::warn("DyeTexture: the capped-read control could not map, so the "
                                 "mip read is unverified for this session.");
                    readback->Release();
                    return;
                }
                const auto* const px = static_cast<const std::uint8_t*>(m.pData);
                spdlog::debug("DyeTexture: capped-read control ({:5},{:5}) = ({:3},{:3},{:3},"
                             "{:3})",
                             pt[0], pt[1], px[0], px[1], px[2], px[3]);
                if (px[0] != 0 || px[1] != 0 || px[2] != 0 || px[3] != 0) {
                    ++nonZero;
                }
                a_ctx->Unmap(readback, 0);
            }
            readback->Release();

            spdlog::debug("DyeTexture: ===== capped read control on '{}': source mip {} at "
                         "{}x{}, {} of 3 texels non-zero, so the level {} =====",
                         a_key, a_level.mip, a_level.width, a_level.height, nonZero,
                         nonZero != 0 ? "IS THERE" : "WAS NOT READ");
        }

        // One build, start to finish, on the render thread
        RE::NiSourceTexture* Build(ID3D11Device* a_device, ID3D11DeviceContext* a_ctx,
                                   const Request& a_req, bool& a_refused,
                                   std::uint64_t& a_bytes) {
            a_refused = false;
            auto* const src = a_req.source.get();
            if (!src) {
                return nullptr;
            }
            auto* const rd = reinterpret_cast<RendererData*>(src->rendererTexture);
            if (!rd || !rd->texture || !rd->resourceView) {
                spdlog::warn("DyeTexture: '{}' has no live renderer texture; refused.",
                             a_req.key);
                a_refused = true;
                return nullptr;
            }

            D3D11_TEXTURE2D_DESC sd{};
            rd->texture->GetDesc(&sd);

            ID3D11Resource* res{ nullptr };
            rd->resourceView->GetResource(&res);
            const bool identity = res == static_cast<ID3D11Resource*>(rd->texture);
            if (res) {
                res->Release();
            }
            if (!identity) {
                spdlog::error("DyeTexture: layout check failed on '{}', so it's refused", a_req.key);
                a_refused = true;
                return nullptr;
            }

            const bool srgb = IsSrgb(sd.Format);
            const bool cube = sd.ArraySize == 6 &&
                              (sd.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE) != 0;

            const auto& cfg      = Settings::GetSingleton();
            const auto  globalCap = a_req.quality == DyeQuality::Quality::kCommit
                                        ? cfg.dyeCommitCapPx
                                        : cfg.dyePreviewCapPx;
            const auto capPx = (globalCap == 0)         ? a_req.capPx
                               : (a_req.capPx == 0)     ? globalCap
                                                        : std::min(globalCap, a_req.capPx);
            const auto  level = DyeQuality::PickLevel(sd.Width, sd.Height, sd.MipLevels, capPx);

            D3D11_TEXTURE2D_DESC dd{};
            dd.Width            = level.width;
            dd.Height           = level.height;
            dd.MipLevels        = 0;
            dd.ArraySize        = cube ? 6 : 1;
            dd.Format           = DXGI_FORMAT_R8G8B8A8_TYPELESS;
            dd.SampleDesc.Count = 1;
            dd.Usage            = D3D11_USAGE_DEFAULT;
            dd.BindFlags        = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS |
                           D3D11_BIND_RENDER_TARGET;
            dd.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS |
                           (cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u);

            ID3D11Texture2D* dst{ nullptr };
            if (FAILED(a_device->CreateTexture2D(&dd, nullptr, &dst)) || !dst) {
                spdlog::error("DyeTexture: could not allocate {}x{}{} for '{}'.", dd.Width,
                              dd.Height, cube ? " cube" : "", a_req.key);
                return nullptr;
            }

            const auto unormFmt =
                srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;

            D3D11_SHADER_RESOURCE_VIEW_DESC svd{};
            svd.Format = unormFmt;
            if (cube) {
                svd.ViewDimension                 = D3D11_SRV_DIMENSION_TEXTURECUBE;
                svd.TextureCube.MostDetailedMip   = 0;
                svd.TextureCube.MipLevels         = static_cast<UINT>(-1);
            } else {
                svd.ViewDimension             = D3D11_SRV_DIMENSION_TEXTURE2D;
                svd.Texture2D.MostDetailedMip = 0;
                svd.Texture2D.MipLevels       = static_cast<UINT>(-1);
            }

            D3D11_UNORDERED_ACCESS_VIEW_DESC uvd{};
            uvd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            if (cube) {
                uvd.ViewDimension                  = D3D11_UAV_DIMENSION_TEXTURE2DARRAY;
                uvd.Texture2DArray.MipSlice        = 0;
                uvd.Texture2DArray.FirstArraySlice = 0;
                uvd.Texture2DArray.ArraySize       = 6;
            } else {
                uvd.ViewDimension      = D3D11_UAV_DIMENSION_TEXTURE2D;
                uvd.Texture2D.MipSlice = 0;
            }

            ID3D11ShaderResourceView*  ourSrv{ nullptr };
            ID3D11UnorderedAccessView* uav{ nullptr };
            a_device->CreateShaderResourceView(dst, &svd, &ourSrv);
            a_device->CreateUnorderedAccessView(dst, &uvd, &uav);

            D3D11_SHADER_RESOURCE_VIEW_DESC ssd{};
            ssd.Format = sd.Format;
            if (cube) {
                ssd.ViewDimension                  = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
                ssd.Texture2DArray.MostDetailedMip = 0;
                ssd.Texture2DArray.MipLevels       = static_cast<UINT>(-1);
                ssd.Texture2DArray.FirstArraySlice = 0;
                ssd.Texture2DArray.ArraySize       = 6;
            } else {
                ssd.ViewDimension             = D3D11_SRV_DIMENSION_TEXTURE2D;
                ssd.Texture2D.MostDetailedMip = 0;
                ssd.Texture2D.MipLevels       = static_cast<UINT>(-1);
            }
            ID3D11ShaderResourceView* srcSrvOwned{ nullptr };
            if (FAILED(a_device->CreateShaderResourceView(rd->texture, &ssd, &srcSrvOwned)) ||
                !srcSrvOwned) {
                spdlog::error("DyeTexture: could not view the source of '{}' with its whole "
                              "mip chain, so it cannot be tinted at a capped size.",
                              a_req.key);
                if (ourSrv) { ourSrv->Release(); }
                if (uav) { uav->Release(); }
                dst->Release();
                return nullptr;
            }
            ID3D11ShaderResourceView* srcSrv = srcSrvOwned;

            if (!ourSrv || !uav) {
                spdlog::error("DyeTexture: view creation failed for '{}'.", a_req.key);
                if (srcSrvOwned) { srcSrvOwned->Release(); }
                if (ourSrv) { ourSrv->Release(); }
                if (uav) { uav->Release(); }
                dst->Release();
                return nullptr;
            }

            ID3D11ShaderResourceView* maskSrvOwned{ nullptr };
            bool                      masked = a_req.mask != nullptr;
            if (masked && (cube || a_req.ramp.mode != 0)) {
                spdlog::error("DyeTexture: '{}' asked for an iris mask on a {} build, "
                              "which the mask cannot ride; built unmasked.",
                              a_req.key, cube ? "cube" : "ramped");
                masked = false;
            }
            if (masked) {
                auto* const mrd =
                    reinterpret_cast<RendererData*>(a_req.mask->rendererTexture);
                if (!mrd || !mrd->texture || !mrd->resourceView) {
                    spdlog::warn("DyeTexture: the mask of '{}' has no live renderer "
                                 "texture yet; the build waits for it.",
                                 a_req.key);
                    ourSrv->Release();
                    uav->Release();
                    srcSrvOwned->Release();
                    dst->Release();
                    return nullptr;
                }
                ID3D11Resource* mres{ nullptr };
                mrd->resourceView->GetResource(&mres);
                const bool mIdentity = mres == static_cast<ID3D11Resource*>(mrd->texture);
                if (mres) {
                    mres->Release();
                }
                if (!mIdentity) {
                    spdlog::error("DyeTexture: layout control failed on the mask of '{}', "
                                  "so this build is refused rather than tinted.",
                                  a_req.key);
                    a_refused = true;
                    ourSrv->Release();
                    uav->Release();
                    srcSrvOwned->Release();
                    dst->Release();
                    return nullptr;
                }
                D3D11_TEXTURE2D_DESC md{};
                mrd->texture->GetDesc(&md);
                D3D11_SHADER_RESOURCE_VIEW_DESC msd{};
                msd.Format                    = md.Format;
                msd.ViewDimension             = D3D11_SRV_DIMENSION_TEXTURE2D;
                msd.Texture2D.MostDetailedMip = 0;
                msd.Texture2D.MipLevels       = static_cast<UINT>(-1);
                if (FAILED(a_device->CreateShaderResourceView(mrd->texture, &msd,
                                                              &maskSrvOwned)) ||
                    !maskSrvOwned) {
                    spdlog::error("DyeTexture: could not view the mask of '{}'; the "
                                  "build waits rather than dyeing the whole shape.",
                                  a_req.key);
                    ourSrv->Release();
                    uav->Release();
                    srcSrvOwned->Release();
                    dst->Release();
                    return nullptr;
                }
            }

            Params p;
            p.tint[0] = a_req.tint.red;
            p.tint[1] = a_req.tint.green;
            p.tint[2] = a_req.tint.blue;
            const auto& cfgR = Settings::GetSingleton();
            const bool lumKey  = !cube || cfgR.dyeRampReflectionAxis >= 2;
            const bool autoWin = cfgR.dyeRampAutoWindow && a_req.ramp.mode != 0 && lumKey &&
                                 sd.MipLevels >= 4;
            p.flags   = (srgb ? 1u : 0u) | (a_req.blend == Blend::kRecolour ? 2u : 0u) |
                      (a_req.ramp.mode != 0 ? 4u : 0u) |
                      (cfgR.dyeRampSpectral ? 8u : 0u) |
                      (a_req.blend == Blend::kFlake ? 16u : 0u) |
                      (a_req.blend == Blend::kFlakeNormal ? 32u : 0u) |
                      (autoWin ? 64u : 0u) | (masked ? 128u : 0u) |
                      (masked && a_req.maskDye.scleraSet ? 256u : 0u) |
                      (masked && !a_req.maskDye.irisSet ? 512u : 0u) |
                      (masked && a_req.maskDye.splitSet ? 1024u : 0u) |
                      (masked && a_req.maskDye.region ? 65536u : 0u) |
                      (masked && a_req.maskDye.red ? 131072u : 0u) |
                      (a_req.blend == Blend::kMultiply ? 2048u : 0u) |
                      (a_req.blend == Blend::kScreen ? 4096u : 0u) |
                      (a_req.blend == Blend::kOverlay ? 8192u : 0u) |
                      (a_req.blend == Blend::kColour ? 16384u : 0u) |
                      (a_req.blend == Blend::kLuminosity ? 32768u : 0u);
            // The source's top mip rides the upper half of srcMip, which the
            // shader unpacks; the auto window reads its average there.
            p.srcMip  = level.mip | ((sd.MipLevels - 1u) << 16);
            p.stopB[0] = static_cast<float>(a_req.ramp.r2) / 255.0f;
            p.stopB[1] = static_cast<float>(a_req.ramp.g2) / 255.0f;
            p.stopB[2] = static_cast<float>(a_req.ramp.b2) / 255.0f;
            p.rampLo = autoWin ? cfg.dyeRampAutoLo
                     : cube    ? cfg.dyeRampReflectionLo
                               : cfg.dyeRampDiffuseLo;
            p.rampHi = autoWin ? cfg.dyeRampAutoHi
                     : cube    ? cfg.dyeRampReflectionHi
                               : cfg.dyeRampDiffuseHi;
            // Only the cube shader reads this; the 2D one has no direction to key
            // on, so nacre is always the luminance ramp.
            p.rampAxis = static_cast<float>(cfg.dyeRampReflectionAxis);
            p.sheen = cfg.dyeRampSheen;
            if (masked) {
                if (a_req.maskDye.region) {
                    p.rampLo = cfg.dyeMetalMaskFeather;
                    p.rampHi = cfg.dyeMetalMaskGap;
                } else {
                    p.rampLo = cfg.dyeEyeMaskLo;
                    p.rampHi = cfg.dyeEyeMaskHi;
                }
                if (a_req.maskDye.scleraSet) {
                    p.stopB[0] = static_cast<float>(a_req.maskDye.r) / 255.0f;
                    p.stopB[1] = static_cast<float>(a_req.maskDye.g) / 255.0f;
                    p.stopB[2] = static_cast<float>(a_req.maskDye.b) / 255.0f;
                }
                if (a_req.maskDye.splitSet) {
                    p.stopB[0] = static_cast<float>(a_req.maskDye.r2) / 255.0f;
                    p.stopB[1] = static_cast<float>(a_req.maskDye.g2) / 255.0f;
                    p.stopB[2] = static_cast<float>(a_req.maskDye.b2) / 255.0f;
                }
            }
            p.irisRadius = (masked && a_req.maskDye.region)
                               ? static_cast<float>(a_req.maskDye.cut) / 255.0f
                               : cfg.dyeEyeIrisRadius;
            p.irisSoft   = cfg.dyeEyeIrisSoft;
            p.maskBroad  = cfg.dyeEyeMaskBroad;
            a_ctx->UpdateSubresource(g_cb, 0, nullptr, &p, 0, 0);

            if (masked && g_csMask && g_discUav && EnsureDiscBuffer(a_device)) {
                a_ctx->CSSetShader(g_csMask, nullptr, 0);
                a_ctx->CSSetConstantBuffers(0, 1, &g_cb);
                ID3D11ShaderResourceView* const maskOnly[1]{ maskSrvOwned };
                a_ctx->CSSetShaderResources(0, 1, maskOnly);
                a_ctx->CSSetUnorderedAccessViews(0, 1, &g_discUav, nullptr);
                a_ctx->Dispatch(1, 1, 1);
                ID3D11UnorderedAccessView* const noUav[1]{ nullptr };
                ID3D11ShaderResourceView* const  noSrv[1]{ nullptr };
                a_ctx->CSSetUnorderedAccessViews(0, 1, noUav, nullptr);
                a_ctx->CSSetShaderResources(0, 1, noSrv);
                if (g_discStaging) {
                    a_ctx->CopyResource(g_discStaging, g_disc);
                    D3D11_MAPPED_SUBRESOURCE m{};
                    if (SUCCEEDED(a_ctx->Map(g_discStaging, 0, D3D11_MAP_READ, 0, &m)) &&
                        m.pData) {
                        const float* const v = static_cast<const float*>(m.pData);
                        if (v[3] >= 1.5f) {
                            const float frac  = (v[3] - 2.0f) * 2.0f;
                            const auto  cutB  = a_req.maskDye.cut;
                            const float cutAt = OS::DyeRamp::CutFor(v[0], v[0] + v[1], cutB);
                            const auto  win   = OS::DyeRamp::WindowFor(
                                v[0], v[0] + v[1], cutB, cfg.dyeMetalMaskFeather);
                            if (v[1] < cfg.dyeMetalMaskGap) {
                                spdlog::debug(
                                    "MetalMask: '{}' is one material (class gap {:.2f} under {:.2f}, mean {:.2f}), so "
                                    "it all counts as {}",
                                    a_req.key, v[1], cfg.dyeMetalMaskGap, v[2],
                                    v[2] >= 0.5f ? "metal" : "cloth");
                            } else {
                                spdlog::debug(
                                    "MetalMask: '{}' splits at {:.2f} (metal from {}%, dark class {:.2f}, gap {:.2f}, "
                                    "mean {:.2f}), {:.0f}% metal, feather {:.3f}",
                                    a_req.key, cutAt, (static_cast<int>(cutB) * 100 + 127) / 255,
                                    v[0], v[1], v[2], frac * 100.0f, win.hi - win.lo);
                            }
                        } else if (v[3] > 0.5f) {
                            spdlog::debug(
                                "EyeIris: '{}' masks the whole eye, so the tint takes a disc: centre ({:.3f}, "
                                "{:.3f}), radius {:.3f}, feather {:.2f}",
                                a_req.key, v[0], v[1], v[2], cfg.dyeEyeIrisSoft);
                        } else {
                            spdlog::info(
                                "EyeIris: '{}' keeps its authored mask; it is a disc "
                                "already, or it covers nothing above its own mean.",
                                a_req.key);
                        }
                        a_ctx->Unmap(g_discStaging, 0);
                    }
                }
            }

            a_ctx->CSSetShader(cube ? g_csCube : g_cs, nullptr, 0);
            a_ctx->CSSetConstantBuffers(0, 1, &g_cb);
            ID3D11ShaderResourceView* const srvs[3]{ srcSrv, maskSrvOwned,
                                                     masked ? g_discSrv : nullptr };
            a_ctx->CSSetShaderResources(0, 3, srvs);
            a_ctx->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
            a_ctx->Dispatch((level.width + 7u) / 8u, (level.height + 7u) / 8u, cube ? 6u : 1u);

            ID3D11UnorderedAccessView* const nullUav[1]{ nullptr };
            ID3D11ShaderResourceView* const  nullSrv[3]{ nullptr, nullptr, nullptr };
            ID3D11Buffer* const              nullCb[1]{ nullptr };
            a_ctx->CSSetUnorderedAccessViews(0, 1, nullUav, nullptr);
            a_ctx->CSSetShaderResources(0, 3, nullSrv);
            a_ctx->CSSetConstantBuffers(0, 1, nullCb);
            a_ctx->CSSetShader(nullptr, nullptr, 0);
            uav->Release();
            if (srcSrvOwned) {
                srcSrvOwned->Release();
            }
            if (maskSrvOwned) {
                maskSrvOwned->Release();
            }

            a_ctx->GenerateMips(ourSrv);

            static bool s_controlDone = false;
            if (!s_controlDone && level.mip != 0) {
                s_controlDone = true;
                ControlCappedRead(a_device, a_ctx, dst, level, a_req.key);
            }

            D3D11_TEXTURE2D_DESC made{};
            dst->GetDesc(&made);

            if (cube && a_req.ramp.mode == 2 && made.MipLevels > 0) {
                const std::uint8_t rough = static_cast<std::uint8_t>(std::clamp(
                    255 - static_cast<int>(a_req.ramp.gloss), 10, 240));
                const std::uint8_t texel[4]{ a_req.ramp.r2, a_req.ramp.g2, a_req.ramp.b2,
                                             rough };
                const UINT lastMip = made.MipLevels - 1;
                for (UINT face = 0; face < 6; ++face) {
                    a_ctx->UpdateSubresource(
                        dst, D3D11CalcSubresource(lastMip, face, made.MipLevels), nullptr,
                        texel, sizeof texel, sizeof texel);
                }
                spdlog::debug("DyeTexture: marker mip on '{}': F0={:02X}{:02X}{:02X} roughness={:.2f}",
                             a_req.key, texel[0], texel[1], texel[2], rough / 255.0f);
            }

            auto* const ourRd = new RendererData(static_cast<std::uint16_t>(made.Width),
                                                 static_cast<std::uint16_t>(made.Height));
            ourRd->texture      = dst;
            ourRd->resourceView = ourSrv;
            ourRd->unk1C        = static_cast<std::uint8_t>(made.MipLevels);
            ourRd->unk1D        = static_cast<std::uint8_t>(srgb ? 29 : 28);

            auto* const forged = Forge(src, ourRd, a_req.key);
            if (!forged) {
                spdlog::error("DyeTexture: could not allocate an NiSourceTexture for '{}'.",
                              a_req.key);
                delete ourRd;
                ourSrv->Release();
                dst->Release();
                return nullptr;
            }

            a_bytes = DyeQuality::ChainBytes(made.Width, made.Height, made.ArraySize);
            spdlog::debug("DyeTexture: built '{}' {} {}x{}{} from source {}x{} mip {} mips={} "
                         "srgb={} ~{} KiB{}",
                         a_req.key,
                         a_req.quality == DyeQuality::Quality::kCommit ? "COMMIT" : "preview",
                         made.Width, made.Height, cube ? " x6 cube" : "", sd.Width, sd.Height,
                         level.mip, made.MipLevels, srgb, a_bytes / 1024ull,
                         a_req.ramp.mode != 0
                             ? fmt::format(" ramp mode={} stop2={:02X}{:02X}{:02X} window={:.3f}"
                                           "..{:.3f} key={}",
                                           a_req.ramp.mode, a_req.ramp.r2, a_req.ramp.g2,
                                           a_req.ramp.b2, p.rampLo, p.rampHi,
                                           !cube               ? "luminance(diffuse)"
                                           : p.rampAxis < 0.5f ? "elevation"
                                           : p.rampAxis < 1.5f ? "azimuth"
                                                               : "luminance")
                             : std::string{});
            return forged;
        }

        void RetireLocked() {
            for (auto it = g_retired.begin(); it != g_retired.end();) {
                const auto found = g_cache.find(*it);
                if (found == g_cache.end()) {
                    // Already gone, most likely taken by an eviction sweep.
                    it = g_retired.erase(it);
                    continue;
                }
                if (found->second.tex && found->second.tex->GetRefCount() <= 1) {
                    g_bytes -= found->second.bytes;
                    ++g_stats.retired;
                    spdlog::debug("DyeTexture: retired the preview of '{}', {:.1f} MiB, now "
                                 "holding {:.1f} MiB.",
                                 *it,
                                 static_cast<double>(found->second.bytes) / (1024.0 * 1024.0),
                                 static_cast<double>(g_bytes) / (1024.0 * 1024.0));
                    g_cache.erase(found);
                    g_order.erase(std::remove(g_order.begin(), g_order.end(), *it),
                                  g_order.end());
                    it = g_retired.erase(it);
                } else {
                    ++it;  // still on a material; the repaint has not landed yet
                }
            }
        }

        // Promote every texture whose colour has stopped changing.
        void PromoteLocked(std::uint32_t a_settleMs) {
            const auto now = NowMs();
            for (auto& [slot, st] : g_slots) {
                if (st.colour.empty() || !st.source) {
                    continue;
                }
                const auto previewKey = KeyOf(st.colour, DyeQuality::Quality::kPreview);
                const auto commitKey  = KeyOf(st.colour, DyeQuality::Quality::kCommit);
                if (!DyeQuality::ShouldUpgrade(
                        g_cache.count(previewKey) != 0, g_cache.count(commitKey) != 0,
                        st.commitQueued,
                        DyeQuality::HasSettled(now, st.changedAtMs, a_settleMs),
                        st.previewOnly)) {
                    continue;
                }
                g_pending.push_back(Request{ QueueSlotOf(slot, DyeQuality::Quality::kCommit),
                                             slot, commitKey, DyeQuality::Quality::kCommit,
                                             st.source, st.mask, st.maskDye, st.tint,
                                             st.ramp, st.blend, st.capPx, st.waiters });
                st.commitQueued = true;
            }
        }
    }  // namespace

    RE::NiPointer<RE::NiSourceTexture> Acquire(RE::NiSourceTexture* a_source, const RE::NiColor& a_tint,
                                 RE::ActorHandle a_waiter, Blend a_blend, const Ramp& a_ramp,
                                 bool a_previewOnly, std::uint32_t a_capPx,
                                 RE::NiSourceTexture* a_mask, const MaskDye& a_maskDye,
                                 const char* a_sourceHint, const char* a_maskHint) {
        if (!a_source) {
            return nullptr;
        }
        // Acquire is called from the dye walk, which OutfitDye.h documents as
        // game thread only, so this is that side of the comparison.
        ReportThreads("game (Acquire)", g_gameTid);
        EnsurePresentHook();

        const auto identityOf = [](const RE::NiSourceTexture* a_tex, const char* a_hint) {
            const char* const own = a_tex ? a_tex->name.c_str() : nullptr;
            return (own && *own) ? own : a_hint;
        };
        const char* const srcName  = a_source->name.c_str();
        const char* const srcId    = identityOf(a_source, a_sourceHint);
        const char* const maskName = a_mask ? identityOf(a_mask, a_maskHint) : nullptr;
        const auto colour =
            ColourOf(srcId, a_tint, a_blend, a_ramp, a_capPx, maskName, a_maskDye);
        const auto slot       = SlotOf(srcId, a_blend, a_capPx, maskName);
        const auto previewKey = KeyOf(colour, DyeQuality::Quality::kPreview);
        const auto commitKey  = KeyOf(colour, DyeQuality::Quality::kCommit);

        std::scoped_lock lock{ g_lock };

        auto& st = g_slots[slot];
        if (st.colour != colour) {
            if (st.commitQueued) {
                const auto queued = QueueSlotOf(slot, DyeQuality::Quality::kCommit);
                g_pending.erase(
                    std::remove_if(g_pending.begin(), g_pending.end(),
                                   [&](const Request& r) { return r.slot == queued; }),
                    g_pending.end());
            }
            st.colour       = colour;
            st.changedAtMs  = NowMs();
            st.commitQueued = false;
            st.waiters.clear();
            // A fresh colour takes the request's own word for it; the old
            // colour's history says nothing about this one.
            st.previewOnly = a_previewOnly;
        } else {
            st.previewOnly = st.previewOnly && a_previewOnly;
        }
        st.source  = RE::NiPointer<RE::NiSourceTexture>(a_source);
        st.mask    = RE::NiPointer<RE::NiSourceTexture>(a_mask);
        st.maskDye = a_maskDye;
        st.tint    = a_tint;
        st.ramp   = a_ramp;
        st.blend  = a_blend;
        st.capPx  = a_capPx;
        if (a_waiter &&
            std::find(st.waiters.begin(), st.waiters.end(), a_waiter) == st.waiters.end()) {
            st.waiters.push_back(a_waiter);
        }

        if (const auto it = g_cache.find(commitKey); it != g_cache.end()) {
            ++g_stats.hits;
            return it->second.tex;
        }
        if (const auto it = g_cache.find(previewKey); it != g_cache.end()) {
            ++g_stats.hits;
            return it->second.tex;
        }
        if (DyeKey::IsEnginePlaceholder(srcName)) {
            if (g_refused.insert(slot).second) {
                ++g_stats.refused;
                spdlog::warn(
                    "DyeTexture: '{}' is an engine placeholder texture, so it's refused until the real one resolves",
                             slot);
            }
            return nullptr;
        }
        if (DyeKey::HasNoIdentity(srcId)) {
            if (g_refused.insert(slot).second) {
                ++g_stats.refused;
                spdlog::warn(
                    "DyeTexture: a source texture has no name or path to key it by, so it's refused. ptr={} "
                    "rendererData={}",
                             static_cast<const void*>(a_source),
                             static_cast<const void*>(a_source->rendererTexture));
            }
            return nullptr;
        }
        if (a_mask && (DyeKey::IsEnginePlaceholder(a_mask->name.c_str()) ||
                       DyeKey::HasNoIdentity(maskName))) {
            if (g_refused.insert(slot).second) {
                ++g_stats.refused;
                spdlog::warn(
                    "DyeTexture: the mask of '{}' is a placeholder or has nothing to key on, so it's refused until a "
                    "real one resolves",
                             slot);
            }
            return nullptr;
        }
        if (g_refused.count(slot) != 0) {
            return nullptr;
        }
        ++g_stats.misses;

        const auto buildQ =
            (a_blend == Blend::kFlake || a_blend == Blend::kFlakeNormal)
                ? DyeQuality::Quality::kCommit
                : DyeQuality::Quality::kPreview;
        const auto buildKey  = KeyOf(colour, buildQ);
        const auto queueSlot = QueueSlotOf(slot, buildQ);
        const auto at = std::find_if(g_pending.begin(), g_pending.end(),
                                     [&](const Request& r) { return r.slot == queueSlot; });
        Request*   req{ nullptr };
        if (at != g_pending.end()) {
            if (at->key != buildKey) {
                ++g_stats.superseded;
                at->key    = buildKey;
                at->tint   = a_tint;
                at->ramp   = a_ramp;
                at->source = RE::NiPointer<RE::NiSourceTexture>(a_source);
                at->mask    = RE::NiPointer<RE::NiSourceTexture>(a_mask);
                at->maskDye = a_maskDye;
            }
            req = &*at;
        } else if (g_inFlight.count(buildKey) == 0) {
            g_pending.push_back(Request{ queueSlot, slot, buildKey, buildQ,
                                         RE::NiPointer<RE::NiSourceTexture>(a_source),
                                         RE::NiPointer<RE::NiSourceTexture>(a_mask),
                                         a_maskDye, a_tint, a_ramp, a_blend, a_capPx, {} });
            req = &g_pending.back();
            if (buildQ == DyeQuality::Quality::kCommit) {
                st.commitQueued = true;
            }
        }
        if (req && a_waiter &&
            std::find(req->waiters.begin(), req->waiters.end(), a_waiter) ==
                req->waiters.end()) {
            req->waiters.push_back(a_waiter);
        }
        return nullptr;
    }

    void Pump() {
        ReportThreads("render (Pump)", g_renderTid);
        const auto& cfg = Settings::GetSingleton();
        const std::uint64_t budgetBytes =
            static_cast<std::uint64_t>(cfg.dyeTextureBudgetMiB) * 1024ull * 1024ull;
        const auto settleMs = cfg.dyeSettleMs;

        std::vector<Request> batch;
        {
            std::scoped_lock lock{ g_lock };
            RetireLocked();
            PromoteLocked(settleMs);
            if (g_pending.empty()) {
                return;
            }
            constexpr std::size_t kPerFrame = 4;
            const auto            take = std::min(kPerFrame, g_pending.size());
            batch.assign(g_pending.begin(), g_pending.begin() + take);
            g_pending.erase(g_pending.begin(), g_pending.begin() + take);
            for (const auto& r : batch) {
                g_inFlight.insert(r.key);
            }
        }

        auto* const device = OS::Gpu::Device();
        auto* const ctx    = OS::Gpu::Context();
        if (!device || !ctx || !EnsureShader(device)) {
            std::scoped_lock lock{ g_lock };
            for (const auto& r : batch) {
                g_inFlight.erase(r.key);
            }
            g_pending.insert(g_pending.begin(), batch.begin(), batch.end());
            return;
        }

        for (const auto& req : batch) {
            bool          refused{ false };
            std::uint64_t bytes{ 0 };
            // The build runs outside the lock
            auto* const built = Build(device, ctx, req, refused, bytes);

            std::scoped_lock lock{ g_lock };
            g_inFlight.erase(req.key);
            if (built) {
                g_cache.emplace(req.key, Entry{ RE::NiPointer<RE::NiSourceTexture>(built),
                                                bytes });
                g_order.push_back(req.key);
                g_bytes += bytes;
                g_stats.bytes = g_bytes;
                g_stats.held  = g_cache.size();
                if (req.quality == DyeQuality::Quality::kCommit) {
                    ++g_stats.commitBuilds;
                    const auto previewKey =
                        req.key.substr(0, req.key.size() - 1) +
                        QualityTag(DyeQuality::Quality::kPreview);
                    if (g_cache.count(previewKey) != 0 &&
                        std::find(g_retired.begin(), g_retired.end(), previewKey) ==
                            g_retired.end()) {
                        g_retired.push_back(previewKey);
                    }
                } else {
                    ++g_stats.previewBuilds;
                }
                EvictLocked(budgetBytes, req.key);
                if (auto* const task = SKSE::GetTaskInterface()) {
                    for (const auto h : req.waiters) {
                        task->AddTask([h] { OutfitDye::QueueRepaint(h); });
                    }
                }
                spdlog::debug("DyeTexture: '{}' is ready; {} actor(s) asked to repaint.",
                             req.key, req.waiters.size());
                if (req.quality == DyeQuality::Quality::kCommit ||
                    g_stats.previewBuilds % 32 == 0) {
                    LogStatsLocked(req.quality == DyeQuality::Quality::kCommit ? "commit"
                                                                              : "churn");
                }
            } else if (refused) {
                // Keyed on the source. The layout control rejects a texture,
                // and picking a different colour does not make it acceptable.
                g_refused.insert(req.owner);
                ++g_stats.refused;
            } else {
                if (req.quality == DyeQuality::Quality::kCommit) {
                    if (const auto s = g_slots.find(req.owner); s != g_slots.end()) {
                        s->second.commitQueued = false;
                    }
                }
                ++g_stats.failed;
            }
        }
    }

    void EnsurePresent() {
        EnsurePresentHook();
    }

    Stats GetStats() {
        std::scoped_lock lock{ g_lock };
        Stats s   = g_stats;
        s.held    = g_cache.size();
        s.queued  = g_pending.size();
        s.bytes   = g_bytes;
        return s;
    }

    namespace {
        void LogStatsLocked(const char* a_where) {
            spdlog::info("DyeTexture[{}]: held={} ({:.1f} MiB) queued={} hits={} misses={} "
                         "preview={} commit={} retired={} superseded={} evicted={} refused={} "
                         "failed={}",
                         a_where, g_cache.size(),
                         static_cast<double>(g_bytes) / (1024.0 * 1024.0), g_pending.size(),
                         g_stats.hits, g_stats.misses, g_stats.previewBuilds,
                         g_stats.commitBuilds, g_stats.retired, g_stats.superseded,
                         g_stats.evicted, g_stats.refused, g_stats.failed);
        }
    }  // namespace

    void LogStats(const char* a_where) {
        std::scoped_lock lock{ g_lock };
        LogStatsLocked(a_where);
    }
}  // namespace OS::DyeTexture
