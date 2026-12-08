#include "ProfilesUI.h"

#include "BodyStudioLayout.h"  // the list width every page shares
#include "EditorNotice.h"
#include "EditorStyle.h"
#include "FuckCompat.h"
#include "FUCK/IconsFontAwesome6.h"
#include "OverlayApi.h"
#include "VmCall.h"  // a static call that refuses instead of dereferencing null
#include "PresetBrowse.h"  // the RaceMenu preset browser's listings + normaliser
#include "PresetRequirements.h"  // which plugins either preset format names
#include "ProfileApply.h"
#include "ProfileCapture.h"
#include "ProfilePlan.h"
#include "Settings.h"  // replaceOnLookApply: what a look does not carry
#include "ProfileStore.h"
#include "Tutorial.h"  // the Looks page's rings, its one ask, and the empty-library requirement

#include <imgui.h>

#include <fmt/ranges.h>  // fmt::join

#include <algorithm>
#include <atomic>
#include <chrono>       // clock_cast, for the preset pane's saved-on stamp
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>        // localtime_s / strftime, the same pair PaintScrape uses
#include <filesystem>
#include <cmath>
#include <fstream>  // reading a jslot to list what it needs; applying is untouched
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace OS::ProfilesUI {
    namespace {
        struct Row {
            std::string                name;
            ProfilePlan::Participation blocks;
            bool                       faceCaptured{ false };
            std::size_t                droppedBlocks{ 0 };
            // The character the look was captured on, resolved to a label at
            // refresh ("Dark Elf" or, with the plugin gone, "mod|id").
            bool        hasCharacter{ false };
            bool        female{ false };
            std::string raceLabel;
            std::vector<std::string> needs;
            std::vector<std::string> missing;
            bool                     faceNeedsUnknown{ false };
        };

        std::vector<Row> g_rows;
        std::size_t      g_rejected{ 0 };
        std::string      g_selected;  // by name; the name is the identity

        ProfilePlan::Participation g_boxes;

        inline constexpr int kTabSaved   = 0;
        inline constexpr int kTabPresets = 1;
        int                  g_looksTab{ kTabSaved };

        std::string g_saveName;
        std::string g_lookFilter;    // the library's own search
        std::string g_presetFilter;  // the preset browser's

        [[nodiscard]] bool MatchesFilter(const std::string& a_haystack,
                                         const std::string& a_needle) {
            if (a_needle.empty()) {
                return true;
            }
            const auto fold = [](std::string a_s) {
                std::transform(a_s.begin(), a_s.end(), a_s.begin(),
                               [](unsigned char c) {
                                   return static_cast<char>(std::tolower(c));
                               });
                return a_s;
            };
            return fold(a_haystack).find(fold(a_needle)) != std::string::npos;
        }

        // The search row the browse pages use, without the favourites box
        // neither list here has.
        void DrawFilterRow(const char* a_id, std::string& a_text,
                           const char* a_tipKey) {
            FUCK::SetNextItemWidth(-1.0f);
            FUCK::FilterBox(a_id, &a_text);
            if (FUCK::IsItemHovered() && a_text.empty()) {
                FUCK::SetTooltip(FUCK::Translate(a_tipKey));
            }
        }

        std::atomic<bool> g_healRefreshed{ false };
        void              NoteHealed() { g_healRefreshed.store(true); }

        bool        g_capturePending{ false };
        std::string g_captureName;
        double      g_captureNext{ 0.0 };
        double      g_captureDeadline{ 0.0 };

        bool        g_requestMenu{ false };
        std::string g_menuFor;
        bool        g_requestDelete{ false };
        bool        g_requestOverwrite{ false };
        std::string g_actionFor;  // the row a modal is about

        std::string g_nameEdit;
        std::string g_nameEditFor;
        std::string g_nameNote;
        bool        g_focusName{ false };

        constexpr double kCapturePollSeconds = 0.25;
        constexpr double kCaptureWaitSeconds = 8.0;
        // Rows before a list earns a search box of its own.
        constexpr std::size_t kFilterFromRows = 8;

        std::vector<PresetBrowse::Entry> g_presetRows;    // CharGen\Presets
        std::vector<PresetBrowse::Entry> g_exportedRows;  // CharGen\Exported, FR_ filtered
        std::string                      g_presetSelected;  // stem
        ProfileCodec::FaceFolder         g_presetSelectedFolder{
            ProfileCodec::FaceFolder::kPresets };
        std::string g_exportName;
        bool        g_wasExporting = false;  // the export's falling edge

        void RescanPresets() {
            g_presetRows =
                PresetBrowse::ListPresets(PresetBrowse::PresetsDir(), false);
            g_exportedRows =
                PresetBrowse::ListPresets(PresetBrowse::ExportedDir(), true);
            // The face kept while presets are tried on is Fitting Room's scratch copy, not one to pick
            std::erase_if(g_exportedRows, [](const PresetBrowse::Entry& a_row) { return a_row.stem == ProfileCapture::kUndoFace; });
            const auto lives = [](const std::vector<PresetBrowse::Entry>& a_rows,
                                  const std::string& a_stem) {
                for (const auto& row : a_rows) {
                    if (row.stem == a_stem) return true;
                }
                return false;
            };
            if (!g_presetSelected.empty() &&
                !lives(g_presetRows, g_presetSelected) &&
                !lives(g_exportedRows, g_presetSelected)) {
                g_presetSelected.clear();
            }
        }

        // A RaceMenu preset's hair colour, from its actor block, as RaceMenu's load from the presets folder is handed none of its own
        [[nodiscard]] std::optional<HairTint> PresetHairColour(const std::string& a_stem) {
            std::ifstream in(PresetBrowse::PresetsDir() / (a_stem + ".jslot"), std::ios::binary);
            Json::Value             root;
            Json::CharReaderBuilder rb;
            std::string             errs;
            if (!in || !Json::parseFromStream(rb, in, &root, &errs) || !root.isObject()) {
                return std::nullopt;
            }
            const auto& actor = root["actor"];
            const auto& hair  = actor.isObject() ? actor["hairColor"] : Json::Value::nullSingleton();
            if (!hair.isIntegral()) {
                return std::nullopt;
            }
            const auto argb = static_cast<std::uint32_t>(hair.asLargestUInt());
            HairTint   tint;
            tint.set = true;
            tint.r   = static_cast<std::uint8_t>((argb >> 16) & 0xFF);
            tint.g   = static_cast<std::uint8_t>((argb >> 8) & 0xFF);
            tint.b   = static_cast<std::uint8_t>(argb & 0xFF);
            return tint;
        }

        [[nodiscard]] ProfileCodec::Profile PresetProfileFor(
            const std::string& a_stem, ProfileCodec::FaceFolder a_folder) {
            ProfileCodec::Profile profile;
            profile.name = a_stem;
            profile.face = ProfileCodec::FaceBlock{
                a_stem, ProfileCodec::FaceSource::kReferenced, 0, a_folder
            };
            if (a_folder == ProfileCodec::FaceFolder::kPresets) {
                profile.face->hairColour = PresetHairColour(a_stem);
            }
            return profile;
        }

        [[nodiscard]] const Row* FindRow(const std::string& a_name) {
            for (const auto& row : g_rows) {
                if (row.name == a_name) return &row;
            }
            return nullptr;
        }

        [[nodiscard]] std::vector<std::string> MissingOf(
            const std::vector<std::string>& a_plugins) {
            std::vector<std::string> missing;
            auto* const              dh = RE::TESDataHandler::GetSingleton();
            for (const auto& plugin : a_plugins) {
                if (!dh || !dh->LookupModByName(plugin)) {
                    missing.push_back(plugin);
                }
            }
            return missing;
        }

        [[nodiscard]] std::string JoinCapped(const std::vector<std::string>& a_names,
                                             std::size_t                     a_cap = 6) {
            std::string out;
            for (std::size_t i = 0; i < a_names.size() && i < a_cap; ++i) {
                if (!out.empty()) {
                    out += ", ";
                }
                out += a_names[i];
            }
            if (a_names.size() > a_cap) {
                out += ", +" + std::to_string(a_names.size() - a_cap);
            }
            return out;
        }

        // Read a jslot purely to list what it names.  Applying one stays on
        // Papyrus CharGen; nothing here reaches an apply path.
        [[nodiscard]] std::vector<std::string> PluginsOfJslotFile(
            const std::filesystem::path& a_file, std::string& a_why) {
            std::ifstream in(a_file, std::ios::binary);
            if (!in) {
                a_why = "the file could not be opened";
                return {};
            }
            Json::Value             root;
            Json::CharReaderBuilder rb;
            std::string             errs;
            if (!Json::parseFromStream(rb, in, &root, &errs)) {
                a_why = "the file is not readable JSON";
                return {};
            }
            return PresetRequirements::PluginsFromJslot(root, a_why);
        }

        struct PresetFacts {
            bool          known{ false };   // the stat succeeded
            bool          binaryOnly{ false };  // a .slot with no .jslot beside it
            std::uintmax_t bytes{ 0 };
            std::string   saved;            // local time, or empty
            bool          exported{ false };  // came from the Exported folder
            bool          meshPresent{ false };
            bool          tintPresent{ false };

            bool                     needsRead{ false };
            std::vector<std::string> needs;
            std::vector<std::string> missing;

            // What the face is made of, as RaceMenu lists it: its weight, hair colour, head parts and painted layers
            std::optional<float>                             weight;
            std::optional<ImVec4>                            hairColour;
            std::vector<std::pair<std::string, std::string>> parts;  // the part's kind, then its name
            std::vector<ImVec4>                              tints;
        };

        // A colour as RaceMenu writes one, 0xAARRGGBB
        [[nodiscard]] ImVec4 ColourOfArgb(std::uint32_t a_argb) {
            return ImVec4(static_cast<float>((a_argb >> 16) & 0xFF) / 255.0f, static_cast<float>((a_argb >> 8) & 0xFF) / 255.0f,
                          static_cast<float>(a_argb & 0xFF) / 255.0f, static_cast<float>((a_argb >> 24) & 0xFF) / 255.0f);
        }

        // A head part's kind, by the game's numbering
        [[nodiscard]] const char* PartKindKey(int a_type) {
            switch (a_type) {
            case 1:  return "$MFR_Looks_PartFace";
            case 2:  return "$MFR_Looks_PartEyes";
            case 3:  return "$MFR_Looks_PartHair";
            case 4:  return "$MFR_Looks_PartFacialHair";
            case 5:  return "$MFR_Looks_PartScar";
            case 6:  return "$MFR_Looks_PartBrows";
            default: return "$MFR_Looks_PartOther";
            }
        }

        // Read a jslot for what the face is made of, to show beside it. Anything it doesn't carry is left out
        void ReadPresetDetail(const std::filesystem::path& a_file, PresetFacts& a_out) {
            std::ifstream in(a_file, std::ios::binary);
            Json::Value             root;
            Json::CharReaderBuilder rb;
            std::string             errs;
            if (!in || !Json::parseFromStream(rb, in, &root, &errs) || !root.isObject()) {
                return;
            }
            if (const auto& actor = root["actor"]; actor.isObject()) {
                if (const auto& weight = actor["weight"]; weight.isNumeric()) {
                    a_out.weight = weight.asFloat();
                }
                if (const auto& hair = actor["hairColor"]; hair.isIntegral()) {
                    auto colour       = ColourOfArgb(static_cast<std::uint32_t>(hair.asLargestUInt()));
                    colour.w          = 1.0f;
                    a_out.hairColour = colour;
                }
            }
            auto* const dh = RE::TESDataHandler::GetSingleton();
            if (const auto& parts = root["headParts"]; parts.isArray()) {
                for (const auto& part : parts) {
                    if (!part.isObject()) {
                        continue;
                    }
                    const int   type = part["type"].isIntegral() ? part["type"].asInt() : -1;
                    std::string name;
                    if (const auto& id = part["formIdentifier"]; id.isString()) {
                        // "Plugin.esp|00123456", named by the part's own form where the plugin's loaded
                        const std::string ident = id.asString();
                        const auto        bar   = ident.find('|');
                        if (bar != std::string::npos && dh) {
                            const auto local = static_cast<RE::FormID>(std::strtoul(ident.c_str() + bar + 1, nullptr, 16)) & 0xFFFFFF;
                            if (auto* form = dh->LookupForm(local, ident.substr(0, bar))) {
                                if (const char* edid = form->GetFormEditorID(); edid && *edid) {
                                    name = edid;
                                } else if (const char* full = form->GetName(); full && *full) {
                                    name = full;
                                }
                            }
                        }
                        if (name.empty()) {
                            name = ident;
                        }
                    }
                    if (!name.empty()) {
                        a_out.parts.emplace_back(FUCK::Translate(PartKindKey(type)), std::move(name));
                    }
                }
                std::ranges::stable_sort(a_out.parts, {}, &std::pair<std::string, std::string>::first);
            }
            if (const auto& tints = root["tintInfo"]; tints.isArray()) {
                for (const auto& tint : tints) {
                    if (!tint.isObject() || !tint["color"].isIntegral()) {
                        continue;
                    }
                    const auto colour = ColourOfArgb(static_cast<std::uint32_t>(tint["color"].asLargestUInt()));
                    if (colour.w > 0.02f) {
                        a_out.tints.push_back(colour);
                    }
                }
            }
        }

        PresetFacts g_facts;

        // A row of colour swatches, wrapping to the pane's width
        void DrawSwatches(const std::vector<ImVec4>& a_colours, const char* a_id) {
            const float side = OS::ui::FontSize();
            const float gap  = OS::ui::ItemSpacing().x;
            const auto  cols = static_cast<std::size_t>(std::max(1.0f, std::floor((FUCK::GetContentRegionAvail().x + gap) / (side + gap))));
            FUCK::PushID(a_id);
            for (std::size_t i = 0; i < a_colours.size(); ++i) {
                if (i % cols != 0) {
                    FUCK::SameLine();
                }
                FUCK::PushID(static_cast<int>(i));
                FUCK::ColorButton("##swatch", ImVec4(a_colours[i].x, a_colours[i].y, a_colours[i].z, 1.0f),
                                  FUCK::ColorEditFlags::kNoTooltip, ImVec2(side, side));
                FUCK::PopID();
            }
            FUCK::PopID();
        }

        // The face's makings under its facts: weight, hair colour, head parts and painted layers
        void DrawPresetDetail() {
            const auto& f = g_facts;
            if (!f.weight && !f.hairColour && f.parts.empty() && f.tints.empty()) {
                return;
            }
            FUCK::Spacing();
            FUCK::SeparatorText("$MFR_Looks_DetHeader"_T);
            if (f.weight) {
                FUCK::TextDisabled("%s", OS::ui::FormatF("$MFR_Looks_DetWeight"_T, static_cast<double>(*f.weight)).c_str());
            }
            if (f.hairColour) {
                FUCK::TextDisabled("%s", "$MFR_Looks_DetHairColour"_T);
                FUCK::SameLine();
                DrawSwatches({ *f.hairColour }, "hair");
            }
            for (const auto& [kind, name] : f.parts) {
                FUCK::TextDisabled("%s:", kind.c_str());
                FUCK::SameLine();
                FUCK::TextUnformatted(name.c_str());
            }
            if (!f.tints.empty()) {
                FUCK::TextDisabled("%s", "$MFR_Looks_DetTints"_T);
                DrawSwatches(f.tints, "tints");
            }
        }

        [[nodiscard]] std::string StampOf(const std::filesystem::path& a_file) {
            std::error_code ec;
            const auto      wt = std::filesystem::last_write_time(a_file, ec);
            if (ec) {
                return {};
            }
            const auto sys = std::chrono::clock_cast<std::chrono::system_clock>(wt);
            const auto t   = std::chrono::system_clock::to_time_t(sys);
            std::tm    local{};
            if (localtime_s(&local, &t) != 0) {
                return {};
            }
            char buffer[32]{};
            if (std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &local) == 0) {
                return {};
            }
            return buffer;
        }

        // Recomputed on selection change only. A stat per frame is a syscall
        // per frame for an answer that cannot move while the editor is modal.
        void RefreshFacts() {
            g_facts = PresetFacts{};
            if (g_presetSelected.empty()) {
                return;
            }
            const bool exported =
                g_presetSelectedFolder == ProfileCodec::FaceFolder::kExported;
            g_facts.exported = exported;
            const auto dir =
                exported ? PresetBrowse::ExportedDir() : PresetBrowse::PresetsDir();

            std::error_code ec;
            auto            file = dir / (g_presetSelected + ".jslot");
            if (!std::filesystem::exists(file, ec)) {
                file                  = dir / (g_presetSelected + ".slot");
                g_facts.binaryOnly    = std::filesystem::exists(file, ec);
                if (!g_facts.binaryOnly) {
                    return;
                }
            }
            g_facts.bytes = std::filesystem::file_size(file, ec);
            if (ec) {
                g_facts.bytes = 0;
            }
            g_facts.saved = StampOf(file);
            g_facts.known = true;

            if (exported) {
                g_facts.meshPresent = std::filesystem::exists(
                    PresetBrowse::ExportedMeshesDir() / (g_presetSelected + ".nif"), ec);
                g_facts.tintPresent = std::filesystem::exists(
                    PresetBrowse::ExportedTintsDir() / (g_presetSelected + ".dds"), ec);
            }

            if (!g_facts.binaryOnly) {
                std::string why;
                g_facts.needs = PluginsOfJslotFile(file, why);
                if (why.empty()) {
                    g_facts.needsRead = true;
                    g_facts.missing   = MissingOf(g_facts.needs);
                    if (!g_facts.missing.empty()) {
                        spdlog::info("ProfilesUI: preset '{}' needs {} plugin(s), {} absent: {}",
                                     g_presetSelected, g_facts.needs.size(),
                                     g_facts.missing.size(),
                                     fmt::join(g_facts.missing, ", "));
                    }
                } else {
                    spdlog::info("ProfilesUI: preset '{}': could not read what it needs: {}",
                                 g_presetSelected, why);
                }
                ReadPresetDetail(file, g_facts);
            }
        }

        void SelectRow(const std::string& a_name) {
            g_selected = a_name;
            if (const auto* row = FindRow(a_name)) {
                g_boxes = row->blocks;
            } else {
                g_boxes = ProfilePlan::Participation{};
            }
        }

        void Refresh() {
            auto& store = ProfileStore::GetSingleton();
            store.Load();
            const auto entries = store.Snapshot();
            g_rows.clear();
            g_rows.reserve(entries.size());
            for (const auto& entry : entries) {
                Row row;
                row.name          = entry.profile.name;
                row.blocks        = ProfilePlan::ParticipationFor(entry.profile);
                row.faceCaptured  = entry.profile.face.has_value() &&
                                    entry.profile.face->source ==
                                        ProfileCodec::FaceSource::kCaptured;
                row.droppedBlocks = entry.dropped.size();
                if (entry.profile.character) {
                    row.hasCharacter = true;
                    row.female       = entry.profile.character->female;
                    const auto& key  = entry.profile.character->race;
                    auto* const dh   = RE::TESDataHandler::GetSingleton();
                    auto* const race =
                        dh ? dh->LookupForm<RE::TESRace>(key.localFormID,
                                                         key.modName)
                           : nullptr;
                    if (race && race->GetName() && race->GetName()[0]) {
                        row.raceLabel = race->GetName();
                    } else {
                        row.raceLabel = fmt::format("{}|{:06X}", key.modName,
                                                    key.localFormID);
                    }
                }
                row.needs = PresetRequirements::PluginsFromProfile(entry.profile);
                if (entry.profile.face) {
                    const auto dir = entry.profile.face->folder ==
                                             ProfileCodec::FaceFolder::kExported
                                         ? PresetBrowse::ExportedDir()
                                         : PresetBrowse::PresetsDir();
                    std::string faceWhy;
                    const auto  faceNeeds = PluginsOfJslotFile(
                        dir / (entry.profile.face->jslot + ".jslot"), faceWhy);
                    if (faceWhy.empty()) {
                        for (const auto& plugin : faceNeeds) {
                            if (std::ranges::none_of(row.needs,
                                                     [&](const std::string& a_have) {
                                                         return _stricmp(a_have.c_str(),
                                                                         plugin.c_str()) == 0;
                                                     })) {
                                row.needs.push_back(plugin);
                            }
                        }
                    } else {
                        row.faceNeedsUnknown = true;
                    }
                }
                std::sort(row.needs.begin(), row.needs.end(),
                          [](const std::string& a_lhs, const std::string& a_rhs) {
                              return _stricmp(a_lhs.c_str(), a_rhs.c_str()) < 0;
                          });
                row.missing = MissingOf(row.needs);
                for (const auto& line : entry.dropped) {
                    spdlog::info("ProfilesUI: '{}': {}", row.name, line);
                }
                if (!row.missing.empty()) {
                    spdlog::info("ProfilesUI: look '{}' needs {} plugin(s), {} absent: {}",
                                 row.name, row.needs.size(), row.missing.size(),
                                 fmt::join(row.missing, ", "));
                }
                g_rows.push_back(std::move(row));
            }
            std::sort(g_rows.begin(), g_rows.end(),
                      [](const Row& a_a, const Row& a_b) {
                          return _stricmp(a_a.name.c_str(), a_b.name.c_str()) < 0;
                      });
            g_rejected = store.RejectedCount();
            if (!g_selected.empty() && !FindRow(g_selected)) {
                g_selected.clear();
            }
            if (!g_selected.empty()) {
                SelectRow(g_selected);  // re-seed the boxes from the fresh read
            }
        }

        class DeleteAnswer : public RE::BSScript::IStackCallbackFunctor {
        public:
            explicit DeleteAnswer(std::string a_jslot) : jslot_(std::move(a_jslot)) {}
            void operator()(RE::BSScript::Variable) override {
                spdlog::info("ProfilesUI: CharGen.DeleteCharacter answered for "
                             "'{}'.", jslot_);
            }
            bool CanSave() const override { return false; }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

        private:
            std::string jslot_;
        };

        void DeleteCapturedJslot(const std::string& a_jslot) {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) {
                spdlog::warn("ProfilesUI: no Papyrus VM; the captured jslot "
                             "'{}' stays behind in CharGen's folder.", a_jslot);
                return;
            }
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{
                new DeleteAnswer(a_jslot)
            };
            auto* args = RE::MakeFunctionArguments(RE::BSFixedString(a_jslot));
            if (!VmCall::Static(vm, "CharGen", "DeleteCharacter", args, cb)) {
                spdlog::warn("ProfilesUI: CharGen.DeleteCharacter refused for "
                             "'{}'; the jslot stays behind.", a_jslot);
            }
        }

        void BeginCapture(RE::Actor* a_player, const std::string& a_name) {
            ProfileCapture::Capture(a_player, a_name, OverlayApi::Available());
            g_capturePending  = true;
            g_captureName     = a_name;
            g_captureNext     = 0.0;
            g_captureDeadline = FUCK::GetTime() + kCaptureWaitSeconds;
        }

        void PollCapture() {
            if (!g_capturePending) {
                return;
            }
            const double now = FUCK::GetTime();
            if (now < g_captureNext) {
                return;
            }
            g_captureNext = now + kCapturePollSeconds;
            auto& store   = ProfileStore::GetSingleton();
            store.Load();
            if (store.Find(g_captureName)) {
                Refresh();
                RescanPresets();
                SelectRow(g_captureName);
                g_capturePending = false;
                g_saveName.clear();
                return;
            }
            if (now > g_captureDeadline) {
                spdlog::warn("ProfilesUI: '{}' never appeared in the store "
                             "within {}s; see ProfileCapture's lines above.",
                             g_captureName, kCaptureWaitSeconds);
                g_capturePending = false;
                Refresh();
            }
        }

        void BlockCheckbox(const char* a_label, bool& a_value, bool a_present,
                           bool a_usable, const char* a_absentTip,
                           const char* a_unusableTip, bool a_coming = false) {
            const bool enabled = a_present && a_usable;
            if (!enabled) {
                FUCK::BeginDisabled();
                bool off = a_coming;
                FUCK::Checkbox(a_label, &off);
                FUCK::EndDisabled();
            } else {
                FUCK::Checkbox(a_label, &a_value);
            }
            if (FUCK::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                if (!a_present) {
                    FUCK::SetTooltip(a_absentTip);
                } else if (!a_usable) {
                    FUCK::SetTooltip(a_unusableTip);
                }
            }
        }

        // The page's two halves, on FLICK's tab bar
        void DrawTabStrip() {
            struct PageTab {
                const char* label;
                int         id;
            };
            const PageTab tabs[] = {
                { "$MFR_Looks_TabSaved"_T, kTabSaved },
                { "$MFR_Looks_PresetsHeader"_T, kTabPresets },
            };
            if (!FUCK::BeginTabBar("##looks_tabs", ImGuiTabBarFlags_NoTooltip)) {
                return;
            }
            for (const auto& tab : tabs) {
                if (FUCK::BeginTabItem(tab.label)) {
                    if (g_looksTab != tab.id) {
                        g_looksTab = tab.id;
                    }
                    FUCK::EndTabItem();
                }
            }
            FUCK::EndTabBar();
        }

        // The button rows under the look's parts and the preset's facts, fitted to them as drawn
        OS::ui::FooterFit g_looksFooter;
        OS::ui::FooterFit g_presetFooter;

        // The face from before this visit's first preset, kept in a scratch jslot so trying one on can be taken back. A preset
        // waits on the copy landing, as the save runs on the VM and would otherwise catch the preset's face instead
        bool                               g_undoHeld = false;
        // The rest read off the character with it, for its skin tone, which paints the body and which a RaceMenu face file
        // doesn't bring back on its own
        std::optional<ProfileCodec::Profile> g_undoBlocks;
        std::shared_ptr<std::atomic<bool>> g_undoSaving;
        double                             g_undoSince = 0.0;
        std::string                        g_pendingStem;
        ProfileCodec::FaceFolder           g_pendingFolder{ ProfileCodec::FaceFolder::kPresets };

        void LoadPresetFace(RE::Actor* a_player, const std::string& a_stem, ProfileCodec::FaceFolder a_folder) {
            ProfilePlan::Participation boxes;
            boxes.face = true;
            ProfileApply::Apply(a_player, PresetProfileFor(a_stem, a_folder), boxes);
        }

        // Puts the preset on once the face before it is kept, or after ten seconds without, so a refused save can't block it
        void PollUndoSave(RE::Actor* a_player) {
            if (!g_undoSaving) {
                return;
            }
            const bool landed = g_undoSaving->load() && ProfileCapture::UndoFaceSaved();
            if (!landed && FUCK::GetTime() - g_undoSince < 10.0) {
                return;
            }
            g_undoSaving.reset();
            g_undoHeld = landed;
            if (!landed) {
                spdlog::warn("ProfilesUI: the face wasn't kept before preset '{}', so it can't be restored", g_pendingStem);
            }
            if (a_player && !g_pendingStem.empty()) {
                LoadPresetFace(a_player, g_pendingStem, g_pendingFolder);
            }
            g_pendingStem.clear();
        }

        // A preset onto the player, the face before the first of this visit's kept first so it can be taken back
        void LoadPreset(RE::Actor* a_player, const std::string& a_stem, ProfileCodec::FaceFolder a_folder) {
            if (!a_player || a_stem.empty() || g_undoSaving) {
                return;
            }
            if (g_undoHeld) {
                LoadPresetFace(a_player, a_stem, a_folder);
                return;
            }
            g_undoBlocks    = ProfileCapture::SnapshotBlocks(a_player, ProfileCapture::kUndoFace);
            g_undoSaving    = ProfileCapture::SaveUndoFace();
            g_undoSince     = FUCK::GetTime();
            g_pendingStem   = a_stem;
            g_pendingFolder = a_folder;
        }

        // RaceMenu Enhancer's presets panel, its cards with portraits, drawn in place of the presets list when it's installed, through
        // the functions its DLL exports. A card picked shows its facts here, and one loaded goes on as the Load button puts it
        namespace RaceMenuEnhancer {
            using DrawPresets_t = void (*)(float, void (*)(const char*), void (*)(const char*), const char*);

            DrawPresets_t DrawPresets() {
                static const DrawPresets_t s_draw = [] () -> DrawPresets_t {
                    auto* const mod = GetModuleHandleW(L"FUCK-RACE.dll");
                    if (!mod) {
                        return nullptr;
                    }
                    using GetApiVersion_t = std::uint32_t (*)();
                    const auto version =
                        reinterpret_cast<GetApiVersion_t>(GetProcAddress(mod, "RaceMenuEnhancer_GetApiVersion"));
                    if (!version || version() != 1) {
                        spdlog::info("ProfilesUI: RaceMenu Enhancer is loaded without a presets panel to share, so the list stays");
                        return nullptr;
                    }
                    return reinterpret_cast<DrawPresets_t>(GetProcAddress(mod, "RaceMenuEnhancer_DrawPresets"));
                }();
                return s_draw;
            }

            void OnPick(const char* a_stem) {
                g_presetSelected       = a_stem ? a_stem : "";
                g_presetSelectedFolder = ProfileCodec::FaceFolder::kPresets;
                RefreshFacts();
            }

            void OnLoad(const char* a_stem) {
                if (a_stem) {
                    LoadPreset(RE::PlayerCharacter::GetSingleton(), a_stem, ProfileCodec::FaceFolder::kPresets);
                }
            }
        }
    }  // namespace

    namespace {
        // What the tab is for, in the space a look would fill: what a look keeps, how one comes back, and with no looks yet,
        // a button to save the first
        void DrawLooksIntro(RE::Actor* a_player, bool a_empty) {
            FUCK::SeparatorText(a_empty ? "$MFR_Looks_IntroEmptyTitle"_T : "$MFR_Looks_IntroTitle"_T);
            OS::ui::TextDisabledWrapped("$MFR_Looks_Intro1"_T);
            FUCK::Spacing();
            OS::ui::TextDisabledWrapped("$MFR_Looks_Intro2"_T);
            FUCK::Spacing();
            OS::ui::TextDisabledWrapped("$MFR_Looks_Intro3"_T);
            FUCK::Spacing();
            if (!a_empty) {
                OS::ui::TextDisabledWrapped("$MFR_Looks_PickPrompt"_T);
                return;
            }
            // The first look under the name in the box, else the character's own name
            std::string name = g_saveName;
            if (name.find_first_not_of(" \t") == std::string::npos) {
                const char* own = a_player ? a_player->GetName() : nullptr;
                name            = own && *own ? own : "$MFR_Looks_FirstName"_T;
            }
            FUCK::Spacing();
            const auto first = OS::ui::Button("$MFR_Looks_SaveCurrent"_T, !a_player || g_capturePending);
            if (first.clicked && a_player && !g_capturePending) {
                if (ProfileStore::GetSingleton().NameAvailable(name)) {
                    BeginCapture(a_player, name);
                } else {
                    g_actionFor        = name;
                    g_requestOverwrite = true;
                }
            }
            if (first.hovered) {
                FUCK::SetTooltip(OS::ui::FormatF("$MFR_Looks_SaveCurrentTip"_T, name.c_str()).c_str());
            }
        }
    }

    void OnOpen(RE::Actor*) {
        ProfileCapture::HealFacelessFromDisk(&NoteHealed);
        Refresh();
        RescanPresets();
        Tutorial::SetRequirement(Tutorial::Requires::kSavedLooks, !g_rows.empty());
        // The selection survives RE-entry on purpose, unlike the browse pages: a look is a named thing the player came
        // back to, not a framing the camera should forget
    }

    void Draw(RE::Actor* a_player) {
        if (g_healRefreshed.exchange(false)) {
            Refresh();
        }
        auto* const player = RE::PlayerCharacter::GetSingleton();

        PollCapture();
        PollUndoSave(player);

        if (a_player && player && a_player != player) {
            OS::ui::TextDisabledWrapped("$MFR_Looks_PlayerOnly"_T);
            FUCK::Spacing();
        }

        DrawTabStrip();
        FUCK::Separator();

        const bool looksTab = g_looksTab == kTabSaved;
        if (looksTab) {
            FUCK::PushID("looks_saved");

        {
            const ImVec2 saveRowTop = FUCK::GetCursorScreenPos();
            const float buttonW =
                FUCK::CalcTextSize("$MFR_Looks_Save"_T).x +
                OS::ui::FramePadding().x * 4.0f;
            FUCK::SetNextItemWidth(
                std::max(OS::ui::FontSize() * 6.0f,
                         FUCK::GetContentRegionAvail().x - buttonW -
                             OS::ui::ItemSpacing().x));
            FUCK::InputText("##look_name", &g_saveName);
            FUCK::SameLine();
            const bool nameEmpty = g_saveName.find_first_not_of(" \t") ==
                                   std::string::npos;
            const auto save = OS::ui::Button(
                "$MFR_Looks_Save"_T,
                nameEmpty || !player || g_capturePending);
            if (save.clicked && player && !nameEmpty && !g_capturePending) {
                if (ProfileStore::GetSingleton().NameAvailable(g_saveName)) {
                    BeginCapture(player, g_saveName);
                } else {
                    // Same name = same look being re-saved; ask before the
                    // old capture is replaced, the delete modal's manners.
                    g_actionFor        = g_saveName;
                    g_requestOverwrite = true;
                }
            }
            if (save.hovered) {
                FUCK::SetTooltip(g_capturePending ? "$MFR_Looks_SavePendingTip"_T
                                 : nameEmpty     ? "$MFR_Looks_NameHint"_T
                                                 : "$MFR_Looks_SaveTip"_T);
            }
            Tutorial::PublishAnchor(
                Tutorial::Anchor::kLooksSave, saveRowTop,
                ImVec2(saveRowTop.x + FUCK::GetContentRegionAvail().x,
                       FUCK::GetItemRectMax().y));
        }
        FUCK::Separator();

        const bool libraryEmpty = g_rows.empty() && !g_capturePending;
        if (libraryEmpty) {
            DrawLooksIntro(player, true);
        }

        const float paneH =
            std::max(OS::ui::FontSize() * 8.0f,
                     FUCK::GetContentRegionAvail().y);
        const float listW = BodyStudioLayout::LibraryWidth(FUCK::GetContentRegionAvail().x, OS::ui::FontSize());

        if (!libraryEmpty) {
        const ImVec2 listTop = FUCK::GetCursorScreenPos();
        FUCK::BeginChild("looks_list", ImVec2(listW, paneH), true);
        {
            const bool worthFiltering =
                g_rows.size() > kFilterFromRows || !g_lookFilter.empty();
            if (worthFiltering) {
                DrawFilterRow("##looks_filter", g_lookFilter,
                              "$MFR_Looks_Search");
                FUCK::Separator();
            }
            std::size_t shown = 0;
            for (const auto& row : g_rows) {
                if (!MatchesFilter(row.name, g_lookFilter)) {
                    continue;
                }
                ++shown;
                FUCK::PushID(row.name.c_str());
                const bool selected = row.name == g_selected;
                if (FUCK::Selectable(row.name.c_str(), selected)) {
                    SelectRow(row.name);
                    Tutorial::NotifyAction(Tutorial::Action::kSelectedLook);
                }
                if (FUCK::IsItemClicked(ImGuiMouseButton_Right)) {
                    SelectRow(row.name);
                    g_menuFor     = row.name;
                    g_requestMenu = true;
                }
                if (row.droppedBlocks > 0 && FUCK::IsItemHovered()) {
                    OS::ui::SetTooltipF("$MFR_Looks_DroppedTip"_T,
                                        static_cast<int>(row.droppedBlocks));
                }
                FUCK::PopID();
            }
            // A filter that hides everything must say so; an empty list under
            // a full library reads as a lost library.
            if (shown == 0 && !g_lookFilter.empty()) {
                FUCK::TextDisabled("%s", "$MFR_Looks_NoMatch"_T);
            }
            if (g_capturePending) {
                FUCK::TextDisabled("%s", "$MFR_Looks_Saving"_T);
            }
        }
        FUCK::EndChild();
        Tutorial::PublishAnchor(Tutorial::Anchor::kLooksLibrary, listTop,
                                ImVec2(listTop.x + listW, listTop.y + paneH));

        FUCK::SameLine();

        FUCK::BeginChild("looks_detail", ImVec2(0.0f, paneH), true);
        {
            const auto* row = g_selected.empty() ? nullptr : FindRow(g_selected);
            if (!row) {
                DrawLooksIntro(player, false);
            } else {
                if (g_nameEditFor != row->name) {
                    g_nameEdit    = row->name;
                    g_nameEditFor = row->name;
                    g_nameNote.clear();
                }
                FUCK::AlignTextToFramePadding();
                FUCK::TextUnformatted("$MFR_Name"_T);
                FUCK::SameLine();
                if (g_focusName) {
                    g_focusName = false;
                    FUCK::SetKeyboardFocusHere();
                }
                FUCK::SetNextItemWidth(
                    std::max(OS::ui::FontSize() * 8.0f,
                             FUCK::GetContentRegionAvail().x));
                FUCK::InputText("##look_rename", &g_nameEdit);
                if (FUCK::IsItemDeactivatedAfterEdit()) {
                    const std::string from = row->name;
                    const bool        blank =
                        g_nameEdit.find_first_not_of(" \t") == std::string::npos;
                    auto& store = ProfileStore::GetSingleton();
                    if (blank || g_nameEdit == from) {
                        g_nameEdit = from;
                        g_nameNote.clear();
                    } else if (!store.NameAvailable(g_nameEdit, from)) {
                        g_nameNote = "$MFR_Looks_NameTaken"_T;
                        g_nameEdit = from;
                    } else {
                        std::string error;
                        if (store.Rename(from, g_nameEdit, error)) {
                            const std::string to = g_nameEdit;
                            Refresh();
                            SelectRow(to);
                            g_nameEdit    = to;
                            g_nameEditFor = to;
                            g_nameNote.clear();
                            EditorStyle::PlayUISound("UIMenuOK");
                        } else {
                            spdlog::warn("ProfilesUI: rename of '{}' refused: {}",
                                         from, error);
                            g_nameEdit = from;
                        }
                    }
                }
                if (!g_nameNote.empty()) {
                    FUCK::TextDisabled("%s", g_nameNote.c_str());
                }
                if (row->hasCharacter) {
                    FUCK::TextDisabled("$MFR_Looks_CharacterNote"_T,
                                       row->raceLabel.c_str(),
                                       row->female ? "$MFR_Looks_Female"_T
                                                   : "$MFR_Looks_Male"_T);
                }

                if (!row->needs.empty()) {
                    OS::ui::TextDisabledWrapped(
                        OS::ui::FormatF("$MFR_Looks_PresetNeeds"_T,
                                        JoinCapped(row->needs).c_str())
                            .c_str());
                }
                if (!row->missing.empty()) {
                    OS::ui::TextDisabledWrapped(
                        OS::ui::FormatF("$MFR_Looks_PresetMissingMods"_T,
                                        JoinCapped(row->missing).c_str())
                            .c_str());
                }
                if (row->faceNeedsUnknown) {
                    OS::ui::TextDisabledWrapped("$MFR_Looks_LookFaceUnknown"_T);
                }
                FUCK::Separator();

                const bool faceUsable = OverlayApi::Available();
                if (!faceUsable) {
                    g_boxes.face = false;
                }

                const auto usable   = ProfilePlan::EveryUsable(row->blocks,
                                                               faceUsable);
                const int  takeN    = ProfilePlan::Count(
                    ProfilePlan::And(g_boxes, usable));
                const int  usableN  = ProfilePlan::Count(usable);
                FUCK::AlignTextToFramePadding();
                FUCK::TextDisabled(
                    "%s", OS::ui::FormatF("$MFR_Looks_PartsSummary"_T, takeN,
                                          usableN)
                              .c_str());
                FUCK::SameLine();
                const auto all = OS::ui::Button("$MFR_Looks_PartsAll"_T, takeN == usableN);
                if (all.clicked) {
                    g_boxes = usable;
                }
                if (all.hovered) {
                    FUCK::SetTooltip("$MFR_Looks_PartsAllTip"_T);
                }
                FUCK::SameLine();
                const auto none = OS::ui::Button("$MFR_Looks_PartsNone"_T, takeN == 0);
                if (none.clicked) {
                    g_boxes = ProfilePlan::Participation{};
                }
                if (none.hovered) {
                    FUCK::SetTooltip("$MFR_Looks_PartsNoneTip"_T);
                }
                FUCK::Spacing();

                const float footerH = g_looksFooter.Height();
                const float boxesH =
                    std::max(OS::ui::FontSize() * 3.0f,
                             FUCK::GetContentRegionAvail().y - footerH);
                const ImVec2 boxesTop = FUCK::GetCursorScreenPos();
                const float  boxesW   = FUCK::GetContentRegionAvail().x;
                FUCK::BeginChild("looks_blocks", ImVec2(0.0f, boxesH), false);

                FUCK::BeginGroup();
                BlockCheckbox("$MFR_Looks_BlockCharacter"_T, g_boxes.character,
                              row->blocks.character, true,
                              "$MFR_Looks_BlockAbsentTip"_T, "");
                FUCK::Spacing();

                if (FUCK::CollapsingHeader("$MFR_Looks_GroupHeadFace"_T,
                                         ImGuiTreeNodeFlags_DefaultOpen)) {
                    const bool facePending =
                        !row->blocks.face &&
                        ProfileCapture::FacePending(row->name);
                    BlockCheckbox("$MFR_Looks_BlockFace"_T, g_boxes.face,
                                  row->blocks.face, faceUsable,
                                  facePending ? "$MFR_Looks_FaceSavingTip"_T
                                              : "$MFR_Looks_BlockAbsentTip"_T,
                                  "$MFR_Looks_FaceOffTip"_T, facePending);
                    BlockCheckbox("$MFR_Looks_BlockSkin"_T, g_boxes.skin,
                                  row->blocks.skin, true,
                                  "$MFR_Looks_BlockAbsentTip"_T, "");
                    BlockCheckbox("$MFR_Looks_BlockMakeup"_T, g_boxes.makeup,
                                  row->blocks.makeup, true,
                                  "$MFR_Looks_BlockAbsentTip"_T, "");
                    BlockCheckbox("$MFR_Looks_BlockOverlays"_T, g_boxes.overlays,
                                  row->blocks.overlays, true,
                                  "$MFR_Looks_BlockAbsentTip"_T, "");
                }
                if (FUCK::CollapsingHeader("$MFR_Looks_GroupBody"_T,
                                         ImGuiTreeNodeFlags_DefaultOpen)) {
                    BlockCheckbox("$MFR_Looks_BlockWeight"_T, g_boxes.weight,
                                  row->blocks.weight, true,
                                  "$MFR_Looks_BlockAbsentTip"_T, "");
                    BlockCheckbox("$MFR_Looks_BlockBody"_T, g_boxes.body,
                                  row->blocks.body, true,
                                  "$MFR_Looks_BlockAbsentTip"_T, "");
                    BlockCheckbox("$MFR_Looks_BlockShape"_T, g_boxes.shape,
                                  row->blocks.shape, true,
                                  "$MFR_Looks_BlockAbsentTip"_T, "");
                }
                if (FUCK::CollapsingHeader("$MFR_Looks_GroupWorn"_T,
                                         ImGuiTreeNodeFlags_DefaultOpen)) {
                    BlockCheckbox("$MFR_Looks_BlockOutfit"_T, g_boxes.outfit,
                                  row->blocks.outfit, true,
                                  "$MFR_Looks_BlockAbsentTip"_T, "");
                    BlockCheckbox("$MFR_Looks_BlockDyes"_T, g_boxes.dyes,
                                  row->blocks.dyes, true,
                                  "$MFR_Looks_BlockAbsentTip"_T, "");
                }
                FUCK::EndGroup();
                FUCK::EndChild();
                Tutorial::PublishAnchor(
                    Tutorial::Anchor::kLooksParts, boxesTop,
                    ImVec2(boxesTop.x + boxesW, boxesTop.y + boxesH));
                FUCK::Separator();

                const bool anyBox = g_boxes.character || g_boxes.face ||
                                    g_boxes.outfit ||
                                    g_boxes.dyes || g_boxes.makeup ||
                                    g_boxes.weight || g_boxes.body ||
                                    g_boxes.shape || g_boxes.skin ||
                                    g_boxes.overlays;
                const auto apply =
                    OS::ui::Button("$MFR_Apply"_T, !anyBox || !player);
                if (apply.clicked && anyBox && player) {
                    auto& store = ProfileStore::GetSingleton();
                    store.Load();
                    if (const auto entry = store.Find(row->name)) {
                        ProfileApply::Apply(player, entry->profile, g_boxes);
                        g_undoHeld = false;  // a look replaces the face, so there's no preset left to take back
                    } else {
                        spdlog::warn("ProfilesUI: '{}' vanished from the "
                                     "store before Apply.", row->name);
                        Refresh();
                    }
                }
                if (apply.hovered) {
                    FUCK::SetTooltip("$MFR_Looks_ApplyTip"_T);
                }

                {
                    const float delW = FUCK::CalcTextSize("$MFR_Delete"_T).x +
                                       OS::ui::FramePadding().x * 2.0f;
                    const ImVec2 nextLine = FUCK::GetCursorPos();
                    FUCK::SameLine();
                    if (FUCK::GetCursorPos().x + delW + OS::ui::EdgeClearance() >
                        FUCK::GetWindowSize().x - OS::ui::WindowPadding().x) {
                        FUCK::SetCursorPos(nextLine);
                    }
                }
                const auto del = OS::ui::Button("$MFR_Delete"_T);
                if (del.clicked) {
                    g_actionFor     = row->name;
                    g_requestDelete = true;
                }
                if (del.hovered && row->faceCaptured) {
                    FUCK::SetTooltip("$MFR_Looks_DeleteFaceTip"_T);
                }

                {
                    auto& s       = Settings::GetSingleton();
                    bool  replace = s.replaceOnLookApply;
                    const float boxW  = FUCK::GetFrameHeight();
                    const float wantW = FUCK::CalcTextSize("$MFR_Looks_Replace"_T).x +
                                        OS::ui::ItemSpacing().x + boxW;
                    const ImVec2 nextLine = FUCK::GetCursorPos();
                    FUCK::SameLine();
                    const float rowRight = FUCK::GetWindowSize().x -
                                           OS::ui::WindowPadding().x - OS::ui::EdgeClearance();
                    const float here = FUCK::GetCursorPos().x;
                    if (here + wantW > rowRight) {
                        FUCK::SetCursorPos(nextLine);  // no room beside Delete
                    } else {
                        FUCK::SetCursorPosX(rowRight - wantW);
                    }
                    if (FUCK::Checkbox("$MFR_Looks_Replace"_T, &replace, false, true)) {
                        s.replaceOnLookApply = replace;
                        s.Save();
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Looks_ReplaceTip"_T);
                    }
                }
            }
        }
        g_looksFooter.Fit();
        FUCK::EndChild();

        if (g_rejected > 0) {
            FUCK::TextDisabled("$MFR_Looks_Rejected"_T,
                               static_cast<int>(g_rejected));
        }
        }  // !libraryEmpty
            FUCK::PopID();
        }  // looksTab

        const bool presetsTab = g_looksTab == kTabPresets;
        if (presetsTab) {
            FUCK::PushID("looks_presets");
        const bool faceUsable = OverlayApi::Available();
        if (!faceUsable) {
            OS::ui::TextDisabledWrapped("$MFR_Looks_FaceOffTip"_T);
        } else {
            FUCK::SetNextItemWidth(std::max(
                OS::ui::FontSize() * 5.0f,
                FUCK::GetContentRegionAvail().x -
                    FUCK::CalcTextSize("$MFR_Looks_ExportHead"_T).x -
                    OS::ui::FramePadding().x * 4.0f - OS::ui::ItemSpacing().x));
            FUCK::InputText("##export_head_name", &g_exportName);
            FUCK::SameLine();
            const auto normalized =
                PresetBrowse::NormalizeExportName(g_exportName);
            const bool exporting = ProfileCapture::ExportPending();
            if (g_wasExporting && !exporting) {
                RescanPresets();
            }
            g_wasExporting = exporting;
            const auto exp       = OS::ui::Button(
                "$MFR_Looks_ExportHead"_T,
                normalized.empty() || exporting || !player);
            if (exp.clicked && !normalized.empty() && !exporting && player) {
                ProfileCapture::ExportHeadTrio(normalized);
                g_exportName.clear();
            }
            if (exp.hovered) {
                FUCK::SetTooltip(exporting          ? "$MFR_Looks_ExportPendingTip"_T
                                 : normalized.empty() ? "$MFR_Looks_ExportNameHint"_T
                                                      : "$MFR_Looks_ExportHeadTip"_T);
            }
            FUCK::Separator();

            const float presetListH =
                std::max(OS::ui::FontSize() * 5.0f,
                         FUCK::GetContentRegionAvail().y);
            const float presetListW =
                std::max(OS::ui::FontSize() * 10.0f,
                         FUCK::GetContentRegionAvail().x * 0.56f);
            std::size_t   shownTotal = 0;
            const auto drawGroup =
                [&](const char* a_label,
                    const std::vector<PresetBrowse::Entry>& a_rows,
                    ProfileCodec::FaceFolder a_folder) {
                    std::size_t shown = 0;
                    for (const auto& row : a_rows) {
                        if (MatchesFilter(row.stem, g_presetFilter)) {
                            ++shown;
                        }
                    }
                    shownTotal += shown;
                    const std::string heading =
                        std::string(a_label) + "###looks_preset_grp_" +
                        std::to_string(static_cast<int>(a_folder));
                    // Shut to begin with, so both lists' headings show, but open while searching, so the matches can be seen
                    if (!g_presetFilter.empty()) {
                        FUCK::SetNextItemOpen(true);
                    }
                    if (!FUCK::StickyHeader(heading.c_str(), nullptr, static_cast<int>(shown), 0)) {
                        return;
                    }
                    FUCK::PushID(static_cast<int>(a_folder));
                    int rowId = 0;
                    for (const auto& row : a_rows) {
                        if (!MatchesFilter(row.stem, g_presetFilter)) {
                            continue;
                        }
                        FUCK::PushID(rowId++);
                        const bool selected =
                            row.stem == g_presetSelected &&
                            a_folder == g_presetSelectedFolder;
                        if (FUCK::Selectable(row.stem.c_str(), selected)) {
                            g_presetSelected       = row.stem;
                            g_presetSelectedFolder = a_folder;
                            RefreshFacts();
                        }
                        FUCK::PopID();
                    }
                    FUCK::PopID();
                    if (a_rows.empty()) {
                        FUCK::TextDisabled("%s", "$MFR_Looks_PresetsEmpty"_T);
                    }
                };
            if (const auto drawPresets = RaceMenuEnhancer::DrawPresets()) {
                // The presets as RaceMenu Enhancer's cards, with Fitting Room's exported heads in their own list under them
                FUCK::BeginChild("preset_list_cards", ImVec2(presetListW, presetListH), false,
                                 ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                const float exportedH = g_exportedRows.empty()
                                            ? 0.0f
                                            : std::min(presetListH * 0.3f,
                                                       FUCK::GetFrameHeightWithSpacing() *
                                                           (2.0f + static_cast<float>(g_exportedRows.size())));
                const bool presetPicked = g_presetSelectedFolder == ProfileCodec::FaceFolder::kPresets;
                drawPresets(std::max(OS::ui::FontSize() * 5.0f, FUCK::GetContentRegionAvail().y - exportedH),
                            &RaceMenuEnhancer::OnPick, &RaceMenuEnhancer::OnLoad,
                            presetPicked ? g_presetSelected.c_str() : nullptr);
                if (!g_exportedRows.empty()) {
                    FUCK::BeginStickyList("preset_list_exported", ImVec2(0.0f, 0.0f), true);
                    drawGroup("$MFR_Looks_PresetsGroupExported"_T, g_exportedRows,
                              ProfileCodec::FaceFolder::kExported);
                    FUCK::EndStickyList();
                }
                FUCK::EndChild();
            } else {
                // A sticky list, so each group's header stays in view with its count as its rows scroll
                FUCK::BeginStickyList("preset_list", ImVec2(presetListW, presetListH), true);
                {
                    const bool worthFiltering =
                        g_presetRows.size() + g_exportedRows.size() >
                            kFilterFromRows ||
                        !g_presetFilter.empty();
                    if (worthFiltering) {
                        DrawFilterRow("##preset_filter", g_presetFilter,
                                      "$MFR_Looks_PresetSearch");
                        FUCK::Separator();
                    }
                    drawGroup("$MFR_Looks_PresetsGroupPresets"_T, g_presetRows,
                              ProfileCodec::FaceFolder::kPresets);
                    FUCK::Spacing();
                    drawGroup("$MFR_Looks_PresetsGroupExported"_T, g_exportedRows,
                              ProfileCodec::FaceFolder::kExported);
                    if (shownTotal == 0 && !g_presetFilter.empty()) {
                        FUCK::TextDisabled("%s", "$MFR_Looks_NoMatch"_T);
                    }
                }
                FUCK::EndStickyList();
            }  // the list, without RaceMenu Enhancer
            FUCK::SameLine();

            FUCK::BeginChild("preset_side", ImVec2(0.0f, presetListH), true,
                             ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse);
            {
                const bool havePick = !g_presetSelected.empty();

                const float footerH = g_presetFooter.Height();
                const float factsH =
                    std::max(OS::ui::FontSize(),
                             FUCK::GetContentRegionAvail().y - footerH);
                FUCK::BeginChild("preset_facts", ImVec2(0.0f, factsH), false);
                if (!havePick) {
                    EditorNotice::DrawCentred({ "$MFR_Looks_PresetPickPrompt"_T });
                } else {
                    FUCK::TextUnformatted(g_presetSelected.c_str());
                    FUCK::TextDisabled(
                        "%s", g_facts.exported
                                  ? "$MFR_Looks_PresetsGroupExported"_T
                                  : "$MFR_Looks_PresetsGroupPresets"_T);
                    FUCK::Spacing();
                    if (g_facts.known) {
                        if (!g_facts.saved.empty()) {
                            FUCK::TextDisabled(
                                "%s", OS::ui::FormatF("$MFR_Looks_PresetSaved"_T,
                                                      g_facts.saved.c_str())
                                          .c_str());
                        }
                        if (g_facts.bytes > 0) {
                            FUCK::TextDisabled(
                                "%s",
                                OS::ui::FormatF(
                                    "$MFR_Looks_PresetSize"_T,
                                    static_cast<double>(g_facts.bytes) / 1024.0)
                                    .c_str());
                        }
                        if (g_facts.binaryOnly) {
                            FUCK::TextDisabled("%s",
                                               "$MFR_Looks_PresetBinary"_T);
                        }
                        if (g_facts.exported &&
                            (!g_facts.meshPresent || !g_facts.tintPresent)) {
                            FUCK::Spacing();
                            if (!g_facts.meshPresent) {
                                FUCK::TextDisabled("%s",
                                                   "$MFR_Looks_PresetNoMesh"_T);
                            }
                            if (!g_facts.tintPresent) {
                                FUCK::TextDisabled("%s",
                                                   "$MFR_Looks_PresetNoTint"_T);
                            }
                        }

                        FUCK::Spacing();
                        if (!g_facts.needsRead) {
                            OS::ui::TextDisabledWrapped(
                                "$MFR_Looks_PresetNeedsUnknown"_T);
                        } else {
                            OS::ui::TextDisabledWrapped(
                                OS::ui::FormatF("$MFR_Looks_PresetNeeds"_T,
                                                JoinCapped(g_facts.needs).c_str())
                                    .c_str());
                            if (!g_facts.missing.empty()) {
                                OS::ui::TextDisabledWrapped(
                                    OS::ui::FormatF(
                                        "$MFR_Looks_PresetMissingMods"_T,
                                        JoinCapped(g_facts.missing).c_str())
                                        .c_str());
                            }
                        }
                        DrawPresetDetail();
                    } else {
                        FUCK::TextDisabled("%s", "$MFR_Looks_PresetUnreadable"_T);
                    }
                }
                FUCK::EndChild();
                FUCK::Separator();

                const bool saving = g_undoSaving != nullptr;
                const auto load = OS::ui::Button(
                    "$MFR_Looks_PresetLoad"_T, !havePick || !player || saving);
                if (load.clicked && havePick && player && !saving) {
                    LoadPreset(player, g_presetSelected, g_presetSelectedFolder);
                }
                if (load.hovered) {
                    FUCK::SetTooltip(havePick ? "$MFR_Looks_PresetLoadTip"_T
                                              : "$MFR_Looks_PresetPickTip"_T);
                }
                FUCK::SameLine();
                const auto restore = OS::ui::Button("$MFR_Looks_PresetRestore"_T, !g_undoHeld || !player || saving);
                if (restore.clicked && g_undoHeld && player && !saving) {
                    // The face file, with the makeup read beside it, so the apply paints the body with the skin tone it had too
                    auto profile = g_undoBlocks ? *g_undoBlocks : ProfileCodec::Profile{};
                    profile.name = ProfileCapture::kUndoFace;
                    profile.face = ProfileCodec::FaceBlock{ ProfileCapture::kUndoFace, ProfileCodec::FaceSource::kReferenced, 0,
                                                            ProfileCodec::FaceFolder::kExported };
                    ProfilePlan::Participation boxes;
                    boxes.face = true;
                    ProfileApply::Apply(player, profile, boxes);
                    // Back as it was, so the next preset keeps this face afresh
                    g_undoHeld = false;
                }
                if (restore.hovered) {
                    FUCK::SetTooltip(g_undoHeld ? "$MFR_Looks_PresetRestoreTip"_T : "$MFR_Looks_PresetRestoreNoneTip"_T);
                }
                const bool nameTaken =
                    havePick && !ProfileStore::GetSingleton().NameAvailable(
                                    g_presetSelected);
                FUCK::SameLine();
                const auto keep = OS::ui::Button(
                    "$MFR_Looks_PresetSaveAsLook"_T,
                    !havePick || nameTaken || !player);
                if (keep.clicked && havePick && !nameTaken && player) {
                    auto profile =
                        ProfileCapture::SnapshotBlocks(player,
                                                       g_presetSelected);
                    profile.face = ProfileCodec::FaceBlock{
                        g_presetSelected, ProfileCodec::FaceSource::kReferenced,
                        0, g_presetSelectedFolder
                    };
                    std::string error;
                    if (ProfileStore::GetSingleton().Save(profile, error)) {
                        Refresh();
                        SelectRow(profile.name);
                    } else {
                        spdlog::warn(
                            "ProfilesUI: preset look '{}' not saved: {}",
                            profile.name, error);
                    }
                }
                if (keep.hovered) {
                    FUCK::SetTooltip(nameTaken
                                         ? "$MFR_Looks_PresetNameTakenTip"_T
                                     : havePick
                                         ? "$MFR_Looks_PresetSaveAsLookTip"_T
                                         : "$MFR_Looks_PresetPickTip"_T);
                }
            }
            g_presetFooter.Fit();
            FUCK::EndChild();
        }
            FUCK::PopID();
        }  // presetsTab

        if (g_requestMenu) {
            g_requestMenu = false;
            OS::ui::OpenContextMenu("look_row");
        }
        if (OS::ui::BeginContextMenu("look_row")) {
            if (OS::ui::ContextMenuItem("$MFR_Apply"_T)) {
                SelectRow(g_menuFor);
                auto& store = ProfileStore::GetSingleton();
                store.Load();
                if (const auto entry = store.Find(g_menuFor); entry && player) {
                    ProfileApply::Apply(player, entry->profile, g_boxes);
                    g_undoHeld = false;  // a look replaces the face, so there's no preset left to take back
                }
            }
            if (OS::ui::ContextMenuItem("$MFR_Looks_Rename"_T)) {
                SelectRow(g_menuFor);
                g_focusName = true;
            }
            if (OS::ui::ContextMenuItem("$MFR_Delete"_T)) {
                g_actionFor     = g_menuFor;
                g_requestDelete = true;
            }
            OS::ui::EndContextMenu();
        }

        if (g_requestDelete) {
            g_requestDelete = false;
            OS::ui::OpenModal("delete_look");
        }
        if (OS::ui::BeginModal("delete_look")) {
            const auto* victim = FindRow(g_actionFor);
            FUCK::Text(victim && victim->faceCaptured
                           ? "$MFR_Looks_DeleteConfirmFace"_T
                           : "$MFR_Looks_DeleteConfirm"_T,
                       g_actionFor.c_str());
            FUCK::Spacing();
            OS::ui::CentreTwoButtons("$MFR_Delete"_T, "$MFR_Cancel"_T);
            if (OS::ui::Button("$MFR_Delete"_T).clicked) {
                std::string error;
                std::string jslot;
                if (ProfileStore::GetSingleton().Delete(g_actionFor, error,
                                                        &jslot)) {
                    if (!jslot.empty()) {
                        DeleteCapturedJslot(jslot);
                    }
                } else {
                    spdlog::warn("ProfilesUI: delete of '{}' refused: {}",
                                 g_actionFor, error);
                }
                Refresh();
                FUCK::CloseCurrentPopup();
            }
            FUCK::SameLine();
            if (OS::ui::Button("$MFR_Cancel"_T).clicked) {
                FUCK::CloseCurrentPopup();
            }
            FUCK::EndPopup();
        }

        if (g_requestOverwrite) {
            g_requestOverwrite = false;
            OS::ui::OpenModal("overwrite_look");
        }
        if (OS::ui::BeginModal("overwrite_look")) {
            FUCK::Text("$MFR_Looks_OverwriteConfirm"_T, g_actionFor.c_str());
            FUCK::Spacing();
            OS::ui::CentreTwoButtons("$MFR_Looks_Save"_T, "$MFR_Cancel"_T);
            if (OS::ui::Button("$MFR_Looks_Save"_T).clicked) {
                if (player) {
                    BeginCapture(player, g_actionFor);
                }
                FUCK::CloseCurrentPopup();
            }
            FUCK::SameLine();
            if (OS::ui::Button("$MFR_Cancel"_T).clicked) {
                FUCK::CloseCurrentPopup();
            }
            FUCK::EndPopup();
        }
    }
}  // namespace OS::ProfilesUI
