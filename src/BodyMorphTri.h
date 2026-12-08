#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The morph names a built mesh actually carries, read out of the trip file BodySlide writes beside it
namespace OS::BodyMorphTri {
    // A tri with more shapes or morphs than this is not one BodySlide wrote
    inline constexpr std::size_t kMaxShapes = 4096;
    inline constexpr std::size_t kMaxNames  = 65536;

    namespace detail {
        struct Cursor {
            std::string_view bytes;
            std::size_t      at{ 0 };
            bool             ok{ true };

            [[nodiscard]] bool Have(std::size_t a_n) const {
                return ok && a_n <= bytes.size() - at;
            }

            void Skip(std::size_t a_n) {
                if (!Have(a_n)) {
                    ok = false;
                    return;
                }
                at += a_n;
            }

            [[nodiscard]] std::uint8_t U8() {
                if (!Have(1)) {
                    ok = false;
                    return 0;
                }
                return static_cast<std::uint8_t>(bytes[at++]);
            }

            [[nodiscard]] std::uint16_t U16() {
                if (!Have(2)) {
                    ok = false;
                    return 0;
                }
                const auto lo = static_cast<std::uint16_t>(
                    static_cast<std::uint8_t>(bytes[at]));
                const auto hi = static_cast<std::uint16_t>(
                    static_cast<std::uint8_t>(bytes[at + 1]));
                at += 2;
                return static_cast<std::uint16_t>(lo | (hi << 8));
            }

            // The name is length-prefixed by one byte, so it can never exceed
            // 255 and no cap of our own is needed on it.
            [[nodiscard]] std::string Str() {
                const auto n = U8();
                if (!Have(n)) {
                    ok = false;
                    return {};
                }
                std::string out{ bytes.substr(at, n) };
                at += n;
                return out;
            }
        };
    }  // namespace detail

    // Every morph name in the file, in file order, duplicates included: a name may appear on more than one shape and
    // the caller is building a set
    [[nodiscard]] inline std::vector<std::string> ParseNames(std::string_view a_bytes) {
        std::vector<std::string> out;
        if (a_bytes.size() < 6 || a_bytes.substr(0, 4) != "PIRT") {
            return out;
        }
        detail::Cursor c{ a_bytes, 4, true };
        const auto     shapes = c.U16();
        if (!c.ok || shapes > kMaxShapes) {
            return {};
        }
        for (std::size_t s = 0; s < shapes; ++s) {
            (void)c.Str();  // the shape's own name, which we do not need
            const auto morphs = c.U16();
            if (!c.ok) {
                return {};
            }
            for (std::size_t m = 0; m < morphs; ++m) {
                auto name = c.Str();
                c.Skip(4);  // the multiplier
                const auto verts = c.U16();
                c.Skip(static_cast<std::size_t>(verts) * 8u);
                if (!c.ok) {
                    return {};
                }
                if (!name.empty() && out.size() < kMaxNames) {
                    out.push_back(std::move(name));
                }
            }
        }
        // Trailing bytes are not an error here, unlike the co-save codec
        return out;
    }

    // The tri BodySlide writes beside a built mesh
    [[nodiscard]] inline std::string TriPathFor(std::string_view a_nifPath) {
        if (a_nifPath.empty()) {
            return {};
        }
        const auto dot = a_nifPath.find_last_of('.');
        if (dot == std::string_view::npos) {
            return {};
        }
        std::string ext{ a_nifPath.substr(dot + 1) };
        for (auto& ch : ext) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        if (ext != "nif") {
            return {};
        }
        std::string stem{ a_nifPath.substr(0, dot) };
        if (stem.size() >= 2 && stem[stem.size() - 2] == '_' &&
            (stem.back() == '0' || stem.back() == '1')) {
            stem.resize(stem.size() - 2);
        }
        if (stem.empty()) {
            return {};
        }
        // Forward slashes throughout, which is what the rest of this codebase
        // folds paths to and what std::filesystem accepts on Windows anyway.
        for (auto& ch : stem) {
            if (ch == '\\') {
                ch = '/';
            }
        }
        return stem + ".tri";
    }
}  // namespace OS::BodyMorphTri
