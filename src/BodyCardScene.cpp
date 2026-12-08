#include "BodyCardScene.h"

#include "BodyMorphData.h"
#include "BodyMorphSource.h"
#include "BodySlideCatalog.h"
#include "BodyWeight.h"
#include "CoveredSets.h"
#include "Mannequin.h"
#include "Settings.h"

#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace OS::BodyCardScene {
    namespace {
        [[nodiscard]] std::string ProjectFor(const BodySlideCatalogSnapshot& a_catalog,
                                             const std::string&              a_set) {
            for (const auto& item : a_catalog.presets) {
                if (item.seed.sourceSet == a_set && !item.projectFile.empty()) {
                    return item.projectFile.string();
                }
            }
            if (const auto it = a_catalog.projectForSet.find(a_set);
                it != a_catalog.projectForSet.end()) {
                return it->second;
            }
            return {};
        }

        [[nodiscard]] const std::string& CoveredFor(
            const BodySlideCatalogSnapshot& a_catalog, const std::string& a_set) {
            if (!Settings::GetSingleton().sfwBodyCards || a_set.empty()) {
                return a_set;
            }
            struct Entry {
                std::uint64_t generation{ 0 };
                std::string   covered;
            };
            static std::unordered_map<std::string, Entry> cache;
            auto&                                         slot = cache[a_set];
            if (slot.generation == a_catalog.generation && !slot.covered.empty()) {
                return slot.covered;
            }

            std::vector<CoveredSets::Candidate> candidates;
            candidates.reserve(a_catalog.outputForSet.size());
            for (const auto& [name, output] : a_catalog.outputForSet) {
                candidates.push_back(CoveredSets::Candidate{
                    name, FamilyFromSetSignature(name), output });
            }
            std::string_view output;
            if (const auto it = a_catalog.outputForSet.find(a_set);
                it != a_catalog.outputForSet.end()) {
                output = it->second;
            }
            const auto family = FamilyFromSetSignature(a_set);
            auto found = CoveredSets::CoveredSiblingFor(a_set, family, output,
                                                        candidates);
            bool byFamily = false;
            if (found.empty()) {
                found    = CoveredSets::BestCoveredForFamily(family, candidates);
                byFamily = !found.empty();
            }

            slot.generation = a_catalog.generation;
            slot.covered    = found.empty() ? a_set : std::string{ found };
            static std::unordered_set<std::string> told;
            if (told.insert(a_set).second) {
                if (found.empty()) {
                    spdlog::info(
                        "BodyCardScene: no covered build for slider set '{}' or its family, so its SFW cards draw "
                        "uncovered",
                                 a_set);
                } else {
                    spdlog::info("BodyCardScene: SFW cards are on; '{}' builds from "
                                 "'{}' instead{}.",
                                 a_set, slot.covered,
                                 byFamily ? " (its own set is not installed, so this "
                                            "is the family's covered build)"
                                          : "");
                }
            }
            return slot.covered;
        }
    }  // namespace

    Context MakeContext(const BodySlideCatalogSnapshot* a_catalog, RE::Actor* a_target) {
        Context ctx;
        ctx.catalog  = a_catalog;
        ctx.extras   = Mannequin::SubjectExtras();
        ctx.bodyPath = Mannequin::BodyPath();
        ctx.weight01 =
            BodyMorphData::SnapWeight(BodyWeight::Of(a_target) / 100.0f);
        ctx.ready = a_catalog && !a_catalog->presets.empty();
        return ctx;
    }

    Scene Build(const Context& a_ctx, std::string_view a_presetName,
                const std::vector<BodySliderValue>& a_sliders,
                const std::string&                  a_requestedSet) {
        Scene out;
        if (!a_ctx.catalog) {
            return out;
        }
        const auto& a_setName = CoveredFor(*a_ctx.catalog, a_requestedSet);
        if (a_sliders.empty() || a_setName.empty()) {
            out.noCardKey = "$MFR_Body_NoCardNoValues";
            if (a_ctx.ready) {
                static std::unordered_set<std::string> told;
                if (told.insert(std::string{ a_presetName }).second) {
                    spdlog::warn("BodyCardScene: preset '{}' has {} and source set '{}', so it gets no card",
                                 a_presetName,
                                 a_sliders.empty() ? "no slider values" : "slider values",
                                 a_setName.empty() ? "(none)" : a_setName);
                }
            }
            return out;
        }

        const auto project = ProjectFor(*a_ctx.catalog, a_setName);
        if (project.empty()) {
            out.noCardKey = "$MFR_Body_NoCardSetMissing";
            static std::unordered_set<std::string> told;
            if (told.insert(a_setName).second) {
                spdlog::warn(
                    "BodyCardScene: no BodySlide project declares slider set '{}', so its body isn't installed",
                             a_setName);
            }
        }
        // Cached per set after the first card, so this is a map lookup rather
        // than an XML parse per frame.
        const auto* src =
            project.empty() ? nullptr : BodyMorphSource::For(project, a_setName);

        const bool fromBuiltBody = !src && !a_ctx.bodyPath.empty() && a_ctx.ready;
        if (fromBuiltBody) {
            src = BodyMorphSource::ForRuntime(a_ctx.bodyPath);
        }
        if (!project.empty() && !src) {
            out.noCardKey = "$MFR_Body_NoCardSetUnusable";
        }
        if (!src) {
            return out;
        }
        out.noCardKey = nullptr;

        auto shape         = std::make_shared<PreviewGrid::SceneIdentity::BodyShape>();
        shape->projectFile = project;
        shape->setName     = a_setName;
        shape->runtimeMesh = fromBuiltBody ? a_ctx.bodyPath : std::string{};
        shape->weight01    = a_ctx.weight01;

        BodyMorphData::SliderValues values;
        shape->sliders.reserve(a_sliders.size());
        for (const auto& sl : a_sliders) {
            const float v =
                BodyMorphData::ValueAtWeight(sl.smallValue, sl.bigValue, a_ctx.weight01);
            shape->sliders.emplace_back(sl.name, v);
            values.emplace(sl.name, v);
        }

        out.id.editorId = BodyMorphData::CardIdentity(a_presetName, values,
                                                      a_ctx.weight01, a_setName);
        out.id.modelPaths = { src->referenceMesh };
        out.id.modelPaths.insert(out.id.modelPaths.end(), a_ctx.extras.begin(),
                                 a_ctx.extras.end());
        out.id.morphPathCount = 1;
        out.id.dataRootedPathCount = fromBuiltBody ? 0 : 1;
        out.id.kind                = PreviewGrid::SceneKind::kBody;
        out.id.bodyShape           = std::move(shape);
        out.ok                     = true;
        return out;
    }
}  // namespace OS::BodyCardScene
