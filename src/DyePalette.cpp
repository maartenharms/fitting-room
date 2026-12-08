#include "DyePalette.h"

#include "BuildChannel.h"
#include "DyeBlend.h"   // the blend key's spelling, shared with the My Dyes writer

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace OS::DyePalette {
    namespace {
        const auto kDyesDir = BuildChannel::DataPath("Dyes");

        constexpr std::uintmax_t kMaxDyeFileBytes = 256 * 1024;

        std::mutex       g_lock;
        std::vector<Dye> g_dyes;

        std::string Lower(std::string a_s) {
            std::ranges::transform(a_s, a_s.begin(), [](unsigned char a_c) {
                return static_cast<char>(std::tolower(a_c));
            });
            return a_s;
        }

        [[nodiscard]] bool RarityDropped(const Json::Value& a_json) {
            if (!a_json.isObject() || !a_json.isMember("rarity")) {
                return false;
            }
            const auto& rarity = a_json["rarity"];
            return !rarity.isString() || rarity.asString().empty();
        }
    }  // namespace

    bool DyeFromJson(const Json::Value& a_json, std::uint32_t a_defaultCost,
                     Dye& a_out) {
        if (!a_json.isObject()) {
            return false;
        }
        const auto& id   = a_json["id"];
        const auto& name = a_json["name"];
        const auto& hex  = a_json["hex"];
        if (!id.isString() || id.asString().empty()) {
            return false;
        }
        if (!name.isString() || name.asString().empty()) {
            return false;
        }
        if (!hex.isString()) {
            return false;
        }
        const auto colour = JsonCodec::ColourFromHex(hex.asString());
        if (!colour.set) {
            return false;
        }
        DyeChannel second{};
        if (a_json.isMember("hex2")) {
            if (!a_json["hex2"].isString()) {
                return false;
            }
            second = JsonCodec::ColourFromHex(a_json["hex2"].asString());
            if (!second.set) {
                return false;
            }
        }
        DyeChannel sheen{};
        if (a_json.isMember("sheen")) {
            if (!a_json["sheen"].isString()) {
                return false;
            }
            sheen = JsonCodec::ColourFromHex(a_json["sheen"].asString());
            if (!sheen.set) {
                return false;
            }
        }
        std::uint8_t mode = 0;
        if (a_json["mode"].isString()) {
            const auto m = a_json["mode"].asString();
            // The bytes are DyeRamp::Mode's; MyDyes::DyeToJson spells them back
            // and the MyDyes round-trip test is what keeps the two lists one.
            mode = m == "nacre"        ? 1u
                   : m == "iridescent" ? 2u
                   : m == "metal"      ? 3u
                   : m == "cloth"      ? 4u
                   : m == "twotone"    ? 5u
                                       : 0u;
        }
        std::uint8_t blend = 0;
        if (a_json["blend"].isString()) {
            blend = static_cast<std::uint8_t>(
                OS::DyeBlend::ChoiceFromName(a_json["blend"].asString()));
        }
        a_out.id     = id.asString();
        a_out.name   = name.asString();
        a_out.colour = colour;
        a_out.colour.mode      = mode;
        a_out.colour.blend     = blend;
        a_out.colour.secondSet = second.set;
        a_out.colour.r2        = second.r;
        a_out.colour.g2        = second.g;
        a_out.colour.b2        = second.b;
        if (a_json["flake"].isIntegral()) {
            a_out.colour.flake =
                static_cast<std::uint8_t>(std::clamp(a_json["flake"].asInt(), 0, 255));
        }
        if (a_json["cut"].isIntegral()) {
            a_out.colour.cut =
                static_cast<std::uint8_t>(std::clamp(a_json["cut"].asInt(), 0, 255));
        }
        if (a_json["gloss"].isIntegral()) {
            a_out.colour.palette.glossSet = true;
            // Clamped rather than cast, so a pack author typing 400 gets the
            // ceiling instead of 144.
            a_out.colour.palette.gloss =
                static_cast<std::uint8_t>(std::clamp(a_json["gloss"].asInt(), 0, 255));
        }
        if (sheen.set) {
            a_out.colour.palette.sheenSet = true;
            a_out.colour.palette.sheenR   = sheen.r;
            a_out.colour.palette.sheenG   = sheen.g;
            a_out.colour.palette.sheenB   = sheen.b;
        }
        a_out.cost   = a_json["cost"].isUInt()
                           ? static_cast<std::uint32_t>(a_json["cost"].asUInt())
                           : a_defaultCost;
        a_out.rarity = a_json["rarity"].isString()
                           ? a_json["rarity"].asString()
                           : std::string{};
        return true;
    }

    EntryTally DyesFromJson(const Json::Value& a_root, std::uint32_t a_defaultCost,
                            std::vector<Dye>& a_out) {
        EntryTally tally;
        if (!a_root.isObject()) {
            return tally;
        }
        const auto& dyes = a_root["dyes"];
        if (!dyes.isArray()) {
            return tally;
        }
        for (const auto& entry : dyes) {
            Dye d;
            if (DyeFromJson(entry, a_defaultCost, d)) {
                if (RarityDropped(entry)) {
                    ++tally.raritiesDropped;
                }
                a_out.push_back(std::move(d));
            } else {
                ++tally.rejected;
            }
        }
        return tally;
    }

    bool MergeDye(std::vector<Dye>& a_into, const Dye& a_dye) {
        const auto clash = std::any_of(
            a_into.begin(), a_into.end(),
            [&](const Dye& d) { return d.id == a_dye.id; });
        if (clash) {
            return false;
        }
        a_into.push_back(a_dye);
        return true;
    }

    LoadReport Load(std::uint32_t a_defaultCost) {
        std::vector<std::filesystem::path> files;
        std::error_code                    ec;
        if (std::filesystem::exists(kDyesDir, ec)) {
            std::filesystem::directory_iterator       it(kDyesDir, ec);
            const std::filesystem::directory_iterator end;
            while (!ec && it != end) {
                std::error_code entryEc;
                const auto&     entry = *it;
                if (entry.is_regular_file(entryEc) &&
                    Lower(entry.path().extension().string()) == ".json") {
                    files.push_back(entry.path());
                }
                it.increment(ec);
            }
        }
        std::sort(files.begin(), files.end());

        LoadReport       report;
        std::vector<Dye> loaded;
        for (const auto& path : files) {
            ++report.filesScanned;
            const auto file = path.filename().string();
            try {
                std::error_code sizeEc;
                if (const auto size = std::filesystem::file_size(path, sizeEc);
                    !sizeEc && size > kMaxDyeFileBytes) {
                    report.fileSkips.push_back(
                        "'" + file + "': " + std::to_string(size) + " bytes (cap " +
                        std::to_string(kMaxDyeFileBytes) + ")");
                    continue;
                }

                std::ifstream in(path);
                if (!in) {
                    report.fileSkips.push_back("'" + file + "': could not open");
                    continue;
                }

                Json::Value             root;
                Json::CharReaderBuilder rb;
                std::string             errs;
                if (!Json::parseFromStream(rb, in, &root, &errs)) {
                    report.fileSkips.push_back(
                        "'" + file + "': not valid JSON (" +
                        (errs.empty() ? "unknown error" : errs) + ")");
                    continue;  // an unparseable file is skipped whole, never half applied
                }

                std::vector<Dye> fromFile;
                const auto       tally = DyesFromJson(root, a_defaultCost, fromFile);
                report.entriesRejected += tally.rejected;
                report.raritiesDropped += tally.raritiesDropped;
                const bool isCustom = Lower(file) == "custom.json";
                for (auto& d : fromFile) {
                    d.custom = isCustom;
                    if (MergeDye(loaded, d)) {
                        ++report.dyesAccepted;
                    } else {
                        ++report.idCollisions;
                    }
                }
            } catch (const std::exception& e) {
                report.fileSkips.push_back("'" + file + "': " + e.what());
            }
        }

        std::scoped_lock l(g_lock);
        g_dyes = std::move(loaded);
        return report;
    }

    std::vector<Dye> Snapshot() {
        std::scoped_lock l(g_lock);
        return g_dyes;
    }

    std::size_t Count() {
        std::scoped_lock l(g_lock);
        return g_dyes.size();
    }

    std::optional<Dye> FindIn(const std::vector<Dye>& a_dyes, std::string_view a_id) {
        const auto it = std::find_if(
            a_dyes.begin(), a_dyes.end(),
            [&](const Dye& d) { return d.id == a_id; });
        return it == a_dyes.end() ? std::nullopt : std::optional<Dye>{ *it };
    }

    std::optional<Dye> Find(std::string_view a_id) {
        std::scoped_lock l(g_lock);
        return FindIn(g_dyes, a_id);
    }

    AppliedMatch FindAppliedIn(const std::vector<Dye>& a_dyes, const DyeChannel& a_channel) {
        AppliedMatch out{};
        if (!a_channel.set) {
            return out;
        }
        for (const auto& d : a_dyes) {
            if (!ChannelCarriesPaletteDye(a_channel, d.colour)) {
                continue;
            }
            ++out.matches;
            if (out.matches == 1) {
                out.dye = d;
            } else {
                out.dye.reset();
            }
        }
        return out;
    }

    HueKey HueKeyOf(const DyeChannel& a_colour) {
        HueKey key{};
        const int r = a_colour.r;
        const int g = a_colour.g;
        const int b = a_colour.b;

        const int max = std::max({ r, g, b });
        const int min = std::min({ r, g, b });
        key.value     = static_cast<std::uint8_t>(max);

        const int chroma = max - min;
        if (chroma == 0) {
            key.neutral    = true;
            key.hue        = 0;
            key.saturation = 0;
            return key;
        }

        key.saturation = static_cast<std::uint8_t>((chroma * 255) / max);

        int sixth = 0;
        if (max == r) {
            sixth = ((g - b) * 43) / chroma;
            if (sixth < 0) {
                sixth += 256;  // the wedge below red wraps to the top of the wheel
            }
        } else if (max == g) {
            sixth = 85 + ((b - r) * 43) / chroma;
        } else {
            sixth = 171 + ((r - g) * 43) / chroma;
        }
        key.hue = static_cast<std::uint8_t>(sixth & 0xFF);
        return key;
    }

    bool HueKeyLess(const HueKey& a_l, const HueKey& a_r) {
        if (a_l.neutral != a_r.neutral) {
            return !a_l.neutral;  // colours first, the grey run behind them
        }
        if (!a_l.neutral) {
            if (a_l.hue != a_r.hue) {
                return a_l.hue < a_r.hue;
            }
            if (a_l.saturation != a_r.saturation) {
                return a_l.saturation > a_r.saturation;  // strong before washed out
            }
        }
        return a_l.value > a_r.value;  // light before dark, and the greys' only rule
    }
}  // namespace OS::DyePalette
