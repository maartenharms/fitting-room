#include "PCH.h"

#include "SculptWitness.h"

#include "FaceGenFod.h"
#include "SculptCheck.h"
#include "Settings.h"

#include <json/json.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace OS::SculptWitness {
    namespace {
        // One look's sculpt, keyed by the chargen tri each entry names.
        struct Look {
            std::string name;
            std::unordered_map<std::string, std::vector<SculptCheck::Delta>> byHost;
        };

        struct Shot {
            const float*       source{ nullptr };
            std::vector<float> verts;
        };

        std::mutex                            g_lock;
        Look                                  g_now;
        Look                                  g_before;
        bool                                  g_afterLoad{ false };
        std::unordered_map<std::string, Shot> g_shots;

        std::string HostKey(std::string a_path) {
            for (auto& c : a_path) {
                c = c == '/' ? '\\'
                             : static_cast<char>(
                                   std::tolower(static_cast<unsigned char>(c)));
            }
            return a_path;
        }

        bool ReadLook(const std::string& a_name, const std::filesystem::path& a_file,
                      Look& a_out) {
            a_out = {};
            a_out.name = a_name;
            std::ifstream f(a_file, std::ios::binary);
            if (!f) {
                spdlog::debug("SculptWitness: '{}' could not be opened, so this "
                             "apply carries no sculpt verdict.",
                             a_file.string());
                return false;
            }
            Json::Value             root;
            Json::CharReaderBuilder b;
            std::string             errs;
            if (!Json::parseFromStream(b, f, &root, &errs) || !root.isObject()) {
                spdlog::debug("SculptWitness: '{}' did not parse ({}).",
                             a_file.string(), errs);
                return false;
            }
            const auto&  morphs  = root["morphs"];
            const double divisor = morphs["sculptDivisor"].isNumeric()
                                       ? morphs["sculptDivisor"].asDouble()
                                       : 10000.0;
            if (!(divisor > 0.0)) {
                return false;
            }
            std::size_t entries = 0;
            for (const auto& part : morphs["sculpt"]) {
                if (!part.isObject() || !part["host"].isString() ||
                    !part["data"].isArray()) {
                    continue;
                }
                std::vector<SculptCheck::Delta> deltas;
                deltas.reserve(part["data"].size());
                for (const auto& row : part["data"]) {
                    if (!row.isArray() || row.size() < 4 || !row[0].isNumeric()) {
                        continue;
                    }
                    deltas.push_back({ row[0].asUInt(),
                                       static_cast<float>(row[1].asDouble() / divisor),
                                       static_cast<float>(row[2].asDouble() / divisor),
                                       static_cast<float>(row[3].asDouble() / divisor) });
                }
                entries += deltas.size();
                a_out.byHost.insert_or_assign(HostKey(part["host"].asString()),
                                              std::move(deltas));
            }
            spdlog::debug("SculptWitness: look '{}' carries a sculpt for {} tri(s), "
                         "{} vertex entr{}, divisor {:.0f}.",
                         a_name, a_out.byHost.size(), entries,
                         entries == 1 ? "y" : "ies", divisor);
            return true;
        }

        std::unordered_map<std::string, std::string> TriByPart(RE::TESNPC* a_base) {
            std::unordered_map<std::string, std::string> out;
            if (!a_base) {
                return out;
            }
            const auto note = [&out](RE::BGSHeadPart* a_part) {
                const char* const edid = a_part ? a_part->GetFormEditorID() : nullptr;
                if (!edid || !*edid) {
                    return;
                }
                const auto& tri =
                    a_part->morphs[RE::BGSHeadPart::MorphIndices::kChargenMorph];
                if (!tri.model.empty()) {
                    out.insert_or_assign(edid, HostKey(tri.model.c_str()));
                }
            };
            for (std::int32_t i = 0; i < a_base->numHeadParts; ++i) {
                auto* const part = a_base->headParts[i];
                note(part);
                if (part) {
                    for (auto* const extra : part->extraParts) {
                        note(extra);
                    }
                }
            }
            return out;
        }

        std::string Verdict(const Look& a_look, const std::string& a_tri,
                            const Shot& a_shot, const float* a_live,
                            std::uint32_t a_count) {
            const auto it = a_look.byHost.find(a_tri);
            if (it == a_look.byHost.end()) {
                return "no sculpt for this tri";
            }
            const auto r = SculptCheck::Classify(a_shot.verts.data(), a_live,
                                                 a_count, it->second);
            return fmt::format("{} (k={:.3f} left={:.3f} over {} of {} entries)",
                               SculptCheck::Label(r.verdict), r.k, r.residual,
                               r.used, it->second.size());
        }
    }  // namespace

    void Expect(const std::string& a_jslot, const std::filesystem::path& a_file) {
        Look read;
        ReadLook(a_jslot, a_file, read);
        std::scoped_lock lock(g_lock);
        if (g_now.name != read.name) {
            g_before = std::move(g_now);
        }
        g_now       = std::move(read);
        g_afterLoad = false;
    }

    void ExpectAfterLoad(const std::string& a_jslot) {
        namespace fs = std::filesystem;
        fs::path file = fs::path("Data/SKSE/Plugins/CharGen/Exported") /
                        (a_jslot + ".jslot");
        std::error_code ec;
        if (!fs::exists(file, ec)) {
            file = fs::path("Data/SKSE/Plugins/CharGen/Presets") /
                   (a_jslot + ".jslot");
        }
        Look read;
        if (!ReadLook(a_jslot, file, read)) {
            return;
        }
        spdlog::debug("SculptWitness: this save wears look '{}', so the loaded "
                     "head is judged against it once RaceMenu has laid its "
                     "morphs on.",
                     a_jslot);
        std::scoped_lock lock(g_lock);
        g_now       = std::move(read);
        g_afterLoad = true;
    }

    void NoteLoadBoundary() {
        std::scoped_lock lock(g_lock);
        if (!g_now.name.empty()) {
            g_before = std::move(g_now);
        }
        g_now       = {};
        g_afterLoad = false;
    }

    void Snapshot(RE::NiNode* a_faceNode) {
        if (!a_faceNode) {
            return;
        }
        std::scoped_lock lock(g_lock);
        g_shots.clear();
        for (const auto& child : a_faceNode->GetChildren()) {
            auto* const geom = child ? child->AsGeometry() : nullptr;
            if (!geom || geom->name.empty() ||
                geom->GetType().get() != RE::BSGeometry::Type::kDynamicTriShape) {
                continue;
            }
            auto* const ds    = static_cast<RE::BSDynamicTriShape*>(geom);
            const auto  verts = ds->GetTrishapeRuntimeData().vertexCount;
            const auto  fod =
                OS::FaceGen::ResolveFod(geom, static_cast<std::uint16_t>(verts));
            if (!fod) {
                continue;
            }
            Shot shot;
            shot.source = fod.verts;
            shot.verts.assign(fod.verts,
                              fod.verts + static_cast<std::size_t>(fod.count) *
                                              OS::FaceGen::kFodFloatsPerVertex);
            g_shots.insert_or_assign(geom->name.c_str(), std::move(shot));
        }
    }

    namespace {
        struct Part {
            std::string          name;
            std::string          tri;
            RE::BSGeometry*      geom{ nullptr };
            OS::FaceGen::FodView fod;
            const Shot*          shot{ nullptr };
            SculptCheck::Reading reading;
        };

        std::unordered_map<std::string, double> g_restoredSum;

        double SumOf(const std::vector<float>& a_verts) {
            double sum = 0.0;
            for (const float f : a_verts) {
                sum += f;
            }
            return sum;
        }

        bool Restore(Part& a_part, const std::vector<SculptCheck::Delta>& a_sculpt) {
            auto* const ds = static_cast<RE::BSDynamicTriShape*>(a_part.geom);
            // The accumulator first: the morph pipeline rebuilds the drawn
            // vertices from it, so this is the write that lasts.
            const auto landed = SculptCheck::Add(a_part.fod.verts, a_part.fod.count,
                                                 OS::FaceGen::kFodFloatsPerVertex,
                                                 a_sculpt);
            auto& dd = ds->GetDynamicTrishapeRuntimeData();
            const auto verts = ds->GetTrishapeRuntimeData().vertexCount;
            if (dd.dynamicData && verts == a_part.fod.count &&
                dd.dataSize >= verts * sizeof(OS::FaceGen::DynVertex)) {
                RE::BSSpinLockGuard guard(dd.lock);
                SculptCheck::Add(static_cast<float*>(dd.dynamicData), verts, 4,
                                 a_sculpt);
            }
            std::vector<float> after(
                a_part.fod.verts,
                a_part.fod.verts + static_cast<std::size_t>(a_part.fod.count) *
                                       OS::FaceGen::kFodFloatsPerVertex);
            g_restoredSum.insert_or_assign(a_part.name, SumOf(after));
            return landed > 0;
        }
    }  // namespace

    void Report(const char* a_where, bool a_quiet) {
        auto* const pc       = RE::PlayerCharacter::GetSingleton();
        auto* const faceNode = pc ? pc->GetFaceNodeSkinned() : nullptr;
        if (!faceNode) {
            return;
        }
        std::scoped_lock lock(g_lock);
        if (g_now.name.empty() || g_shots.empty()) {
            return;
        }
        const auto        tris = TriByPart(pc->GetActorBase());
        std::vector<Part> parts;
        RE::BSVisit::TraverseScenegraphGeometries(
            faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                if (!a_geom || a_geom->name.empty() ||
                    a_geom->GetType().get() !=
                        RE::BSGeometry::Type::kDynamicTriShape) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const std::string name = a_geom->name.c_str();
                const auto        shot = g_shots.find(name);
                const auto        tri  = tris.find(name);
                if (shot == g_shots.end() || tri == tris.end()) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                if (!g_now.byHost.contains(tri->second) &&
                    !g_before.byHost.contains(tri->second)) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto* const ds    = static_cast<RE::BSDynamicTriShape*>(a_geom);
                const auto  verts = ds->GetTrishapeRuntimeData().vertexCount;
                const auto  fod   = OS::FaceGen::ResolveFod(
                    a_geom, static_cast<std::uint16_t>(verts));
                if (!fod || fod.verts != shot->second.source ||
                    static_cast<std::size_t>(fod.count) *
                            OS::FaceGen::kFodFloatsPerVertex !=
                        shot->second.verts.size()) {
                    if (!a_quiet) {
                        spdlog::debug("SculptWitness[{}]: '{}' was rebuilt since "
                                     "the sliders-only reading, so it carries no "
                                     "verdict.",
                                     a_where, name);
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                if (!a_quiet) {
                spdlog::debug(
                    "SculptWitness[{}]: '{}' sculpt applied {} for look '{}'; "
                    "previous look '{}': {}.",
                    a_where, name,
                    Verdict(g_now, tri->second, shot->second, fod.verts, fod.count),
                    g_now.name, g_before.name.empty() ? "-" : g_before.name,
                    g_before.name.empty()
                        ? std::string{ "-" }
                        : Verdict(g_before, tri->second, shot->second, fod.verts,
                                  fod.count));
                }
                if (const auto own = g_now.byHost.find(tri->second);
                    own != g_now.byHost.end()) {
                    Part part;
                    part.name    = name;
                    part.tri     = tri->second;
                    part.geom    = a_geom;
                    part.fod     = fod;
                    part.shot    = &shot->second;
                    part.reading = SculptCheck::Classify(
                        shot->second.verts.data(), fod.verts, fod.count, own->second);
                    parts.push_back(std::move(part));
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });

        std::vector<SculptCheck::Reading> readings;
        readings.reserve(parts.size());
        for (const auto& p : parts) {
            readings.push_back(p.reading);
        }
        const auto decision = SculptCheck::Decide(readings, g_afterLoad);
        if (decision != SculptCheck::Decision::kAbsent) {
            double moved = 0.0;
            for (const auto& r : readings) {
                moved += r.moved;
            }
            if (decision == SculptCheck::Decision::kNoVerdict && !parts.empty() &&
                !a_quiet && moved >= SculptCheck::kMovedEnergy) {
                spdlog::info("SculptWitness[{}]: no clean part could say whether "
                             "look '{}' kept its sculpt, so the head is left as "
                             "skee built it.",
                             a_where, g_now.name);
            }
            return;
        }
        if (!OS::Settings::GetSingleton().restoreLostSculpt) {
            spdlog::info("SculptWitness[{}]: look '{}' lost its sculpt and "
                         "[Compat] bRestoreLostSculpt is off, so it stays lost.",
                         a_where, g_now.name);
            return;
        }
        if (auto* const ui = RE::UI::GetSingleton();
            ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            spdlog::info(
                "SculptWitness[{}]: look '{}' lost its sculpt with the character editor open, so it's left to "
                "RaceMenu",
                         a_where, g_now.name);
            return;
        }
        for (const auto& p : parts) {
            const auto it = g_restoredSum.find(p.name);
            if (it != g_restoredSum.end() &&
                std::fabs(it->second - SumOf(p.shot->verts)) < 1.0e-3) {
                spdlog::info("SculptWitness[{}]: '{}' came through the engine's "
                             "pass still wearing the sculpt FR laid on it, so "
                             "nothing is added.",
                             a_where, p.name);
                return;
            }
        }
        std::string restored;
        for (auto& p : parts) {
            // A part that reads its own sculpt cleanly already wears it, and a
            // second one on top is a double however faint the part.
            if (p.reading.verdict == SculptCheck::Verdict::kOnce &&
                p.reading.residual <= SculptCheck::kCleanResidual) {
                continue;
            }
            const auto& sculpt = g_now.byHost.find(p.tri)->second;
            if (!Restore(p, sculpt)) {
                continue;
            }
            const auto again = SculptCheck::Classify(p.shot->verts.data(),
                                                     p.fod.verts, p.fod.count, sculpt);
            restored += fmt::format("{}'{}' k {:.3f} -> {:.3f}",
                                    restored.empty() ? "" : ", ", p.name,
                                    p.reading.k, again.k);
        }
        spdlog::info("SculptWitness[{}]: look '{}' lost its sculpt{}, so Fitting "
                     "Room laid it on: {}.",
                     a_where, g_now.name,
                     g_afterLoad ? " in the save it was loaded from" : "",
                     restored.empty() ? "nothing landed" : restored);
    }

    void ArmAfterLoadChecks() {
        // A newer load's ladder takes over from an older one still running
        static std::atomic<std::uint32_t> s_epoch{ 0 };
        const std::uint32_t               epoch = s_epoch.fetch_add(1, std::memory_order_acq_rel) + 1;
        std::thread([epoch] {
            static constexpr int kAtMs[] = { 200,  400,  600,  800,  1000, 1300,  1600,  2000,  2500, 3000,
                                             4000, 5000, 6000, 7000, 8000, 9000, 10000, 12000, 15000 };
            int elapsed = 0;
            for (const int at : kAtMs) {
                std::this_thread::sleep_for(std::chrono::milliseconds(at - elapsed));
                elapsed = at;
                if (s_epoch.load(std::memory_order_acquire) != epoch) {
                    return;
                }
                if (auto* const task = SKSE::GetTaskInterface()) {
                    task->AddTask([at] {
                        char note[24];
                        std::snprintf(note, sizeof(note), "after load +%dms", at);
                        Report(note, true);
                    });
                }
            }
        }).detach();
    }
}  // namespace OS::SculptWitness
