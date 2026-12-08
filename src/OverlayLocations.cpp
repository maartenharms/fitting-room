#include "OverlayLocations.h"
#include "BuildChannel.h"

#include <json/json.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>
#include <memory>

namespace OS::OverlayLocations {
    namespace {
        using Table = std::unordered_map<std::string, Mask>;

        std::atomic<std::shared_ptr<const Table>> g_table{ std::make_shared<const Table>() };
        std::atomic<bool>                         g_loaded{ false };

        [[nodiscard]] std::shared_ptr<const Table> Snapshot() {
            return g_table.load(std::memory_order_acquire);
        }

        [[nodiscard]] std::string Lower(std::string_view a_in) {
            std::string out{ a_in };
            std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return out;
        }

        struct Token {
            std::string_view      word;
            OverlayPlan::Location location;
        };

        constexpr Token kTokens[]{
            { "head", OverlayPlan::Location::kFace },
            { "face", OverlayPlan::Location::kFace },
            { "lip", OverlayPlan::Location::kFace },
            { "brow", OverlayPlan::Location::kFace },
            { "eye", OverlayPlan::Location::kFace },
            { "makeup", OverlayPlan::Location::kFace },
            { "freckle", OverlayPlan::Location::kFace },
            { "warpaint", OverlayPlan::Location::kFace },
            { "blush", OverlayPlan::Location::kFace },
            { "cheek", OverlayPlan::Location::kFace },
            { "mouth", OverlayPlan::Location::kFace },
            { "nose", OverlayPlan::Location::kFace },

            { "body", OverlayPlan::Location::kBody },
            { "torso", OverlayPlan::Location::kBody },
            { "belly", OverlayPlan::Location::kBody },
            { "chest", OverlayPlan::Location::kBody },
            { "back", OverlayPlan::Location::kBody },
            { "breast", OverlayPlan::Location::kBody },
            { "leg", OverlayPlan::Location::kBody },
            { "arm", OverlayPlan::Location::kBody },
            { "spine", OverlayPlan::Location::kBody },
            { "nipple", OverlayPlan::Location::kBody },
            { "pubic", OverlayPlan::Location::kBody },
            { "stomach", OverlayPlan::Location::kBody },

            { "hand", OverlayPlan::Location::kHands },
            { "finger", OverlayPlan::Location::kHands },
            { "nail", OverlayPlan::Location::kHands },
            { "palm", OverlayPlan::Location::kHands },
            { "wrist", OverlayPlan::Location::kHands },

            { "feet", OverlayPlan::Location::kFeet },
            { "foot", OverlayPlan::Location::kFeet },
            { "toe", OverlayPlan::Location::kFeet },
            { "sock", OverlayPlan::Location::kFeet },
            { "stocking", OverlayPlan::Location::kFeet },
            { "pantyhose", OverlayPlan::Location::kFeet },
            { "ankle", OverlayPlan::Location::kFeet },
        };

        [[nodiscard]] Mask TokensIn(std::string_view a_lowered) {
            Mask mask = kNone;
            for (const auto& token : kTokens) {
                if (a_lowered.find(token.word) != std::string_view::npos) {
                    mask |= Bit(token.location);
                }
            }
            return mask;
        }
    }  // namespace

    std::string Key(std::string_view a_overridePath) {
        std::string out = Lower(a_overridePath);
        for (auto& ch : out) {
            if (ch == '/') {
                ch = '\\';
            }
        }
        while (!out.empty() && out.front() == '\\') {
            out.erase(out.begin());
        }
        constexpr std::string_view kPrefix = "textures\\";
        if (out.size() > kPrefix.size() && out.compare(0, kPrefix.size(), kPrefix) == 0) {
            out.erase(0, kPrefix.size());
        }
        return out;
    }

    Mask FromLists(std::string_view a_lists) {
        Mask        mask = kNone;
        std::size_t at   = 0;
        while (at <= a_lists.size()) {
            const auto comma = a_lists.find(',', at);
            const auto end   = comma == std::string_view::npos ? a_lists.size() : comma;
            auto       word  = a_lists.substr(at, end - at);
            while (!word.empty() && word.front() == ' ') {
                word.remove_prefix(1);
            }
            while (!word.empty() && word.back() == ' ') {
                word.remove_suffix(1);
            }
            if (word == "body") {
                mask |= Bit(OverlayPlan::Location::kBody);
            } else if (word == "hands") {
                mask |= Bit(OverlayPlan::Location::kHands);
            } else if (word == "feet") {
                mask |= Bit(OverlayPlan::Location::kFeet);
            } else if (word == "face") {
                mask |= Bit(OverlayPlan::Location::kFace);
            } else if (word == "warp" || word == "warpaint") {
                mask |= kWarpaint;
            }
            if (comma == std::string_view::npos) {
                break;
            }
            at = comma + 1;
        }
        return mask;
    }

