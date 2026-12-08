#include "BodyMorphData.h"

#include "PreviewGrid.h"  // Fnv1a64, pure

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>
#include <cstring>
#include <fstream>

namespace OS::BodyMorphData {
    namespace {
        struct Cursor {
            const std::byte* data{ nullptr };
            std::size_t      size{ 0 };
            std::size_t      at{ 0 };

            [[nodiscard]] bool Need(std::size_t a_bytes) const {
                return a_bytes <= size - at;
            }
            template <class T>
            [[nodiscard]] bool Read(T& a_out) {
                if (!Need(sizeof(T))) {
                    return false;
                }
                std::memcpy(&a_out, data + at, sizeof(T));
                at += sizeof(T);
                return true;
            }
        };

        constexpr std::size_t kHeaderBytes = 8;   // magic and version, unread
        constexpr std::size_t kDeltaBytes  = 14;  // u16 index + 3 floats
    }  // namespace

    bool Parse(const std::byte* a_data, std::size_t a_size, DeltaSets& a_out) {
        if (!a_data || a_size < kHeaderBytes + sizeof(std::uint32_t)) {
            return false;
        }
        Cursor cur{ a_data, a_size, kHeaderBytes };
        std::uint32_t setCount = 0;
        if (!cur.Read(setCount)) {
            return false;
        }
        // A file claiming more sets than could fit even at their minimum size
        // is refused before a single allocation.
        if (setCount > a_size) {
            return false;
        }

        DeltaSets parsed;
        parsed.reserve(setCount);
        for (std::uint32_t s = 0; s < setCount; ++s) {
            std::uint8_t nameLen = 0;
            if (!cur.Read(nameLen) || !cur.Need(nameLen)) {
                return false;
            }
            std::string name(reinterpret_cast<const char*>(cur.data + cur.at), nameLen);
            cur.at += nameLen;

            std::uint16_t count = 0;
            if (!cur.Read(count) || !cur.Need(static_cast<std::size_t>(count) * kDeltaBytes)) {
                return false;
            }
            DeltaSet set;
            set.indices.reserve(count);
            set.deltas.reserve(count);
            for (std::uint16_t d = 0; d < count; ++d) {
                std::uint16_t       index = 0;
                std::array<float, 3> delta{};
                if (!cur.Read(index) || !cur.Read(delta[0]) || !cur.Read(delta[1]) ||
                    !cur.Read(delta[2])) {
                    return false;
                }
                set.indices.push_back(index);
                set.deltas.push_back(delta);
            }
            parsed.emplace(std::move(name), std::move(set));
        }

        if (cur.at != a_size) {
            return false;
        }
        a_out = std::move(parsed);
        return true;
    }

    namespace {
        constexpr const char* kTag = "b15";
    }

    std::string CardIdentity(std::string_view a_presetName, const SliderValues& a_values,
                             float a_weight01, std::string_view a_setName) {
        std::vector<std::pair<std::string_view, float>> sorted;
        sorted.reserve(a_values.size());
        for (const auto& [name, value] : a_values) {
            sorted.emplace_back(name, value);
        }
        std::sort(sorted.begin(), sorted.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });

        std::string folded;
        folded.reserve(sorted.size() * 12 + 24);
        folded.append(kTag);
        folded.push_back('|');
        folded.append("w=");
        folded.append(std::to_string(
            static_cast<std::int64_t>(std::lround(static_cast<double>(a_weight01) * 10000.0))));
        folded.push_back('|');
        if (!a_setName.empty()) {
            folded.append("s=");
            folded.append(a_setName);
            folded.push_back('|');
        }
        for (const auto& [name, value] : sorted) {
            folded.append(name);
            folded.push_back('=');
            const auto ticks =
                static_cast<std::int64_t>(std::lround(static_cast<double>(value) * 10000.0));
            folded.append(std::to_string(ticks));
            folded.push_back(';');
        }

