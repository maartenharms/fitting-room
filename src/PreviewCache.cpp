#include "PreviewCache.h"
#include "GpuAccess.h"

#include "DyeTexture.h"  // EnsurePresent, so the frame clock runs dye or no dye
#include "FuckCompat.h"
#include "BodyMorphSource.h"
#include "Mannequin.h"
#include "MeshExtractor.h"
#include "NifModelLoader.h"
#include "PreviewDiskCache.h"
#include "PreviewFrame.h"
#include "WeaponSlots.h"  // which classes show their heavy end up
#include "PreviewPng.h"
#include "PreviewRenderer.h"
#include "Settings.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace OS::PreviewCache {
    namespace {
        constexpr std::size_t kLruCap = 160;  // about two screens of cards, so scrolling back doesn't load them again
        constexpr double      kDiskLoadBudgetMs = 6.0;  // disk hits loaded in one frame, as each is quick and a grid wants dozens

        struct Entry {
            PreviewGrid::SceneIdentity id;
            FUCK::Image                image;  // move-only, owns the FUCK handle
            PreviewGrid::EntryMeta     meta;
        };

        struct Stats {
            std::uint64_t built{ 0 };
            std::uint64_t loaded{ 0 };
            std::uint64_t failed{ 0 };
            std::uint64_t pruned{ 0 };
            std::uint64_t evicted{ 0 };
        };

        struct Harness {
            std::uint64_t       drains{ 0 };
            std::uint64_t       over33{ 0 };
            std::uint64_t       over50{ 0 };
            double              maxMs{ 0.0 };
            std::vector<double> ring;  // for the p95, capped
        };

        struct Store {
            std::unordered_map<std::string, Entry> entries;  // by disk key
            std::vector<FUCK::Image>               pendingRelease;
            Stats                                  stats;
            Harness                                harness;
        };
        Store* g_store = nullptr;

        Store& Get() {
            if (!g_store) {
                g_store = new Store{};
            }
            return *g_store;
        }

        double MsSince(std::chrono::steady_clock::time_point a_t0) {
            return std::chrono::duration<double, std::milli>(
                       std::chrono::steady_clock::now() - a_t0)
                .count();
        }

        void BuildOne(Store& a_s, const std::string& a_key, Entry& a_entry) {

            auto* device = OS::Gpu::Device();
            auto* ctx    = OS::Gpu::Context();
            if (!device || !ctx) {
                a_entry.meta.state = PreviewGrid::State::kFailed;
                ++a_s.stats.failed;
                return;
            }

            // One card, N NIFs: an armour scene is every addon that resolved for the target's race and sex, merged
            std::vector<MeshExtractor::RenderMesh> meshes;
            MeshExtractor::ExtractStats            xstats;
            std::size_t                            loadedNifs = 0;
            const auto scopes = PreviewScopes::Snapshot();
            MeshExtractor::NodeAnchor headAnchor;

            std::vector<std::vector<std::array<float, 3>>> fields;
            std::vector<MeshExtractor::ShapeMorph>         morphs;
            const bool bodyScene = PreviewGrid::IsBodySubjectKind(a_entry.id.kind) &&
                                   a_entry.id.bodyShape != nullptr;
            if (bodyScene) {
                const auto* shape = a_entry.id.bodyShape.get();
                const auto* src =
                    !shape ? nullptr
                    : shape->projectFile.empty()
                        ? BodyMorphSource::ForRuntime(shape->runtimeMesh)
                        : BodyMorphSource::For(shape->projectFile, shape->setName);
                std::size_t span = 0;
                if (src) {
                    BodyMorphData::SliderValues values;
                    values.reserve(shape->sliders.size());
                    for (const auto& [name, value] : shape->sliders) {
                        values.emplace(name, value);
                    }
                    for (const auto& [ignored, set] : src->deltas) {
                        for (const auto index : set.indices) {
                            span = (std::max)(span, static_cast<std::size_t>(index) + 1);
                        }
                    }
                    fields.reserve(src->shapes.size());
                    morphs.reserve(src->shapes.size());
                    for (const auto& shapeRules : src->shapes) {
                        fields.push_back(BodyMorphData::Accumulate(
                            src->deltas, shapeRules.rules, values, span,
                            shape->weight01));
                        morphs.push_back(MeshExtractor::ShapeMorph{
                            shapeRules.shape, fields.back() });
                    }
                }
            }
            const auto runPass = [&](bool a_keepEffect,
                                     MeshExtractor::ExtractStats& a_stats,
                                     bool a_countLoads, bool a_keepBlend = false) {
            for (std::size_t i = 0; i < a_entry.id.modelPaths.size(); ++i) {
                const auto& path = a_entry.id.modelPaths[i];
                const auto  dataRooted = i < a_entry.id.dataRootedPathCount;
                const auto  root = dataRooted ? NifModelLoader::LoadDataRelative(path)
                                              : NifModelLoader::Load(path);
                if (!root) {
                    continue;
                }
                if (a_countLoads) {
                    ++loadedNifs;
                }
                // This root's texture swaps, when the scene carries any:
                // aligned with modelPaths by the capture side.
                const auto* swaps =
                    i < a_entry.id.swaps.size() && !a_entry.id.swaps[i].empty()
                        ? &a_entry.id.swaps[i]
                        : nullptr;
                const bool mannequin = i < a_entry.id.mannequinPathCount;
                const bool mannHead = mannequin && i == a_entry.id.mannequinHeadIndex;
                const bool consults =
                    PreviewGrid::RootConsultsHeadAnchor(mannequin, mannHead,
                                                        a_entry.id.kind);
                const bool publishes =
                    PreviewGrid::RootPublishesHeadAnchor(mannequin, mannHead,
                                                         a_entry.id.kind);
                static_cast<void>(MeshExtractor::Extract(
                    device, ctx, root.get(), meshes, a_stats, a_entry.id.slotMask,
                    PreviewGrid::IsHeadPartKind(a_entry.id.kind), swaps, path,
                    &scopes, mannequin, mannequin && i == a_entry.id.mannequinHeadIndex,
                    mannequin && i == a_entry.id.mannequinFeetIndex,
                    consults ? &headAnchor : nullptr,
                    publishes ? &headAnchor : nullptr, a_keepEffect,
                    PreviewGrid::IsBodySubjectKind(a_entry.id.kind),
                    i < a_entry.id.morphPathCount
                        ? std::span<const MeshExtractor::ShapeMorph>{ morphs }
                        : std::span<const MeshExtractor::ShapeMorph>{},
                    // A skin card is a body subject that keeps its diffuse; a
                    // body card is the grey figure it always was.
                    PreviewGrid::IsBodySubjectKind(a_entry.id.kind) &&
                        !PreviewGrid::DrawsGreyBody(a_entry.id.kind),
                    a_keepBlend));
            }
            };
            runPass(false, xstats, true);

            if (meshes.empty() && xstats.blendSkipped != 0) {
                MeshExtractor::ExtractStats rescue;
                runPass(false, rescue, false, true);
            }
            if (PreviewFilter::ShouldRetryKeepingEffects(meshes.size(),
                                                         xstats.effectSkipped,
                                                         xstats.blendSkipped,
                                                         xstats.fxNameSkipped)) {
                MeshExtractor::ExtractStats rescue;
                runPass(true, rescue, false);
                if (!meshes.empty()) {
                    xstats.effectKept = rescue.effectKept;
                }
            }
            if (loadedNifs == 0) {
                PreviewDiskCache::MarkFailed(a_key, "model load failed");
                a_entry.meta.state = PreviewGrid::State::kFailed;
                ++a_s.stats.failed;
                return;
            }
            if (meshes.empty()) {
                PreviewDiskCache::MarkFailed(a_key, "no renderable geometry");
                a_entry.meta.state = PreviewGrid::State::kFailed;
                ++a_s.stats.failed;
                return;
            }
            if (xstats.swapNoDiffuse != 0) {
                a_entry.meta.state = PreviewGrid::State::kFailed;
                ++a_s.stats.failed;
                return;
            }

            const auto size = PreviewDiskCache::ThumbnailPx();
            std::vector<std::uint8_t> rgba;
            PreviewRenderer::Timings  times;
            const auto kind = a_entry.id.kind;
            PreviewFraming::Pose pose;
            if (kind == PreviewGrid::SceneKind::kEyes) {
                pose = PreviewFraming::Pose::kEyes;
            } else if (kind == PreviewGrid::SceneKind::kBody ||
                       kind == PreviewGrid::SceneKind::kSkin) {
                pose = PreviewFraming::Pose::kUpright;
            } else if (PreviewGrid::StandsUpright(a_entry.id.slotMask,
                                                  PreviewGrid::IsHeadPartKind(kind))) {
                pose = PreviewFraming::Pose::kUpright;
            } else if ((a_entry.id.slotMask & PreviewFilter::kShieldSlotBit) != 0) {
                pose = PreviewFraming::Pose::kShield;
            } else {
                // A head on a haft, where the mesh's origin doesn't reliably say which end is up
                const auto cls = a_entry.id.weaponClass;
                const bool ammo =
                    cls == static_cast<std::int8_t>(WeaponClass::Arrows) ||
                    cls == static_cast<std::int8_t>(WeaponClass::Bolts);
                const bool oneHanded =
                    cls == static_cast<std::int8_t>(WeaponClass::WarAxe) ||
                    cls == static_cast<std::int8_t>(WeaponClass::Mace);
                const bool headEnd =
                    cls == static_cast<std::int8_t>(WeaponClass::BattleaxeWarhammer) ||
                    cls == static_cast<std::int8_t>(WeaponClass::Staff) ||
                    cls == static_cast<std::int8_t>(WeaponClass::Crossbow);
                pose = ammo      ? PreviewFraming::Pose::kAmmo
                     : oneHanded ? PreviewFraming::Pose::kHeadEndTurned
                     : headEnd   ? PreviewFraming::Pose::kHeadEnd
                                 : PreviewFraming::Pose::kDiagonal;
            }
            const float bgLift = (kind == PreviewGrid::SceneKind::kBrows ||
                                  kind == PreviewGrid::SceneKind::kFacialHair)
                                     ? 0.30f
                                     : 0.0f;
            const bool figure = a_entry.id.mannequinPathCount != 0 &&
                                PreviewGrid::MannequinFor(kind, a_entry.id.slotMask) ==
                                    PreviewGrid::MannequinKind::kFigure;
            const auto headScene =
                kind == PreviewGrid::SceneKind::kEyes
                    ? PreviewFraming::HeadScene::kEyes
                    : kind == PreviewGrid::SceneKind::kFacialHair
                          ? PreviewFraming::HeadScene::kFacialHair
                          : kind == PreviewGrid::SceneKind::kHair
                                ? PreviewFraming::HeadScene::kHair
                                : kind == PreviewGrid::SceneKind::kHeadPart
                                      ? PreviewFraming::HeadScene::kPart
                                      : PreviewFraming::HeadScene::kNone;
            const auto crop =
                PreviewFraming::CropFor(figure, a_entry.id.slotMask, headScene);
            if (!PreviewRenderer::RenderThumbnail(device, ctx, meshes, size, pose,
                                                  bgLift, crop,
                                                  PreviewFraming::MayShowBack(a_entry.id.slotMask),
                                                  rgba, times)) {
                a_entry.meta.state = PreviewGrid::State::kFailed;
                ++a_s.stats.failed;
                return;
            }

            const auto   file        = PreviewDiskCache::PathFor(a_key, a_entry.id.plugin,
                                                                 a_entry.id.label.empty() ? a_entry.id.editorId
                                                                                          : a_entry.id.label);
            const bool   wrote       = PreviewPng::WriteRgba(file, rgba, size, size);
            if (!wrote) {
                a_entry.meta.state = PreviewGrid::State::kFailed;
                ++a_s.stats.failed;
                return;
            }
            const auto  utf8 = file.u8string();  // FUCK reads paths as UTF-8
            FUCK::Image image(std::string{ utf8.begin(), utf8.end() }.c_str());
            if (!image.IsLoaded()) {
                std::error_code rmEc;
                std::filesystem::remove(file, rmEc);
                a_entry.meta.state = PreviewGrid::State::kFailed;
                ++a_s.stats.failed;
                spdlog::warn(
                    "PreviewCache: '{}' was written but FUCK couldn't load it back, so it's deleted and rebuilt",
                             a_key);
                return;
            }
            PreviewDiskCache::MarkReady(a_key, size, size);
            a_entry.image           = std::move(image);
            a_entry.meta.state      = PreviewGrid::State::kReady;
            a_entry.meta.readyFrame = PreviewFrame::Current();
            ++a_s.stats.built;
        }
    }  // namespace

    std::string Request(const PreviewGrid::SceneIdentity& a_id, std::uint32_t a_orderHint,
                        std::string_view a_label) {
        auto& s = Get();
        auto stamped = a_id;
        Mannequin::Compose(stamped);
        stamped.scopeTags = PreviewScopes::TagsFor(PreviewScopes::Snapshot(),
                                                   stamped.modelPaths);
        const auto key = PreviewGrid::DiskKeyFor(stamped);
        const auto now = PreviewFrame::Current();
        const auto it  = s.entries.find(key);
        if (it == s.entries.end()) {
            // First sight also arms the Present hook, so the frame clock
            // runs even in a session where no dye ever installed it.
            OS::DyeTexture::EnsurePresent();
            Entry e;
            e.id                = stamped;
            e.id.label          = a_label;
            e.meta.requestFrame = now;
            e.meta.lastUsed     = now;
            e.meta.orderHint    = a_orderHint;
            e.meta.state        = PreviewGrid::State::kQueued;
            s.entries.emplace(key, std::move(e));
            return key;
        }
        it->second.meta.lastUsed  = now;
        it->second.meta.orderHint = a_orderHint;  // the screen may have scrolled
        if (it->second.meta.state == PreviewGrid::State::kQueued) {
            it->second.meta.requestFrame = now;  // still wanted this present
        }
        return key;
    }

    ImTextureID Texture(const std::string& a_diskKey) {
        auto&      s  = Get();
        const auto it = s.entries.find(a_diskKey);
        if (it == s.entries.end() ||
            it->second.meta.state != PreviewGrid::State::kReady ||
            !it->second.image.IsLoaded()) {
            return static_cast<ImTextureID>(0);
        }
        it->second.meta.lastUsed = PreviewFrame::Current();
        return it->second.image.GetID();
    }

    bool Failed(const std::string& a_diskKey) {
        auto&      s  = Get();
        const auto it = s.entries.find(a_diskKey);
        return it != s.entries.end() &&
               it->second.meta.state == PreviewGrid::State::kFailed;
    }

    float RevealAlpha(const std::string& a_diskKey) {
        auto&      s  = Get();
        const auto it = s.entries.find(a_diskKey);
        if (it == s.entries.end()) {
            return 1.0f;
        }
        return PreviewGrid::RevealAlpha(it->second.meta.readyFrame,
                                        PreviewFrame::Current());
    }

    void Drain() {
        auto&      s  = Get();
        const auto t0 = std::chrono::steady_clock::now();
        const auto now = PreviewFrame::Current();

        std::vector<std::string>            keys;
        std::vector<PreviewGrid::EntryMeta> metas;
        keys.reserve(s.entries.size());
        metas.reserve(s.entries.size());
        for (const auto& [key, e] : s.entries) {
            keys.push_back(key);
            metas.push_back(e.meta);
        }
        const auto stale = PreviewGrid::PruneSelection(metas, now);
        if (!stale.empty()) {
            for (const auto idx : stale) {
                s.entries.erase(keys[idx]);
            }
            s.stats.pruned += stale.size();
            keys.clear();
            metas.clear();
            for (const auto& [key, e] : s.entries) {
                keys.push_back(key);
                metas.push_back(e.meta);
            }
        }

        // 2. Disk hits load until the frame's budget is spent, as each is quick. A disk failure marks. A miss builds cold, and is the
        // frame's whole budget, so only the first thing done in a frame may be one
        for (bool first = true;; first = false) {
            const auto next = PreviewGrid::NextToBuild(metas);
            if (!next) {
                // Queue idle: the batched manifest write happens here, never per thumbnail.
                PreviewDiskCache::FlushIfDirty();
                break;
            }
            if (!first && MsSince(t0) > kDiskLoadBudgetMs) {
                break;
            }
            const auto& key   = keys[*next];
            auto&       entry = s.entries.at(key);
            const auto  hit   = PreviewDiskCache::Lookup(key);
            if (hit.status == PreviewManifest::Status::kFailed) {
                entry.meta.state = PreviewGrid::State::kFailed;
                ++s.stats.failed;
            } else if (hit.status == PreviewManifest::Status::kReady) {
                const auto  utf8 = hit.file.u8string();
                FUCK::Image image(std::string{ utf8.begin(), utf8.end() }.c_str());
                if (image.IsLoaded()) {
                    entry.image           = std::move(image);
                    entry.meta.state      = PreviewGrid::State::kReady;
                    entry.meta.readyFrame = PreviewFrame::Current();
                    ++s.stats.loaded;
                } else if (first) {
                    // The manifest says ready and the disk disagrees: the disk wins and the card rebuilds cold.
                    BuildOne(s, key, entry);
                    break;
                } else {
                    break;
                }
            } else if (first) {
                BuildOne(s, key, entry);
                break;
            } else {
                break;
            }
            metas[*next] = entry.meta;
        }

        // 3. LRU past the cap moves the handle to the pending list; the
        // release itself is next frame's first act.
        for (;;) {
            metas.clear();
            keys.clear();
            for (const auto& [key, e] : s.entries) {
                keys.push_back(key);
                metas.push_back(e.meta);
            }
            const auto victim = PreviewGrid::LruVictim(metas, kLruCap, now);
            if (!victim) {
                break;
            }
            auto& e = s.entries.at(keys[*victim]);
            s.pendingRelease.push_back(std::move(e.image));
            s.entries.erase(keys[*victim]);
            ++s.stats.evicted;
        }

        const double ms = MsSince(t0);
        ++s.harness.drains;
        if (ms > 33.0) {
            ++s.harness.over33;
        }
        if (ms > 50.0) {
            ++s.harness.over50;
        }
        s.harness.maxMs = (std::max)(s.harness.maxMs, ms);
        if (s.harness.ring.size() < 4096) {
            s.harness.ring.push_back(ms);
        }
    }

    void ReleasePending() {
        auto& s = Get();
        s.pendingRelease.clear();
    }

    void ForgetAll() {
        auto& s = Get();
        for (auto& [key, e] : s.entries) {
            s.pendingRelease.push_back(std::move(e.image));
        }
        const auto n = s.entries.size();
        s.entries.clear();
        s.stats.evicted += n;
        spdlog::info("PreviewCache: dropped {} card(s) held in memory, so the rebuilt cache is used now", n);
    }

    void OnEditorClose() {
        auto& s = Get();
        if (!Settings::GetSingleton().previewDiskCache) {
            PreviewDiskCache::RebuildAll();
        } else {
            PreviewDiskCache::FlushIfDirty();
        }
        if (s.harness.drains == 0) {
            return;
        }
        double p95 = 0.0;
        if (!s.harness.ring.empty()) {
            auto sorted = s.harness.ring;
            std::sort(sorted.begin(), sorted.end());
            p95 = sorted[static_cast<std::size_t>(
                static_cast<double>(sorted.size() - 1) * 0.95)];
        }
        spdlog::info("PreviewCache[frames]: drains={} over33={} over50={} "
                     "p95={:.2f}ms max={:.2f}ms",
                     s.harness.drains, s.harness.over33, s.harness.over50, p95,
                     s.harness.maxMs);
        spdlog::info("PreviewCache[drain]: held={} built={} loaded={} failed={} "
                     "pruned={} evicted={}",
                     s.entries.size(), s.stats.built, s.stats.loaded, s.stats.failed,
                     s.stats.pruned, s.stats.evicted);
    }
}  // namespace OS::PreviewCache