    std::string MaskToLists(Mask a_mask) {
        std::string out;
        const auto  add = [&out](std::string_view a_word) {
            if (!out.empty()) {
                out += ',';
            }
            out += a_word;
        };
        if (Allows(a_mask, OverlayPlan::Location::kBody)) {
            add("body");
        }
        if (Allows(a_mask, OverlayPlan::Location::kHands)) {
            add("hands");
        }
        if (Allows(a_mask, OverlayPlan::Location::kFeet)) {
            add("feet");
        }
        if (Allows(a_mask, OverlayPlan::Location::kFace)) {
            add("face");
        }
        if (IsWarpaint(a_mask)) {
            add("warp");
        }
        return out;
    }

    std::vector<std::string> PathsInEntry(std::string_view a_entry) {
        std::vector<std::string> out;
        const auto               sep = a_entry.find(";;");
        if (sep == std::string_view::npos) {
            return out;
        }
        auto rest = a_entry.substr(sep + 2);
        while (!rest.empty()) {
            const auto bar   = rest.find('|');
            const auto piece = rest.substr(0, bar == std::string_view::npos ? rest.size() : bar);
            if (!piece.empty()) {
                out.emplace_back(piece);
            }
            if (bar == std::string_view::npos) {
                break;
            }
            rest = rest.substr(bar + 1);
        }
        return out;
    }

    Mask FromPathTokens(std::string_view a_overridePath) {
        const auto key = Key(a_overridePath);
        const auto cut  = key.find_last_of('\\');
        const auto name = cut == std::string::npos ? std::string_view{ key }
                                                   : std::string_view{ key }.substr(cut + 1);
        if (const auto mask = TokensIn(name); mask != kNone) {
            return mask;
        }
        if (cut == std::string::npos) {
            return kNone;
        }
        return TokensIn(std::string_view{ key }.substr(0, cut));
    }

    std::string MaskTwinOf(std::string_view a_overridePath) {
        auto key = Key(a_overridePath);
        constexpr std::string_view kExt = ".dds";
        if (key.size() <= kExt.size() ||
            key.compare(key.size() - kExt.size(), kExt.size(), kExt) != 0) {
            return {};
        }
        const auto stem = std::string_view{ key }.substr(0, key.size() - kExt.size());
        for (const std::string_view suffix : { " m", "_m", " mask", "_mask" }) {
            if (stem.size() <= suffix.size() ||
                stem.compare(stem.size() - suffix.size(), suffix.size(), suffix) != 0) {
                continue;
            }
            std::string twin{ stem.substr(0, stem.size() - suffix.size()) };
            if (twin.empty() || twin.back() == '\\') {
                return {};  // the whole name was the suffix
            }
            twin += kExt;
            return twin;
        }
        return {};
    }

    bool Known(std::string_view a_overridePath) {
        const auto table = Snapshot();
        return table->find(Key(a_overridePath)) != table->end();
    }

    bool MaskTwinIsRedundant(std::string_view a_overridePath, std::string_view a_twinPath) {
        if (a_twinPath.empty()) {
            return false;
        }
        const auto table = Snapshot();
        const auto self  = table->find(Key(a_overridePath));
        const auto twin  = table->find(Key(a_twinPath));
        if (self == table->end() || twin == table->end()) {
            return false;
        }
        return !HasLocation(self->second) && HasLocation(twin->second);
    }

    Mask Resolve(Mask a_registered, std::string_view a_overridePath) {
        if (HasLocation(a_registered)) {
            return LocationBits(a_registered);
        }
        if (const auto mask = FromPathTokens(a_overridePath); mask != kNone) {
            return mask;
        }
        return kAll;
    }

    namespace {
        [[nodiscard]] std::string ScriptOf(std::string_view a_source) {
            const auto cut = a_source.find_last_of("\\/!");
            const auto tail = cut == std::string_view::npos ? a_source : a_source.substr(cut + 1);
            return Lower(tail);
        }

        struct Fixup {
            std::string script;     // lower cased file name
            Mask        locations;  // location bits only
        };

