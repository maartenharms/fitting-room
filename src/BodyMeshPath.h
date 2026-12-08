#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace RE {
    class Actor;
}

namespace OS {
    // The mesh key for the body this character is actually wearing
    [[nodiscard]] std::string BuiltBodyMeshKey(RE::Actor* a_actor);

    // Lowercased, backslashed, with the parts that differ between the two sources removed: a leading Data\ or meshes\,
    // the .nif extension, and the _0 / _1 weight suffix
    [[nodiscard]] inline std::string BodyMeshKey(std::string_view a_path) {
        std::string out;
        out.reserve(a_path.size());
        for (const char raw : a_path) {
            const char c = raw == '/' ? '\\' : raw;
            // Collapse repeated separators; the two sources disagree about
            // whether a joined path doubles them.
            if (c == '\\' && (out.empty() || out.back() == '\\')) {
                continue;
            }
            out.push_back(
                static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
        while (!out.empty() && (out.back() == '\\' || out.back() == ' ')) {
            out.pop_back();
        }

        constexpr std::string_view kData{ "data\\" };
        if (out.starts_with(kData)) {
            out.erase(0, kData.size());
        }
        constexpr std::string_view kMeshes{ "meshes\\" };
        if (out.starts_with(kMeshes)) {
            out.erase(0, kMeshes.size());
        }

        constexpr std::string_view kNif{ ".nif" };
        if (out.size() > kNif.size() && out.ends_with(kNif)) {
            out.erase(out.size() - kNif.size());
        }
        if (out.size() > 2 && out[out.size() - 2] == '_' &&
            (out.back() == '0' || out.back() == '1')) {
            out.erase(out.size() - 2);
        }
        return out;
    }

    [[nodiscard]] inline std::string BodyMeshKey(std::string_view a_outputPath,
                                                 std::string_view a_outputFile) {
        if (a_outputFile.empty()) {
            return {};  // a set that names no output tells us nothing
        }
        std::string joined(a_outputPath);
        if (!joined.empty()) {
            joined.push_back('\\');
        }
        joined.append(a_outputFile);
        return BodyMeshKey(joined);
    }

    [[nodiscard]] inline std::string BodyMeshModelPath(std::string_view a_key,
                                                       bool             a_genWeights) {
        if (a_key.empty()) {
            return {};
        }
        std::string out(a_key);
        out.append(a_genWeights ? "_1.nif" : ".nif");
        return out;
    }

    // Both sides have to be known for this to mean anything
    [[nodiscard]] inline bool BodyMeshKeysComparable(std::string_view a_left,
                                                     std::string_view a_right) {
        return !a_left.empty() && !a_right.empty();
    }
}  // namespace OS
