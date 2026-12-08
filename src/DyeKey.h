#pragma once

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>

namespace OS::DyeKey {
    // Is this source one of the engine's own built-in textures rather than the shape's?
    [[nodiscard]] inline bool IsEnginePlaceholder(const char* a_name) {
        return !a_name || std::strncmp(a_name, "BSShader_", 9) == 0;
    }

    // Nothing to key on
    [[nodiscard]] inline bool HasNoIdentity(const char* a_identity) {
        return !a_identity || !*a_identity;
    }

    // Empty for a flat dye, which is what keeps every texture cached before modes existed on exactly the key it already
    // had
    [[nodiscard]] inline std::string RampSuffix(std::uint8_t a_mode, bool a_secondSet,
                                                std::uint8_t a_r2, std::uint8_t a_g2,
                                                std::uint8_t a_b2, std::uint8_t a_gloss) {
        if (a_mode == 0 && !a_secondSet) {
            return {};
        }
        char buf[28]{};
        // The stop bytes are omitted when secondSet is false
        if (!a_secondSet) {
            std::snprintf(buf, sizeof buf, "|m%u:g%02X", static_cast<unsigned>(a_mode),
                          static_cast<unsigned>(a_gloss));
        } else {
            std::snprintf(buf, sizeof buf, "|m%u:%02X%02X%02X:g%02X",
                          static_cast<unsigned>(a_mode), static_cast<unsigned>(a_r2),
                          static_cast<unsigned>(a_g2), static_cast<unsigned>(a_b2),
                          static_cast<unsigned>(a_gloss));
        }
        return std::string(buf);
    }

    // The part of the key that names the mask, when a build reads one
    [[nodiscard]] inline std::string MaskSuffix(const char* a_maskName) {
        if (!a_maskName || !*a_maskName) {
            return {};
        }
        return std::string("|k") + a_maskName;
    }

    [[nodiscard]] inline std::string IrisDiscSuffix(float a_radius, float a_soft,
                                                    float a_broad) {
        if (a_radius == 0.24f && a_soft == 0.25f && a_broad == 0.25f) {
            return {};
        }
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "|i%03d%03d%03d",
                      static_cast<int>(a_radius * 100.0f) % 1000,
                      static_cast<int>(a_soft * 100.0f) % 1000,
                      static_cast<int>(a_broad * 100.0f) % 1000);
        return buf;
    }

    // The part of a masked key that says which side of the iris disc takes colour, and what the far side takes
    [[nodiscard]] inline std::string MaskDyeSuffix(bool a_irisSet, bool a_scleraSet,
                                                   std::uint8_t a_r, std::uint8_t a_g,
                                                   std::uint8_t a_b, bool a_splitSet = false,
                                                   std::uint8_t a_r2 = 0,
                                                   std::uint8_t a_g2 = 0,
                                                   std::uint8_t a_b2 = 0) {
        std::string out;
        if (!(a_irisSet && !a_scleraSet)) {
            char buf[20]{};
            if (a_scleraSet) {
                std::snprintf(buf, sizeof buf, "|s%02X%02X%02X%s",
                              static_cast<unsigned>(a_r), static_cast<unsigned>(a_g),
                              static_cast<unsigned>(a_b), a_irisSet ? "" : ":ni");
            } else {
                // Neither side coloured: nothing a caller should ever ask for,
                // but a distinct spelling beats colliding with iris-only.
                std::snprintf(buf, sizeof buf, "|s-:ni");
            }
            out = buf;
        }
        if (a_splitSet) {
            char buf[12]{};
            std::snprintf(buf, sizeof buf, "|e%02X%02X%02X", static_cast<unsigned>(a_r2),
                          static_cast<unsigned>(a_g2), static_cast<unsigned>(a_b2));
            out += buf;
        }
        return out;
    }

    [[nodiscard]] inline std::string EnvMaskSuffix(float a_feather, float a_gap,
                                                   bool a_red = false,
                                                   std::uint8_t a_cut = 128) {
        const auto mil = [](float a_v) {
            const int v = static_cast<int>(a_v * 1000.0f + 0.5f);
            return v < 0 ? 0 : (v > 9999 ? 9999 : v);
        };
        char buf[24]{};
        std::snprintf(buf, sizeof buf, "|m%04d%04d%s:c%02X", mil(a_feather), mil(a_gap),
                      a_red ? ":r" : "", static_cast<unsigned>(a_cut));
        return buf;
    }
}  // namespace OS::DyeKey