        [[nodiscard]] std::vector<Fixup> ReadFixups(const std::filesystem::path& a_file,
                                                    std::string&                 a_note) {
            std::vector<Fixup> out;
            std::ifstream      in{ a_file };
            if (!in) {
                a_note = "no fixups file at " + a_file.string() + ".";
                return out;
            }
            Json::Value             root;
            Json::String            errors;
            Json::CharReaderBuilder builder;
            if (!Json::parseFromStream(builder, in, &root, &errors)) {
                a_note = a_file.string() + " did not parse (" + errors + "), nothing corrected.";
                return out;
            }
            const auto& list = root["fixups"];
            if (!list.isArray()) {
                a_note = a_file.string() + " has no fixups array, nothing corrected.";
                return out;
            }
            for (const auto& item : list) {
                if (!item.isObject() || !item["script"].isString() ||
                    !item["warpaint_is"].isString()) {
                    continue;
                }
                const auto locations = LocationBits(FromLists(item["warpaint_is"].asString()));
                if (locations == kNone) {
                    continue;
                }
                out.push_back(Fixup{ Lower(item["script"].asString()), locations });
            }
            return out;
        }

        [[nodiscard]] bool ReadPaints(const std::filesystem::path& a_file,
                                      Json::Value&                 a_root,
                                      std::string&                 a_note) {
            std::ifstream in{ a_file };
            if (!in) {
                a_note = "missing";
                return false;
            }
            Json::String            errors;
            Json::CharReaderBuilder builder;
            if (!Json::parseFromStream(builder, in, &a_root, &errors)) {
                a_note = "did not parse (" + errors + ")";
                return false;
            }
            if (!a_root["paints"].isObject()) {
                a_note = "has no paints object";
                return false;
            }
            return true;
        }

        LoadReport LoadImpl(const std::filesystem::path& a_file,
                            const std::filesystem::path* a_scraped,
                            const std::filesystem::path* a_fixups) {
            Table table;
            g_loaded.store(false, std::memory_order_release);

            LoadReport report;

            std::ifstream in{ a_file };
            if (!in) {
                g_table.store(std::make_shared<const Table>(), std::memory_order_release);
                report.diagnostic = "no table at " + a_file.string() +
                                    ", so the picker falls back to names and then to showing "
                                    "everything.";
                return report;
            }

            Json::Value             root;
            Json::String            errors;
            Json::CharReaderBuilder builder;
            if (!Json::parseFromStream(builder, in, &root, &errors)) {
                g_table.store(std::make_shared<const Table>(), std::memory_order_release);
                report.diagnostic =
                    a_file.string() + " did not parse (" + errors + "), so the picker falls "
                    "back to names.";
                return report;
            }

            const auto& paints = root["paints"];
            if (!paints.isObject()) {
                g_table.store(std::make_shared<const Table>(), std::memory_order_release);
                report.diagnostic = a_file.string() + " has no paints object.";
                return report;
            }
            for (const auto& name : paints.getMemberNames()) {
                if (!paints[name].isString()) {
                    continue;
                }
                const auto mask = FromLists(paints[name].asString());
                table.insert_or_assign(Key(name), mask);
            }

            std::string scrapeNote;
            if (a_scraped) {
                Json::Value scrapedRoot;
                std::string why;
                if (!ReadPaints(*a_scraped, scrapedRoot, why)) {
                    scrapeNote = why == "missing"
                                     ? std::string{ "No scrape yet; open RaceMenu once to "
                                                    "read this rig's own lists." }
                                     : a_scraped->filename().string() + " " + why +
                                           ", so only the shipped table was used.";
                } else {
                    const auto& scraped = scrapedRoot["paints"];
                    for (const auto& name : scraped.getMemberNames()) {
                        if (!scraped[name].isString()) {
                            ++report.scrapedSkipped;
                            continue;
                        }
                        const auto mask = FromLists(scraped[name].asString());
                        const auto key  = Key(name);
                        ++report.scraped;
                        const auto at = table.find(key);
                        if (at == table.end()) {
                            ++report.scrapedAdded;
                        } else if (at->second != mask) {
                            ++report.scrapedOverrode;
                        }
                        table.insert_or_assign(key, mask);
                    }
                    scrapeNote = std::to_string(report.scraped) + " row(s) scraped from this "
                                 "rig's RaceMenu: " +
                                 std::to_string(report.scrapedAdded) + " the table had never "
                                 "heard of, " +
                                 std::to_string(report.scrapedOverrode) + " it disagreed with.";
                    if (report.scrapedSkipped != 0) {
                        scrapeNote += " " + std::to_string(report.scrapedSkipped) +
                                      " row(s) were not text and were skipped.";
                    }
                }
            }

            // ---- the corrections, keyed by script -------------------------
            std::string fixupNote;
            if (a_fixups) {
                const auto  fixups   = ReadFixups(*a_fixups, fixupNote);
                const auto& bySource = root["by_source"];
                if (!fixups.empty() && !bySource.isObject()) {
                    // A table from before by_source existed: the fixups have
                    // nothing to key on and the line says so.
                    fixupNote = a_file.string() +
                                " has no by_source object, so the fixups cannot be applied; "
                                "re-run tools/scan-paint-registrations.ps1.";
                } else if (!fixups.empty()) {
                    for (const auto& fixup : fixups) {
                        bool matched = false;
                        for (const auto& source : bySource.getMemberNames()) {
                            if (ScriptOf(source) != fixup.script) {
                                continue;
                            }
                            matched = true;
                            for (const auto& key : bySource[source]) {
                                if (!key.isString()) {
                                    continue;
                                }
                                const auto at = table.find(Key(key.asString()));
                                if (at == table.end() || HasLocation(at->second)) {
                                    continue;
                                }
                                at->second = static_cast<Mask>(at->second | fixup.locations);
                                ++report.corrected;
                            }
                        }
                        if (matched) {
                            ++report.fixups;
                        }
                    }
                    fixupNote = std::to_string(report.corrected) + " corrected by " +
                                std::to_string(report.fixups) + " fixup(s) from " +
                                a_fixups->filename().string() + ".";
                }
            }

            for (const auto& [key, mask] : table) {
                if (HasLocation(mask)) {
                    ++report.placed;
                }
            }
            report.entries = table.size();
            g_table.store(std::make_shared<const Table>(std::move(table)),
                          std::memory_order_release);
            g_loaded.store(true, std::memory_order_release);
            report.loaded  = true;
            report.diagnostic = std::to_string(report.entries) + " textures in the table, " +
                                std::to_string(report.placed) +
                                " of them placed on at least one location.";
            if (!scrapeNote.empty()) {
                report.diagnostic += " " + scrapeNote;
            }
            if (!fixupNote.empty()) {
                report.diagnostic += " " + fixupNote;
            }
            return report;
        }
    }  // namespace

