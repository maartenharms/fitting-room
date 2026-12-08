#include "PCH.h"

#include "BodyMorphSource.h"

#include <tinyxml2.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string_view>

namespace OS::BodyMorphSource {
    namespace {
        std::map<std::string, Source, std::less<>>& Cache() {
            static std::map<std::string, Source, std::less<>> cache;
            return cache;
        }

        [[nodiscard]] bool BoolAttr(const tinyxml2::XMLElement& a_node, const char* a_name) {
            bool value = false;
            return a_node.QueryBoolAttribute(a_name, &value) == tinyxml2::XML_SUCCESS && value;
        }

        [[nodiscard]] float FloatAttr(const tinyxml2::XMLElement& a_node, const char* a_name) {
            float value = 0.0f;
            return a_node.QueryFloatAttribute(a_name, &value) == tinyxml2::XML_SUCCESS ? value
                                                                                       : 0.0f;
        }

        [[nodiscard]] std::string TextOf(const tinyxml2::XMLElement* a_node) {
            if (!a_node) {
                return {};
            }
            const char* t = a_node->GetText();
            return t ? std::string{ t } : std::string{};
        }

        struct DataRef {
            std::string file;
            std::string set;
        };

        [[nodiscard]] DataRef SplitDataRef(std::string a_text) {
            std::replace(a_text.begin(), a_text.end(), '/', '\\');
            const auto slash = a_text.rfind('\\');
            if (slash == std::string::npos) {
                return { {}, a_text };  // no file half: a set in the default .osd
            }
            return { a_text.substr(0, slash), a_text.substr(slash + 1) };
        }
    }  // namespace

    void Clear() {
        Cache().clear();
    }

    const Source* ForRuntime(const std::string& a_bodyMeshPath) {
        if (a_bodyMeshPath.empty()) {
            return nullptr;
        }
        const std::string cacheKey = "tri|" + a_bodyMeshPath;
        auto&             cache    = Cache();
        if (const auto it = cache.find(cacheKey); it != cache.end()) {
            return it->second.Usable() ? &it->second : nullptr;
        }
        Source& out = cache[cacheKey];

        std::filesystem::path mesh(a_bodyMeshPath);
        std::string           stem = mesh.stem().string();
        if (stem.size() > 2 && stem[stem.size() - 2] == '_' &&
            (stem.back() == '0' || stem.back() == '1')) {
            stem.erase(stem.size() - 2);
        }
        const auto triPath =
            std::filesystem::path("Data") / "meshes" / mesh.parent_path() / (stem + ".tri");

        std::error_code ec;
        if (!std::filesystem::exists(triPath, ec)) {
            spdlog::warn("BodyMorphSource: no runtime morph data at '{}', so '{}' gets no card",
                         triPath.string(), a_bodyMeshPath);
            return nullptr;
        }
        std::string triShape;
        if (!BodyMorphData::ParseTriFile(triPath.string(), out.deltas, &triShape)) {
            spdlog::warn("BodyMorphSource: '{}' isn't valid runtime morph data",
                         triPath.string());
            return nullptr;
        }

        out.referenceMesh = a_bodyMeshPath;
        out.shapes.push_back(ShapeRules{ triShape, {} });
        for (const auto& [name, ignored] : out.deltas) {
            BodyMorphData::SliderRule rule;
            rule.dataName                = name;
            out.shapes.front().rules[name] = rule;
        }
        std::size_t span = 0;
        for (const auto& [ignored, set] : out.deltas) {
            for (const auto index : set.indices) {
                span = (std::max)(span, static_cast<std::size_t>(index) + 1);
            }
        }
        spdlog::info("BodyMorphSource: runtime '{}' from '{}' shape '{}' morphs {} span {}",
                     a_bodyMeshPath, triPath.string(), triShape, out.deltas.size(), span);
        return out.Usable() ? &out : nullptr;
    }

