#pragma once

#include <cstdint>

namespace OS::DyeRamp {
    enum class Mode : std::uint8_t {
        kFlat       = 0,
        kNacre      = 1,  // two stops mapped over luminance, static
        kIridescent = 2,
        kMetal      = 3,  // hex on the reflective texels, the rest untouched
        kCloth      = 4,  // hex on the non-reflective texels, the rest untouched
        kTwoTone    = 5,  // hex on the cloth, hex2 on the metal
    };

    // An unknown byte is flat, not the last enumerator
    [[nodiscard]] constexpr Mode ModeFromByte(std::uint8_t a_raw) {
        switch (a_raw) {
            case 1:
                return Mode::kNacre;
            case 2:
                return Mode::kIridescent;
            case 3:
                return Mode::kMetal;
            case 4:
                return Mode::kCloth;
            case 5:
                return Mode::kTwoTone;
            default:
                return Mode::kFlat;
        }
    }

    [[nodiscard]] constexpr bool IsMaskMode(Mode a_mode) {
        return a_mode == Mode::kMetal || a_mode == Mode::kCloth || a_mode == Mode::kTwoTone;
    }

    // ---- what a shape gets under an envmask mode ----------------------------
    enum class Take : std::uint8_t {
        kUntouched = 0,  // no write at all: a metal dye on a cloth shape
        kPrimary   = 1,  // the dye's own colour, flat
        kSecond    = 2,  // hex2, flat: a twotone dye on an all-metal shape
        kSplit     = 3,  // a masked build; SplitFor says which side takes what
    };

    // Every ramp or flat mode answers kPrimary whatever the shape, which is the
    // request's own tint on the diffuse: exactly what those modes always did.
    [[nodiscard]] constexpr Take DiffuseTakeFor(Mode a_effective, bool a_reflective,
                                                bool a_hasMask) {
        if (!IsMaskMode(a_effective)) {
            return Take::kPrimary;
        }
        if (a_reflective && a_hasMask) {
            return Take::kSplit;
        }
        // One side of the line for the whole shape, so one flat answer.
        switch (a_effective) {
            case Mode::kMetal:
                return a_reflective ? Take::kPrimary : Take::kUntouched;
            case Mode::kCloth:
                return a_reflective ? Take::kUntouched : Take::kPrimary;
            default:  // kTwoTone
                return a_reflective ? Take::kSecond : Take::kPrimary;
        }
    }

    struct Split {
        Take inside;
        Take outside;
    };

    [[nodiscard]] constexpr Split SplitFor(Mode a_effective) {
        switch (a_effective) {
            case Mode::kMetal:
                return { Take::kPrimary, Take::kUntouched };
            case Mode::kCloth:
                return { Take::kUntouched, Take::kPrimary };
            case Mode::kTwoTone:
                return { Take::kSecond, Take::kPrimary };
            default:
                return { Take::kPrimary, Take::kPrimary };
        }
    }

    // ---- which map carries the split ----------------------------------------
    enum class MapSource : std::uint8_t {
        kNone        = 0,
        kEnvMask     = 1,  // read through red
        kNormalAlpha = 2,  // read through alpha
    };

    [[nodiscard]] constexpr MapSource MapSourceFor(bool a_envMaskUsable,
                                                   bool a_normalUsable) {
        if (a_envMaskUsable) {
            return MapSource::kEnvMask;
        }
        return a_normalUsable ? MapSource::kNormalAlpha : MapSource::kNone;
    }

    [[nodiscard]] constexpr Take ReflectionTakeFor(Mode a_effective) {
        switch (a_effective) {
            case Mode::kCloth:
                return Take::kUntouched;
            case Mode::kTwoTone:
                return Take::kSecond;
            default:
                return Take::kPrimary;
        }
    }

    [[nodiscard]] constexpr float CutFor(float a_mu0, float a_mu1, std::uint8_t a_byte) {
        const float t = static_cast<float>(a_byte) / 255.0f;
        return a_mu0 + t * (a_mu1 - a_mu0);
    }

    struct Window {
        float lo;
        float hi;
    };

    [[nodiscard]] constexpr Window WindowFor(float a_mu0, float a_mu1, std::uint8_t a_byte,
                                             float a_feather) {
        const float cut   = CutFor(a_mu0, a_mu1, a_byte);
        float       half  = (a_mu1 - a_mu0) * a_feather * 0.5f;
        const float floor = (cut - a_mu0) * 0.5f;
        if (half > floor) {
            half = floor;
        }
        if (half < 0.0f) {
            half = 0.0f;
        }
        return { cut - half, cut + half };
    }

    // How far the second stop travels from the first, by strength
    [[nodiscard]] constexpr float NarrowStop(float a_first, float a_second,
                                             std::uint8_t a_strength) {
        const float t = static_cast<float>(a_strength) / 255.0f;
        return a_first + (a_second - a_first) * t;
    }

    [[nodiscard]] constexpr std::uint8_t NarrowStopByte(std::uint8_t a_first,
                                                        std::uint8_t a_second,
                                                        std::uint8_t a_strength) {
        const int delta  = static_cast<int>(a_second) - static_cast<int>(a_first);
        const int scaled = delta * static_cast<int>(a_strength);
        const int moved  = scaled >= 0 ? (scaled + 127) / 255 : -((-scaled + 127) / 255);
        return static_cast<std::uint8_t>(static_cast<int>(a_first) + moved);
    }

    // ---- where a second colour can live on a shape -------------------------
    enum class Carrier : std::uint8_t {
        kNone     = 0,  // diffuse only: cloth, leather, a PBR piece with no fuzz or coat
        kCubemap  = 1,  // an environment-mapped shape, the sweep on metal
        kPbrPearl = 2,  // a True PBR material whose flags declare fuzz or a coloured coat
    };

    // The cubemap outranks the pearl
    [[nodiscard]] constexpr Carrier CarrierFor(bool a_shapeIsReflective,
                                               bool a_pbrPearlCarries) {
        if (a_shapeIsReflective) {
            return Carrier::kCubemap;
        }
        return a_pbrPearlCarries ? Carrier::kPbrPearl : Carrier::kNone;
    }

    // What a shape actually gets, once its carrier is known
    [[nodiscard]] constexpr Mode EffectiveMode(Mode a_declared, Carrier a_carrier) {
        if (a_declared != Mode::kIridescent) {
            return a_declared;
        }
        switch (a_carrier) {
            case Carrier::kCubemap:
                return Mode::kIridescent;
            case Carrier::kPbrPearl:
                return Mode::kNacre;
            default:
                return Mode::kFlat;
        }
    }

    // ---- which one target the ramp lands on --------------------------------
    [[nodiscard]] constexpr bool RampsDiffuse(Mode a_effective) {
        return a_effective == Mode::kNacre;
    }

    [[nodiscard]] constexpr bool RampsReflection(Mode a_effective) {
        return a_effective == Mode::kIridescent;
    }

    [[nodiscard]] constexpr bool PearlRidesMaterial(Carrier a_carrier, Mode a_effective) {
        return a_carrier == Carrier::kPbrPearl && RampsDiffuse(a_effective);
    }
}  // namespace OS::DyeRamp