    LoadReport LoadFrom(const std::filesystem::path& a_file) {
        return LoadImpl(a_file, nullptr, nullptr);
    }

    LoadReport LoadFrom(const std::filesystem::path& a_file,
                        const std::filesystem::path& a_fixups) {
        return LoadImpl(a_file, nullptr, &a_fixups);
    }

    LoadReport LoadFrom(const std::filesystem::path& a_file,
                        const std::filesystem::path& a_scraped,
                        const std::filesystem::path& a_fixups) {
        return LoadImpl(a_file, &a_scraped, &a_fixups);
    }

    std::filesystem::path TableFile() {
        return BuildChannel::DataPath("Overlays/overlay-locations.json");
    }

    std::filesystem::path ScrapedFile() {
        return BuildChannel::DataPath("Overlays/overlay-locations-scraped.json");
    }

    std::filesystem::path FixupsFile() {
        return BuildChannel::DataPath("Overlays/overlay-locations-fixups.json");
    }

    LoadReport Load() { return LoadFrom(TableFile(), ScrapedFile(), FixupsFile()); }

    Mask Registered(std::string_view a_overridePath) {
        const auto table = Snapshot();
        const auto at    = table->find(Key(a_overridePath));
        return at == table->end() ? kNone : at->second;
    }

    std::vector<std::string> TablePaths() {
        const auto               table = Snapshot();
        std::vector<std::string> out;
        out.reserve(table->size());
        for (const auto& [path, mask] : *table) {
            out.push_back(path);
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    std::vector<std::string> WarpaintPaths() {
        const auto               table = Snapshot();
        std::vector<std::string> out;
        for (const auto& [path, mask] : *table) {
            if (IsWarpaint(mask)) {
                out.push_back(path);
            }
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    Mask For(std::string_view a_overridePath) {
        return Resolve(Registered(a_overridePath), a_overridePath);
    }

    bool Loaded() { return g_loaded.load(std::memory_order_acquire); }
}  // namespace OS::OverlayLocations