    const Source* For(const std::string& a_projectFile, const std::string& a_setName) {
        const std::string cacheKey = a_projectFile + "|" + a_setName;
        auto&             cache    = Cache();
        if (const auto it = cache.find(cacheKey); it != cache.end()) {
            return it->second.Usable() ? &it->second : nullptr;
        }
        // Cached either way, so a project that cannot be read is not re-parsed
        // once per card for the whole session.
        Source& out = cache[cacheKey];

        tinyxml2::XMLDocument doc;
        if (doc.LoadFile(a_projectFile.c_str()) != tinyxml2::XML_SUCCESS) {
            spdlog::warn("BodyMorphSource: '{}' would not open as XML, so '{}' gets no "
                         "card.",
                         a_projectFile, a_setName);
            return nullptr;
        }
        auto* root = doc.FirstChildElement("SliderSetInfo");
        if (!root) {
            spdlog::warn("BodyMorphSource: '{}' has no <SliderSetInfo>, so '{}' gets no "
                         "card.",
                         a_projectFile, a_setName);
            return nullptr;
        }

        std::string dataFolder;
        const auto defaultOsd =
            std::filesystem::path(a_projectFile).stem().string() + ".osd";
        // Every .osd this set's runs name, already resolved.
        std::set<std::string> osdFiles;
        for (auto* set = root->FirstChildElement("SliderSet"); set;
             set = set->NextSiblingElement("SliderSet")) {
            const char* name = set->Attribute("name");
            if (!name || a_setName != name) {
                continue;
            }
            const auto folder = TextOf(set->FirstChildElement("DataFolder"));
            const auto source = TextOf(set->FirstChildElement("SourceFile"));
            if (folder.empty() || source.empty()) {
                spdlog::warn(
                    "BodyMorphSource: '{}' names set '{}' with DataFolder '{}' and SourceFile '{}', and both are "
                    "needed, so it gets no card",
                             a_projectFile, a_setName, folder, source);
                return nullptr;
            }
            dataFolder = folder;
            out.referenceMesh =
                "CalienteTools\\BodySlide\\ShapeData\\" + folder + "\\" + source;

            for (auto* shape = set->FirstChildElement("Shape"); shape;
                 shape = shape->NextSiblingElement("Shape")) {
                const char* target = shape->Attribute("target");
                if (target && *target) {
                    out.shapes.push_back(ShapeRules{ target, {} });
                }
            }
            const auto ruleSlot = [&out](std::string_view a_target)
                -> BodyMorphData::SliderRules* {
                for (auto& s : out.shapes) {
                    if (s.shape == a_target) {
                        return &s.rules;
                    }
                }
                return nullptr;
            };

            for (auto* slider = set->FirstChildElement("Slider"); slider;
                 slider = slider->NextSiblingElement("Slider")) {
                const char* sliderName = slider->Attribute("name");
                if (!sliderName || !*sliderName) {
                    continue;
                }
                BodyMorphData::SliderRule proto;
                proto.small  = FloatAttr(*slider, "small");
                proto.big    = FloatAttr(*slider, "big");
                proto.invert = BoolAttr(*slider, "invert");
                proto.zap    = BoolAttr(*slider, "zap");
                proto.uv     = BoolAttr(*slider, "uv");
                for (auto* data = slider->FirstChildElement("Data"); data;
                     data = data->NextSiblingElement("Data")) {
                    const auto ref = SplitDataRef(TextOf(data));
                    if (ref.set.empty()) {
                        continue;
                    }
                    const auto refFile = ref.file.empty() ? defaultOsd : ref.file;
                    osdFiles.insert(refFile);
                    const char* target = data->Attribute("target");
                    auto*       slot =
                        target && *target
                                  ? ruleSlot(target)
                                  : (out.shapes.empty() ? nullptr : &out.shapes.front().rules);
                    if (!slot) {
                        continue;
                    }
                    auto rule     = proto;
                    rule.dataName = BodyMorphData::DeltaKey(refFile, ref.set);
                    slot->emplace(sliderName, std::move(rule));
                }
            }
            break;
        }
        if (out.referenceMesh.empty() || out.RuleCount() == 0) {
            spdlog::warn(
                "BodyMorphSource: '{}' gave set '{}' no reference mesh ({}), {} shape(s) and {} slider rule(s), so it "
                "gets no card",
                         a_projectFile, a_setName,
                         out.referenceMesh.empty() ? "none" : out.referenceMesh,
                         out.shapes.size(), out.RuleCount());
            return nullptr;
        }

        const auto shapeData = std::filesystem::path(a_projectFile)
                                   .parent_path()   // SliderSets
                                   .parent_path()   // BodySlide
                                   / "ShapeData" / dataFolder;

        for (const auto& fileName : osdFiles) {
            const auto osdPath = shapeData / fileName;
            std::error_code ec;
            if (!std::filesystem::exists(osdPath, ec)) {
                spdlog::warn("BodyMorphSource: no morph data at '{}', so '{}' gets no card",
                             osdPath.string(), a_setName);
                return nullptr;
            }
            BodyMorphData::DeltaSets fileSets;
            if (!BodyMorphData::ParseFile(osdPath.string(), fileSets)) {
                spdlog::warn("BodyMorphSource: '{}' isn't valid morph data, so '{}' gets no card",
                             osdPath.string(), a_setName);
                return nullptr;
            }
            for (auto& [runName, set] : fileSets) {
                out.deltas.emplace(BodyMorphData::DeltaKey(fileName, runName), std::move(set));
            }
        }
        std::string shapeLine;
        for (const auto& s : out.shapes) {
            if (!shapeLine.empty()) {
                shapeLine += ' ';
            }
            shapeLine += s.shape;
            shapeLine += '=';
            shapeLine += std::to_string(s.rules.size());
        }
        std::string osdLine;
        for (const auto& f : osdFiles) {
            osdLine += (osdLine.empty() ? "" : ", ") + f;
        }
        spdlog::debug("BodyMorphSource: '{}' ref '{}' shapes [{}] rules {} deltaSets {} "
                      "osd {} [{}]",
                      a_setName, out.referenceMesh, shapeLine, out.RuleCount(),
                      out.deltas.size(), osdFiles.size(), osdLine);
        return out.Usable() ? &out : nullptr;
    }
}  // namespace OS::BodyMorphSource