        std::string out{ "body:" };
        out.append(a_presetName);
        out.push_back(':');
        char hex[17]{};
        std::snprintf(hex, sizeof hex, "%016llx",
                      static_cast<unsigned long long>(PreviewGrid::Fnv1a64(folded)));
        out.append(hex);
        return out;
    }

    std::vector<std::array<float, 3>> Accumulate(const DeltaSets&    a_sets,
                                                 const SliderRules&  a_rules,
                                                 const SliderValues& a_values,
                                                 std::size_t         a_vertexCount,
                                                 float               a_weight01) {
        std::vector<std::array<float, 3>> field(a_vertexCount, std::array<float, 3>{});
        for (const auto& [name, rule] : a_rules) {
            if (!SliderMovesVertices(rule)) {
                continue;
            }
            const auto set = a_sets.find(rule.dataName);
            if (set == a_sets.end()) {
                continue;
            }
            const auto  named  = a_values.find(name);
            const float weight = SliderWeight(rule, named != a_values.end(),
                                              named != a_values.end() ? named->second : 0.0f,
                                              a_weight01);
            if (weight == 0.0f) {
                continue;
            }
            const auto& indices = set->second.indices;
            const auto& deltas  = set->second.deltas;
            for (std::size_t d = 0; d < indices.size() && d < deltas.size(); ++d) {
                const std::size_t v = indices[d];
                if (v >= a_vertexCount) {
                    continue;  // third-party content; the mesh bounds it
                }
                field[v][0] += deltas[d][0] * weight;
                field[v][1] += deltas[d][1] * weight;
                field[v][2] += deltas[d][2] * weight;
            }
        }
        return field;
    }

    bool ParseTri(const std::byte* a_data, std::size_t a_size, DeltaSets& a_out,
                  std::string* a_shapeName) {
        if (!a_data || a_size < 6) {
            return false;
        }
        if (std::memcmp(a_data, "PIRT", 4) != 0) {
            return false;
        }
        Cursor cur{ a_data, a_size, 4 };

        // A name is length-prefixed by one byte here, unlike the .osd's, and an
        // empty one is legal content rather than an error.
        const auto readName = [&](std::string& a_name) {
            std::uint8_t len = 0;
            if (!cur.Read(len) || !cur.Need(len)) {
                return false;
            }
            a_name.assign(reinterpret_cast<const char*>(cur.data + cur.at), len);
            cur.at += len;
            return true;
        };

        DeltaSets parsed;
        std::uint16_t shapeCount = 0;
        if (!cur.Read(shapeCount)) {
            return false;
        }
        for (std::uint16_t s = 0; s < shapeCount; ++s) {
            std::string shapeName;
            if (!readName(shapeName)) {
                return false;
            }
            // The first shape names the file. A body carries one; reporting
            // the first is what lets a caller check the pairing.
            if (a_shapeName && a_shapeName->empty()) {
                *a_shapeName = shapeName;
            }
            std::uint16_t morphCount = 0;
            if (!cur.Read(morphCount)) {
                return false;
            }
            for (std::uint16_t m = 0; m < morphCount; ++m) {
                std::string morphName;
                if (!readName(morphName)) {
                    return false;
                }
                float         multiplier = 0.0f;
                std::uint16_t vertexCount = 0;
                if (!cur.Read(multiplier) || !cur.Read(vertexCount)) {
                    return false;
                }
                if (!cur.Need(static_cast<std::size_t>(vertexCount) * 8)) {
                    return false;
                }
                if (s != 0) {
                    cur.at += static_cast<std::size_t>(vertexCount) * 8;
                    continue;
                }
                auto& set = parsed[morphName];
                set.indices.reserve(set.indices.size() + vertexCount);
                set.deltas.reserve(set.deltas.size() + vertexCount);
                for (std::uint16_t v = 0; v < vertexCount; ++v) {
                    std::uint16_t index = 0;
                    std::int16_t  dx = 0, dy = 0, dz = 0;
                    if (!cur.Read(index) || !cur.Read(dx) || !cur.Read(dy) ||
                        !cur.Read(dz)) {
                        return false;
                    }
                    set.indices.push_back(index);
                    set.deltas.push_back({ static_cast<float>(dx) * multiplier,
                                           static_cast<float>(dy) * multiplier,
                                           static_cast<float>(dz) * multiplier });
                }
            }
        }

        std::uint16_t uvShapeCount = 0;
        if (!cur.Read(uvShapeCount)) {
            return false;
        }
        for (std::uint16_t s = 0; s < uvShapeCount; ++s) {
            std::string shapeName;
            if (!readName(shapeName)) {
                return false;
            }
            std::uint16_t morphCount = 0;
            if (!cur.Read(morphCount)) {
                return false;
            }
            for (std::uint16_t m = 0; m < morphCount; ++m) {
                std::string morphName;
                if (!readName(morphName)) {
                    return false;
                }
                float         multiplier = 0.0f;
                std::uint16_t vertexCount = 0;
                if (!cur.Read(multiplier) || !cur.Read(vertexCount)) {
                    return false;
                }
                const std::size_t bytes = static_cast<std::size_t>(vertexCount) * 6;
                if (!cur.Need(bytes)) {
                    return false;
                }
                cur.at += bytes;
            }
        }

        if (cur.at != a_size) {
            return false;
        }
        a_out = std::move(parsed);
        return true;
    }

    bool ParseTriFile(const std::string& a_path, DeltaSets& a_out,
                      std::string* a_shapeName) {
        std::ifstream file(a_path, std::ios::binary | std::ios::ate);
        if (!file) {
            return false;
        }
        const auto size = file.tellg();
        if (size <= 0) {
            return false;
        }
        std::vector<std::byte> bytes(static_cast<std::size_t>(size));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(bytes.data()),
                       static_cast<std::streamsize>(bytes.size()))) {
            return false;
        }
        return ParseTri(bytes.data(), bytes.size(), a_out, a_shapeName);
    }

    bool ParseFile(const std::string& a_path, DeltaSets& a_out) {
        std::ifstream file(a_path, std::ios::binary | std::ios::ate);
        if (!file) {
            return false;
        }
        const auto size = file.tellg();
        if (size <= 0) {
            return false;
        }
        std::vector<std::byte> bytes(static_cast<std::size_t>(size));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(bytes.data()),
                       static_cast<std::streamsize>(bytes.size()))) {
            return false;
        }
        return Parse(bytes.data(), bytes.size(), a_out);
    }

    std::string DeltaKey(std::string a_osdFile, const std::string& a_setName) {
        std::transform(a_osdFile.begin(), a_osdFile.end(), a_osdFile.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return a_osdFile + "\\" + a_setName;
    }
}  // namespace OS::BodyMorphData
