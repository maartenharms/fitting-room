#include "JsonCodec.h"

#include "DyeBlend.h"          // ChoiceFromByte, so an unreadable eye blend defers
#include "HeadPartSlotPlan.h"  // kFirstCustomType, refusing an engine-named type
#include "SlotMask.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace OS::JsonCodec {
    namespace {
        const char* HairJsonName(HairMode a_mode) {
            switch (a_mode) {
                case HairMode::kShow: return "show";
                case HairMode::kHide: return "hide";
                default:              return "auto";
            }
        }

        HairMode HairFromJsonName(const std::string& a_name) {
            if (a_name == "show") return HairMode::kShow;
            if (a_name == "hide") return HairMode::kHide;
            return HairMode::kAuto;  // includes "auto" and anything unrecognised
        }

        std::string HairTintJsonName(const HairTint& a_tint) {
            char buf[7]{};
            std::snprintf(buf, sizeof(buf), "%02X%02X%02X", a_tint.r, a_tint.g, a_tint.b);
            return buf;
        }

        HairTint HairTintFromJsonName(const std::string& a_hex) {
            const auto c = ColourFromHex(a_hex);
            return HairTint{ c.set, c.r, c.g, c.b };
        }

        // A schema version read that cannot throw: a hand-edited "version": "2" (string) is junk to reject, not a
        // Json::LogicError to crash on
        int ReadSchemaVersion(const Json::Value& a_root) {
            const auto& v = a_root["version"];
            return v.isIntegral() ? v.asInt() : 0;
        }
    }  // namespace

    std::string ColourToHex(const DyeChannel& a_colour) {
        char rgb[7]{};
        std::snprintf(rgb, sizeof(rgb), "%02X%02X%02X", a_colour.r, a_colour.g,
                      a_colour.b);
        return rgb;
    }

    DyeChannel ColourFromHex(const std::string& a_hex) {
        if (a_hex.size() != 6) {
            return DyeChannel{};
        }
        unsigned int v = 0;
        for (char c : a_hex) {
            unsigned int d = 0;
            if (c >= '0' && c <= '9') {
                d = static_cast<unsigned int>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                d = static_cast<unsigned int>(c - 'a') + 10u;
            } else if (c >= 'A' && c <= 'F') {
                d = static_cast<unsigned int>(c - 'A') + 10u;
            } else {
                return DyeChannel{};
            }
            v = (v << 4) | d;
        }
        return DyeChannel{ true, static_cast<std::uint8_t>((v >> 16) & 0xFF),
                           static_cast<std::uint8_t>((v >> 8) & 0xFF),
                           static_cast<std::uint8_t>(v & 0xFF) };
    }

    namespace {
        [[nodiscard]] bool ChannelIsPlain(const DyeChannel& a_ch) {
            return a_ch.strength == 255 && a_ch.mode == 0 && !a_ch.secondSet &&
                   a_ch.flake == 0 && a_ch.blend == 0 && a_ch.cut == 128 &&
                   !a_ch.palette.Any() && !a_ch.player.Any();
        }

        [[nodiscard]] std::string BytesToHex(std::uint8_t a_r, std::uint8_t a_g,
                                             std::uint8_t a_b) {
            char rgb[7]{};
            std::snprintf(rgb, sizeof(rgb), "%02X%02X%02X", a_r, a_g, a_b);
            return rgb;
        }

        [[nodiscard]] Json::Value ChannelToJson(const DyeChannel& a_ch) {
            if (ChannelIsPlain(a_ch)) {
                return Json::Value(ColourToHex(a_ch));
            }
            Json::Value c(Json::objectValue);
            c["hex"] = ColourToHex(a_ch);
            if (a_ch.strength != 255) c["strength"] = a_ch.strength;
            if (a_ch.mode != 0) c["mode"] = a_ch.mode;
            if (a_ch.secondSet) c["second"] = BytesToHex(a_ch.r2, a_ch.g2, a_ch.b2);
            if (a_ch.flake != 0) c["flake"] = a_ch.flake;
            if (a_ch.blend != 0) c["blend"] = a_ch.blend;
            if (a_ch.cut != 128) c["cut"] = a_ch.cut;
            if (a_ch.palette.sheenSet) {
                c["sheen"] = BytesToHex(a_ch.palette.sheenR, a_ch.palette.sheenG,
                                        a_ch.palette.sheenB);
            }
            if (a_ch.palette.glossSet) c["gloss"] = a_ch.palette.gloss;
            if (a_ch.player.sheenSet) {
                c["playerSheen"] = BytesToHex(a_ch.player.sheenR, a_ch.player.sheenG,
                                              a_ch.player.sheenB);
            }
            if (a_ch.player.glossSet) c["playerGloss"] = a_ch.player.gloss;
            return c;
        }

        [[nodiscard]] std::uint8_t ByteOr(const Json::Value& a_json,
                                          const char* a_key, std::uint8_t a_def) {
            const auto& v = a_json[a_key];
            return v.isIntegral()
                       ? static_cast<std::uint8_t>(v.asUInt() & 0xFF)
                       : a_def;
        }

        // The read half, string or object; junk decodes to "channel off",
        // JsonToOutfit's own tolerance.
        [[nodiscard]] DyeChannel ChannelFromJson(const Json::Value& a_json) {
            if (a_json.isString()) {
                return ColourFromHex(a_json.asString());
            }
            if (!a_json.isObject()) {
                return DyeChannel{};
            }
            auto ch = ColourFromHex(a_json.get("hex", "").asString());
            if (!ch.set) {
                return DyeChannel{};
            }
            ch.strength = ByteOr(a_json, "strength", 255);
            ch.mode     = ByteOr(a_json, "mode", 0);
            if (const auto second =
                    ColourFromHex(a_json.get("second", "").asString());
                second.set) {
                ch.secondSet = true;
                ch.r2        = second.r;
                ch.g2        = second.g;
                ch.b2        = second.b;
            }
            ch.flake = ByteOr(a_json, "flake", 0);
            ch.blend = ByteOr(a_json, "blend", 0);
            ch.cut   = ByteOr(a_json, "cut", 128);
            if (const auto sheen =
                    ColourFromHex(a_json.get("sheen", "").asString());
                sheen.set) {
                ch.palette.sheenSet = true;
                ch.palette.sheenR   = sheen.r;
                ch.palette.sheenG   = sheen.g;
                ch.palette.sheenB   = sheen.b;
            }
            if (a_json.isMember("gloss") && a_json["gloss"].isIntegral()) {
                ch.palette.glossSet = true;
                ch.palette.gloss    = ByteOr(a_json, "gloss", 128);
            }
            if (const auto sheen =
                    ColourFromHex(a_json.get("playerSheen", "").asString());
                sheen.set) {
                ch.player.sheenSet = true;
                ch.player.sheenR   = sheen.r;
                ch.player.sheenG   = sheen.g;
                ch.player.sheenB   = sheen.b;
            }
            if (a_json.isMember("playerGloss") &&
                a_json["playerGloss"].isIntegral()) {
                ch.player.glossSet = true;
                ch.player.gloss    = ByteOr(a_json, "playerGloss", 128);
            }
            return ch;
        }
    }  // namespace

    Json::Value OutfitToJson(const Outfit& a_outfit) {
        Json::Value o;
        o["name"]     = a_outfit.name;
        o["favorite"] = a_outfit.favorite;
        Json::Value slots(Json::arrayValue);
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            const auto& entry = a_outfit.EntryFor(bit);
            if (entry.kind == SlotEntry::Kind::kPassthrough) {
                continue;
            }
            Json::Value s;
            s["slot"] = bit + 30;
            if (entry.kind == SlotEntry::Kind::kHide) {
                s["kind"] = "hide";
                if (!entry.style.Empty()) {
                    s["mod"] = entry.style.modName;
                    char hex[16];
                    std::snprintf(hex, sizeof(hex), "0x%06X",
                                  entry.style.localFormID);
                    s["id"] = hex;
                }
            } else {
                s["kind"] = "style";
                s["mod"]  = entry.style.modName;
                char hex[16];
                std::snprintf(hex, sizeof(hex), "0x%06X", entry.style.localFormID);
                s["id"] = hex;
            }
            slots.append(std::move(s));
        }
        o["slots"] = std::move(slots);

        if (a_outfit.customBodyPresetId.empty() && !a_outfit.obodyPreset.empty()) {
            o["obodyPreset"] = a_outfit.obodyPreset;
        }
        if (!a_outfit.customBodyPresetId.empty()) {
            o["customBodyPresetId"] = a_outfit.customBodyPresetId;
        }
        if (a_outfit.orefit != ORefitMode::kDefault) {
            o["orefit"] = static_cast<unsigned int>(a_outfit.orefit);
        }
        if (a_outfit.pushUp != PushUpMode::kNone) {
            o["pushUp"] = static_cast<unsigned int>(a_outfit.pushUp);
        }

        if (a_outfit.hair != HairMode::kAuto) {
            o["hair"] = HairJsonName(a_outfit.hair);
        }

        if (a_outfit.hairTint.set) {
            o["hairColor"] = HairTintJsonName(a_outfit.hairTint);
        }

        if (a_outfit.eyeTint.set) {
            o["eyeColor"] = HairTintJsonName(a_outfit.eyeTint);
        }
        if (a_outfit.scleraTint.set) {
            o["scleraColor"] = HairTintJsonName(a_outfit.scleraTint);
        }
        if (a_outfit.eyeTint2.set) {
            o["eyeColor2"] = HairTintJsonName(a_outfit.eyeTint2);
        }
        if (a_outfit.eyeBlend != 0) {
            o["eyeBlend"] = static_cast<Json::UInt>(a_outfit.eyeBlend);
        }

        if (!a_outfit.hairStyle.Empty()) {
            Json::Value hs(Json::objectValue);
            hs["mod"] = a_outfit.hairStyle.modName;
            char hex[16];
            std::snprintf(hex, sizeof(hex), "0x%06X", a_outfit.hairStyle.localFormID);
            hs["id"]       = hex;
            o["hairStyle"] = std::move(hs);
        }

        const auto putHeadPart = [&o](const char* a_field, const StyleRefKey& a_key) {
            if (a_key.Empty()) {
                return;
            }
            Json::Value v(Json::objectValue);
            v["mod"] = a_key.modName;
            char hex[16];
            std::snprintf(hex, sizeof(hex), "0x%06X", a_key.localFormID);
            v["id"]    = hex;
            o[a_field] = std::move(v);
        };
        putHeadPart("eyes", a_outfit.eyes);
        putHeadPart("brows", a_outfit.brows);
        putHeadPart("facialHair", a_outfit.facialHair);

        if (!a_outfit.customHeadParts.empty()) {
            Json::Value heads(Json::arrayValue);
            for (const auto& part : a_outfit.customHeadParts) {
                Json::Value v(Json::objectValue);
                v["slot"]   = part.slot;
                v["mod"]    = part.key.modName;
                char slotHex[16];
                std::snprintf(slotHex, sizeof(slotHex), "0x%06X", part.key.localFormID);
                v["id"] = slotHex;
                heads.append(std::move(v));
            }
            o["customHeadParts"] = std::move(heads);
        }

        Json::Value dyes(Json::arrayValue);
        for (std::uint32_t bit = 0; bit < kBitCount; ++bit) {
            const auto& dye = a_outfit.DyeFor(bit);
            if (!dye.Any()) {
                continue;
            }
            Json::Value d(Json::objectValue);
            d["slot"] = bit + 30;
            std::size_t last = 0;
            for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                if (dye.channels[c].set) {
                    last = c + 1;
                }
            }
            Json::Value colours(Json::arrayValue);
            for (std::size_t c = 0; c < last; ++c) {
                const auto& ch = dye.channels[c];
                if (!ch.set) {
                    colours.append(Json::Value());
                    continue;
                }
                colours.append(ChannelToJson(ch));
            }
            d["colours"] = std::move(colours);
            dyes.append(std::move(d));
        }
        if (!dyes.empty()) {
            o["dyes"] = std::move(dyes);
        }

        Json::Value weapons(Json::arrayValue);
        const auto appendWeapon = [&](WeaponClass a_class, WeaponHand a_hand,
                                      const SlotEntry& a_entry) {
            Json::Value w;
            w["class"] = ClassJsonName(a_class);
            if (a_hand != WeaponHand::Both) {
                w["hand"] = HandJsonName(a_hand);
            }
            if (a_entry.kind == SlotEntry::Kind::kHide) {
                w["kind"] = "hide";
            } else if (a_entry.kind == SlotEntry::Kind::kPassthrough) {
                w["kind"] = "passthrough";
            } else {
                w["kind"] = "style";
                w["mod"]  = a_entry.style.modName;
                char hex[16];
                std::snprintf(hex, sizeof(hex), "0x%06X", a_entry.style.localFormID);
                w["id"] = hex;
            }
            weapons.append(std::move(w));
        };
        for (std::size_t c = 0; c < kWeaponClassCount; ++c) {
            const auto  wc    = static_cast<WeaponClass>(c);
            const auto& entry = a_outfit.WeaponEntryFor(wc);
            if (entry.kind != SlotEntry::Kind::kPassthrough) {
                appendWeapon(wc, WeaponHand::Both, entry);
            }
            for (const auto hand : { WeaponHand::Right, WeaponHand::Left }) {
                if (const auto& over = a_outfit.WeaponOverrideFor(wc, hand);
                    over) {
                    appendWeapon(wc, hand, *over);
                }
            }
        }
        if (!weapons.empty()) {
            o["weapons"] = std::move(weapons);
        }
        return o;
    }

    bool JsonToOutfit(const Json::Value& a_json, Outfit& a_out) {
        if (!a_json.isObject()) {
            return false;
        }
        a_out.name     = a_json.get("name", "Outfit").asString();
        a_out.favorite = a_json.get("favorite", false).asBool();
        const auto& preset = a_json["obodyPreset"];
        a_out.obodyPreset  = preset.isString() ? preset.asString() : std::string{};
        const auto& custom = a_json["customBodyPresetId"];
        a_out.customBodyPresetId = custom.isString() ? custom.asString() : std::string{};
        // Corrupt/hand-authored input cannot select two owners. A stable
        // custom ID wins because it is the more specific reference.
        if (!a_out.customBodyPresetId.empty()) {
            a_out.obodyPreset.clear();
        }
        const auto& refit = a_json["orefit"];
        a_out.orefit      = ORefitMode::kDefault;
        if (refit.isUInt()) {
            const auto value = refit.asUInt();
            if (value <= static_cast<unsigned int>(ORefitMode::kFollowOBody)) {
                a_out.orefit = static_cast<ORefitMode>(value);
            }
        }
        const auto& push = a_json["pushUp"];
        a_out.pushUp     = PushUpMode::kNone;
        if (push.isUInt()) {
            const auto value = push.asUInt();
            if (value <= static_cast<unsigned int>(PushUpMode::kFull)) {
                a_out.pushUp = static_cast<PushUpMode>(value);
            }
        }
        const auto& hair = a_json["hair"];
        a_out.hair       = hair.isString() ? HairFromJsonName(hair.asString()) : HairMode::kAuto;
        const auto& hairColor = a_json["hairColor"];
        a_out.hairTint        = hairColor.isString()
                                   ? HairTintFromJsonName(hairColor.asString())
                                   : HairTint{};
        const auto& eyeColor  = a_json["eyeColor"];
        a_out.eyeTint         = eyeColor.isString()
                                   ? HairTintFromJsonName(eyeColor.asString())
                                   : HairTint{};
        const auto& scleraColor = a_json["scleraColor"];
        a_out.scleraTint        = scleraColor.isString()
                                    ? HairTintFromJsonName(scleraColor.asString())
                                    : HairTint{};
        const auto& eyeColor2   = a_json["eyeColor2"];
        a_out.eyeTint2          = eyeColor2.isString()
                                     ? HairTintFromJsonName(eyeColor2.asString())
                                     : HairTint{};
        const auto& eyeBlend = a_json["eyeBlend"];
        a_out.eyeBlend       = eyeBlend.isIntegral()
                                   ? static_cast<std::uint8_t>(OS::DyeBlend::ChoiceFromByte(
                                         static_cast<std::uint8_t>(
                                             std::clamp(eyeBlend.asInt(), 0, 255))))
                                   : 0u;
        const auto& hairStyle = a_json["hairStyle"];
        a_out.hairStyle       = StyleRefKey{};
        if (hairStyle.isObject()) {
            StyleRefKey key;
            key.modName     = hairStyle.get("mod", "").asString();
            key.localFormID = static_cast<std::uint32_t>(std::strtoul(
                hairStyle.get("id", "0").asString().c_str(), nullptr, 16));
            if (!key.modName.empty() && key.localFormID != 0) {
                a_out.hairStyle = std::move(key);
            }
        }
        const auto takeHeadPart = [&a_json](const char* a_field) {
            StyleRefKey  out{};
            const auto&  v = a_json[a_field];
            if (!v.isObject()) {
                return out;
            }
            StyleRefKey key;
            key.modName     = v.get("mod", "").asString();
            key.localFormID = static_cast<std::uint32_t>(
                std::strtoul(v.get("id", "0").asString().c_str(), nullptr, 16));
            if (!key.modName.empty() && key.localFormID != 0) {
                out = std::move(key);
            }
            return out;
        };
        a_out.eyes       = takeHeadPart("eyes");
        a_out.brows      = takeHeadPart("brows");
        a_out.facialHair = takeHeadPart("facialHair");
        a_out.customHeadParts.clear();
        if (const auto& slots = a_json["customHeadParts"]; slots.isArray()) {
            for (const auto& entry : slots) {
                if (!entry.isObject() || !entry.isMember("slot")) {
                    continue;
                }
                const auto slot = entry["slot"].asUInt();
                if (slot < HeadPartSlotPlan::kFirstCustomType) {
                    continue;  // a type the engine names is not one of these
                }
                StyleRefKey key;
                key.modName = entry.get("mod", "").asString();
                const auto idText = entry.get("id", "").asString();
                if (key.modName.empty() || idText.empty()) {
                    continue;
                }
                key.localFormID = static_cast<std::uint32_t>(
                    std::strtoul(idText.c_str(), nullptr, 0));
                if (key.localFormID == 0) {
                    continue;
                }
                a_out.SetCustomHeadPart(slot, std::move(key));
            }
        }
        for (const auto& s : a_json["slots"]) {
            if (!s.isObject()) {
                continue;
            }
            const auto slot = s.get("slot", 0).asUInt();
            if (slot < 30 || slot > 61) {
                continue;
            }
            const auto bit  = BitForEditorSlot(slot);
            const auto kind = s.get("kind", "").asString();
            if (kind == "hide") {
                StyleRefKey covered;
                covered.modName = s.get("mod", "").asString();
                covered.localFormID = static_cast<std::uint32_t>(
                    std::strtoul(s.get("id", "0").asString().c_str(), nullptr, 16));
                a_out.SetHiddenWithRestore(bit, std::move(covered));
            } else if (kind == "style") {
                StyleRefKey key;
                key.modName     = s.get("mod", "").asString();
                key.localFormID = static_cast<std::uint32_t>(
                    std::strtoul(s.get("id", "0").asString().c_str(), nullptr, 16));
                if (!key.Empty()) {
                    a_out.SetStyle(bit, std::move(key));
                }
            }
        }
        for (std::uint32_t bit = 0; bit < Outfit::kBitCount; ++bit) {
            for (std::size_t c = 0; c < kDyeChannelCount; ++c) {
                a_out.SetDye(bit, static_cast<DyeChannelId>(c), DyeChannel{});
            }
        }
        for (const auto& d : a_json["dyes"]) {
            if (!d.isObject()) {
                continue;
            }
            const auto dyeSlot = d.get("slot", 0).asUInt();
            if (dyeSlot < 30 || dyeSlot > 61) {
                continue;
            }
            const auto dyeBit = BitForEditorSlot(dyeSlot);
            const auto& colours = d["colours"];
            if (colours.isArray()) {
                const auto n = std::min<std::size_t>(colours.size(), kDyeChannelCount);
                for (std::size_t c = 0; c < n; ++c) {
                    const auto col = ChannelFromJson(
                        colours[static_cast<Json::ArrayIndex>(c)]);
                    if (col.set) {
                        a_out.SetDye(dyeBit, static_cast<DyeChannelId>(c), col);
                    }
                }
                continue;
            }
            static constexpr const char* kLegacyChannelNames[3] = {
                "primary", "secondary", "accent"
            };
            for (std::size_t c = 0; c < 3; ++c) {
                const auto& ch = d[kLegacyChannelNames[c]];
                if (!ch.isString()) {
                    continue;
                }
                const auto col = ColourFromHex(ch.asString());
                if (col.set) {
                    a_out.SetDye(dyeBit, static_cast<DyeChannelId>(c), col);
                }
            }
        }
        for (const auto& w : a_json["weapons"]) {
            if (!w.isObject()) {
                continue;
            }
            const auto classOpt = ClassFromJsonName(w.get("class", "").asString());
            if (!classOpt) {
                continue;
            }
            const auto handOpt =
                HandFromJsonName(w.get("hand", "").asString());
            if (!handOpt) {
                continue;
            }
            const auto wc   = *classOpt;
            const auto hand = *handOpt;
            if (hand != WeaponHand::Both && !SupportsHandOverrides(wc)) {
                continue;
            }
            const auto kind = w.get("kind", "").asString();
            if (kind == "hide") {
                a_out.SetWeaponHide(wc, hand);
            } else if (kind == "passthrough" && hand != WeaponHand::Both) {
                a_out.SetWeaponPassthrough(wc, hand);
            } else if (kind == "style") {
                StyleRefKey key;
                key.modName     = w.get("mod", "").asString();
                key.localFormID = static_cast<std::uint32_t>(
                    std::strtoul(w.get("id", "0").asString().c_str(), nullptr, 16));
                if (!key.Empty()) {
                    a_out.SetWeaponStyle(wc, std::move(key), hand);
                }
            }
        }
        return true;
    }

    bool ParsePreset(const Json::Value& a_root, Preset& a_out, std::string& a_error) {
        if (!a_root.isObject()) {
            a_error = "root is not a JSON object";
            return false;
        }
        const int version = ReadSchemaVersion(a_root);
        if (version != kPresetVersion) {
            a_error = "version " + std::to_string(version) + " (this build reads " +
                      std::to_string(kPresetVersion) + " - a newer Fitting Room may)";
            return false;
        }
        a_out.name = a_root.get("name", "").asString();
        if (a_out.name.empty()) {
            a_error = "\"name\" is required";
            return false;
        }
        a_out.author      = a_root.get("author", "").asString();
        a_out.description = a_root.get("description", "").asString();

        a_out.requires_.clear();
        if (a_root.isMember("requires")) {
            const auto& req = a_root["requires"];
            if (!req.isArray()) {
                a_error = "\"requires\" must be an array of plugin filenames";
                return false;
            }
            for (const auto& r : req) {
                if (!r.isString() || r.asString().empty()) {
                    a_error = "\"requires\" entries must be non-empty strings";
                    return false;
                }
                a_out.requires_.push_back(r.asString());
            }
        }

        a_out.outfit = Outfit{};
        JsonToOutfit(a_root, a_out.outfit);  // same object: name + slots + weapons
        if (ChangedSlotCount(Outfit{}, a_out.outfit) == 0) {
            a_error = "no usable \"slots\" or \"weapons\" entries (a preset must "
                      "style or hide at least one armor slot 30-61 or weapon class)";
            return false;
        }
        return true;
    }

    Json::Value PresetToJson(const Outfit& a_outfit, const std::string& a_author,
                             const std::string& a_description,
                             const std::vector<std::string>& a_requires) {
        Json::Value root = OutfitToJson(a_outfit);
        root.removeMember("favorite");
        root["version"]     = kPresetVersion;
        root["author"]      = a_author;
        root["description"] = a_description;
        Json::Value req(Json::arrayValue);
        for (const auto& r : a_requires) {
            req.append(r);
        }
        root["requires"] = std::move(req);
        return root;
    }

    Json::Value UnsupportedHairToJson(const std::vector<StyleRefKey>& a_keys) {
        Json::Value root(Json::objectValue);
        root["version"] = 3;
        Json::Value entries(Json::arrayValue);
        for (const auto& k : a_keys) {
            Json::Value e(Json::objectValue);
            e["mod"] = k.modName;
            char hex[16];
            std::snprintf(hex, sizeof(hex), "0x%06X", k.localFormID);
            e["id"] = hex;
            entries.append(std::move(e));
        }
        root["entries"] = std::move(entries);
        return root;
    }

    bool JsonToUnsupportedHair(const Json::Value& a_json,
                               std::vector<StyleRefKey>& a_out) {
        if (!a_json.isObject()) {
            return false;
        }
        if (ReadSchemaVersion(a_json) != 3) {
            return false;
        }
        const auto& entries = a_json["entries"];
        if (!entries.isArray()) {
            return true;  // an empty file is an empty list, not an error
        }
        for (const auto& e : entries) {
            if (!e.isObject()) {
                continue;
            }
            StyleRefKey k;
            k.modName     = e.get("mod", "").asString();
            k.localFormID = static_cast<std::uint32_t>(
                std::strtoul(e.get("id", "0").asString().c_str(), nullptr, 16));
            if (k.modName.empty() || k.localFormID == 0) {
                continue;
            }
            a_out.push_back(std::move(k));
        }
        return true;
    }
}  // namespace OS::JsonCodec
