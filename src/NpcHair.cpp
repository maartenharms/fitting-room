#include "NpcHair.h"

#include "NpcHairNames.h"  // OwnRootName: the one prefix the dye walk reads back
#include "OutfitDye.h"     // QueueRepaint: a re-attached style gets its ornament colour back

#include "FsmpXmlOverrides.h"  // SwapIfMapped: wig xmls that hold the body's bones

#include "BuildChannel.h"

#include "FaceGenFod.h"  // DynVertex + the FOD reader, shared with SculptWitness
#include "FsmpBridge.h"
#include "HairColor.h"
#include "HeadPart.h"  // Kind, SlotOf and KindName: which of her pieces to cull
#include "JsonCodec.h"
#include "NpcHairPlan.h"
#include "Settings.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace OS::NpcHair {
    namespace {
        using AttachHeadPart_t   = void (*)(RE::BSFaceGenManager*, RE::NiNode*,
                                          RE::BGSHeadPart*, RE::TESNPC*, bool);
        using UpdateFaceModels_t = void (*)(RE::NiAVObject*);
        using ApplyFaceGenData_t = void (*)(RE::BSFaceGenManager*, RE::NiNode*,
                                            RE::BGSHeadPart*, RE::TESNPC*);

        using Kind = HeadPart::Kind;
        using Slot = std::uint64_t;

        [[nodiscard]] constexpr Slot SlotKey(RE::FormID a_id, Kind a_kind) {
            return (static_cast<Slot>(a_id) << 8) | static_cast<Slot>(a_kind);
        }
        [[nodiscard]] constexpr RE::FormID SlotId(Slot a_slot) {
            return static_cast<RE::FormID>(a_slot >> 8);
        }
        [[nodiscard]] constexpr Kind SlotKind(Slot a_slot) {
            return static_cast<Kind>(a_slot & 0xFFu);
        }

        inline constexpr Kind kKinds[] = { Kind::kHair, Kind::kFacialHair };

        [[nodiscard]] std::optional<Kind> KindOfPart(const RE::BGSHeadPart* a_part) {
            if (!a_part) {
                return std::nullopt;
            }
            for (const auto kind : kKinds) {
                if (a_part->type.underlying() == HeadPart::SlotOf(kind)) {
                    return kind;
                }
            }
            return std::nullopt;
        }

        [[nodiscard]] RE::BGSHeadPart::HeadPartType EngineTypeOf(Kind a_kind) {
            return static_cast<RE::BGSHeadPart::HeadPartType>(HeadPart::SlotOf(a_kind));
        }

        [[nodiscard]] const char* KindWord(Kind a_kind) {
            return a_kind == Kind::kFacialHair ? "facial hair" : "hair";
        }

        struct StrippedFmd {
            std::string                    geomName;
            RE::NiPointer<RE::NiExtraData> data;
        };

        struct Applied {
            RE::BGSHeadPart*         part{ nullptr };
            std::vector<std::string> hidden;    // her own pieces, culled
            std::vector<std::string> attached;  // ours, added
            bool                     smp{ false };  // admitted via kAdmitSmp
            // The style's FMD blocks, held off the geometries for the attach lifetime (StripFmd's shield)
            std::vector<StrippedFmd> fmd;
        };

        std::mutex                        g_lock;
        std::unordered_map<Slot, Applied> g_applied;  // keyed by SlotKey

        std::atomic<bool>                 g_everApplied{ false };
        std::atomic<bool>                 g_buildReassertQueued{ false };

        std::unordered_map<Slot, RE::BGSHeadPart*> g_pending;  // keyed by SlotKey

        struct SmpPendingCheck {
            RE::FormID               styleFormID{ 0 };
            std::string              edid;        // for the check's log lines
            std::vector<std::string> geomNames;   // what landed, what to measure
            RE::ActorHandle                       handle;
            std::chrono::steady_clock::time_point writtenAt{};
            bool queuedTick{ false };  // an aged one-shot is already queued
            std::uint32_t                         looks{ 0 };
            std::chrono::steady_clock::time_point firstArmedAt{};
        };
        std::unordered_map<Slot, SmpPendingCheck> g_smpPendingCheck;

        struct SettleWatch {
            RE::ActorHandle                       handle;
            std::chrono::steady_clock::time_point armedAt{};   // generation token
            std::size_t                           stage{ 0 };  // next delay index
            bool                                  queued{ false };
        };
        std::unordered_map<RE::FormID, SettleWatch> g_settle;
        // Mirrors g_settle.empty() so the ticker's IsOpen stays a lock-free
        // data query, per the card window's contract.
        std::atomic<bool> g_settlePending{ false };

        inline constexpr std::array<std::chrono::milliseconds, 3> kSettleDelays{
            std::chrono::milliseconds{ 750 },   // the 16:31:31.817 comeback was +745 ms
            std::chrono::milliseconds{ 2000 },
            std::chrono::milliseconds{ 5000 },  // RaceMenu's own post-load pass is ~3 s
        };

        using NpcHairPlan::kMaxHeadPartBones;

        std::unordered_set<RE::FormID> g_unsupported;

        std::unordered_set<RE::FormID> g_unsupportedSession;

        std::unordered_set<RE::FormID> g_unsupportedFsmpAbsent;

        std::vector<StyleRefKey> g_unsupportedKeys;

        std::unordered_set<RE::FormID> g_smpMeasuredCapable;

        const auto kUnsupportedPath = BuildChannel::DataPath("unsupported-hair.json");

        void SaveUnsupportedLocked() {
            Json::Value root = JsonCodec::UnsupportedHairToJson(g_unsupportedKeys);
            std::error_code   ec;
            const std::string tmp = kUnsupportedPath.string() + ".tmp";
            std::filesystem::create_directories(
                std::filesystem::path(kUnsupportedPath).parent_path(), ec);
            {
                std::ofstream out(tmp, std::ios::trunc);
                if (!out) {
                    spdlog::warn("NpcHair: cannot write {}.", tmp);
                    return;
                }
                out << root;
            }
            std::filesystem::rename(tmp, kUnsupportedPath, ec);
            if (ec) {
                std::filesystem::copy_file(
                    tmp, kUnsupportedPath,
                    std::filesystem::copy_options::overwrite_existing, ec);
                std::filesystem::remove(tmp, ec);
            }
        }

        void MarkUnsupportedLocked(RE::BGSHeadPart* a_part) {
            if (!g_unsupported.insert(a_part->GetFormID()).second) {
                return;  // already known, nothing new to persist
            }
            auto* const file = a_part->GetFile(0);
            if (!file) {
                return;
            }
            StyleRefKey key{ std::string(file->GetFilename()),
                             a_part->GetLocalFormID() };
            for (const auto& k : g_unsupportedKeys) {
                if (k == key) {
                    return;  // already on disk (loaded this session)
                }
            }
            g_unsupportedKeys.push_back(std::move(key));
            SaveUnsupportedLocked();
        }

        // A decline that must not outlive its cause
        void MarkUnsupportedSessionLocked(RE::BGSHeadPart* a_part, bool a_fsmpAbsent) {
            const auto id       = a_part->GetFormID();
            const bool wasKnown = g_unsupported.find(id) != g_unsupported.end();
            g_unsupported.insert(id);
            g_unsupportedSession.insert(id);
            if (a_fsmpAbsent && !wasKnown) {
                g_unsupportedFsmpAbsent.insert(id);
            }
        }

        void CollectPartNames(RE::BGSHeadPart* a_part, std::vector<std::string>& a_out) {
            if (!a_part) {
                return;
            }
            if (const char* id = a_part->GetFormEditorID(); id && *id) {
                a_out.emplace_back(id);
            }
            for (auto* const ep : a_part->extraParts) {
                if (!ep) {
                    continue;
                }
                if (const char* id = ep->GetFormEditorID(); id && *id) {
                    a_out.emplace_back(id);
                }
            }
        }

        constexpr std::string_view kOwnPrefix = NpcHairNames::kOwnPrefix;

        [[nodiscard]] bool VisibleByName(RE::NiAVObject* a_root, const std::string& a_name) {
            if (!a_root || a_name.empty()) {
                return false;
            }
            const RE::BSFixedString name{ a_name.c_str() };
            auto* const             obj = a_root->GetObjectByName(name);
            return obj && !obj->GetFlags().all(RE::NiAVObject::Flag::kHidden);
        }

        bool SetHiddenByName(RE::NiAVObject* a_root, const std::string& a_name, bool a_hide) {
            if (!a_root || a_name.empty()) {
                return false;
            }
            const RE::BSFixedString name{ a_name.c_str() };
            auto* const             obj = a_root->GetObjectByName(name);
            if (!obj) {
                return false;
            }
            if (a_hide) {
                obj->GetFlags().set(RE::NiAVObject::Flag::kHidden);
            } else {
                obj->GetFlags().reset(RE::NiAVObject::Flag::kHidden);
            }
            return true;
        }

        struct BindingReading {
            std::uint32_t maxBones{ 0 };
            std::uint32_t unbound{ 0 };
            std::string   worstGeom;
            std::string   unboundGeom;
            std::string   firstUnboundBone;
            bool          partDefect{ false };
            std::string   partGeom;
            std::uint32_t partMapLen{ 0 };
            std::uint32_t partSkinBones{ 0 };
            struct GeomBinding {
                std::string   name;
                std::uint32_t bones{ 0 };
                std::uint32_t unbound{ 0 };
            };
            std::vector<GeomBinding> perGeom;
        };

        BindingReading MeasureBinding(RE::NiAVObject* a_faceNode, RE::NiNode* a_skeleton,
                                      const std::vector<std::string>& a_names) {
            BindingReading r;
            for (const auto& n : a_names) {
                const RE::BSFixedString nm{ n.c_str() };
                auto* const             obj = a_faceNode->GetObjectByName(nm);
                if (!obj) {
                    continue;
                }
                RE::BSVisit::TraverseScenegraphGeometries(
                    obj, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                        auto* const skin = a_geom->GetGeometryRuntimeData().skinInstance.get();
                        auto* const sd   = skin ? skin->skinData.get() : nullptr;
                        if (!sd) {
                            return RE::BSVisit::BSVisitControl::kContinue;
                        }
                        if (sd->bones > r.maxBones) {
                            r.maxBones  = sd->bones;
                            r.worstGeom = a_geom->name.c_str();
                        }
                        r.perGeom.push_back({ a_geom->name.empty() ? "(unnamed)"
                                                                   : a_geom->name.c_str(),
                                              sd->bones, 0 });
                        if (!r.partDefect) {
                            if (auto* const sp = skin->skinPartition.get();
                                sp && sp->numPartitions >= 1 && sp->partitions.data()) {
                                std::uint32_t maxEntry = 0;
                                const auto&   p0       = sp->partitions[0];
                                for (std::uint16_t i = 0; i < p0.numBones; ++i) {
                                    if (p0.bones && p0.bones[i] > maxEntry) {
                                        maxEntry = p0.bones[i];
                                    }
                                }
                                if (NpcHairPlan::JudgePartition(
                                        sp->numPartitions, p0.numBones, maxEntry,
                                        sd->bones)) {
                                    r.partDefect    = true;
                                    r.partGeom      = a_geom->name.c_str();
                                    r.partMapLen    = p0.numBones;
                                    r.partSkinBones = sd->bones;
                                }
                            }
                        }
                        if (!skin->bones || !a_skeleton) {
                            return RE::BSVisit::BSVisitControl::kContinue;
                        }
                        for (std::uint32_t i = 0; i < sd->bones; ++i) {
                            auto* const bone = skin->bones[i];
                            if (!bone) {
                                continue;
                            }
                            if (!a_skeleton->GetObjectByName(bone->name)) {
                                ++r.unbound;
                                if (!r.perGeom.empty()) {
                                    ++r.perGeom.back().unbound;
                                }
                                if (r.firstUnboundBone.empty()) {
                                    r.firstUnboundBone = bone->name.c_str();
                                    r.unboundGeom      = a_geom->name.c_str();
                                }
                            }
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
            }
            return r;
        }

        struct SmpReading {
            bool        capable{ false };
            std::string xml;
            std::string geomName;   // geometry that carried it
            std::vector<std::string> capableGeoms;
            std::vector<std::string> fmdGeoms;
            std::size_t fmdDirectChildren{ 0 };
        };

        SmpReading MeasureSmp(RE::NiAVObject* a_faceNode,
                              const std::vector<std::string>& a_names) {
            SmpReading r;
            static const RE::BSFixedString fmdKey{ "FMD" };
            for (const auto& n : a_names) {
                const RE::BSFixedString nm{ n.c_str() };
                auto* const             obj = a_faceNode->GetObjectByName(nm);
                if (!obj) {
                    continue;
                }
                RE::BSVisit::TraverseScenegraphGeometries(
                    obj, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                        auto* const fmd = static_cast<RE::BSFaceGenModelExtraData*>(
                            a_geom->GetExtraData(fmdKey));
                        if (!fmd || !fmd->m_model) {
                            return RE::BSVisit::BSVisitControl::kContinue;
                        }
                        const auto* const model =
                            reinterpret_cast<const std::byte*>(fmd->m_model);
                        std::uintptr_t entry = 0;
                        std::memcpy(&entry, model + 0x10, sizeof(entry));
                        if (entry < 0x10000 || entry > 0x7FFFFFFFFFFFULL) {
                            return RE::BSVisit::BSVisitControl::kContinue;
                        }
                        std::uintptr_t rootAddr = 0;
                        std::memcpy(&rootAddr,
                                    reinterpret_cast<const std::byte*>(entry) + 0x08,
                                    sizeof(rootAddr));
                        if (rootAddr < 0x10000 || rootAddr > 0x7FFFFFFFFFFFULL) {
                            return RE::BSVisit::BSVisitControl::kContinue;
                        }
                        auto* const root =
                            reinterpret_cast<RE::NiAVObject*>(rootAddr);
                        r.fmdGeoms.emplace_back(a_geom->name.c_str());
                        if (a_geom->parent == a_faceNode && a_geom->AsTriShape()) {
                            ++r.fmdDirectChildren;
                        }
                        auto* const node = root->AsNode();
                        if (!node) {
                            return RE::BSVisit::BSVisitControl::kContinue;
                        }
                        const auto count = node->GetExtraDataSize();
                        for (std::uint16_t i = 0; i < count; ++i) {
                            auto* const xd = node->GetExtraDataAt(i);
                            if (!xd || !xd->name.c_str() ||
                                std::strcmp(xd->name.c_str(),
                                            "HDT Skinned Mesh Physics Object") != 0) {
                                continue;
                            }
                            auto* const sd =
                                netimmerse_cast<RE::NiStringExtraData*>(xd);
                            if (sd && sd->value && sd->value[0]) {
                                if (!r.capable) {
                                    r.capable  = true;
                                    r.xml      = sd->value;
                                    r.geomName = a_geom->name.c_str();
                                }
                                r.capableGeoms.emplace_back(a_geom->name.c_str());
                                return RE::BSVisit::BSVisitControl::kContinue;
                            }
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
            }
            return r;
        }

        [[nodiscard]] std::vector<StrippedFmd> StripFmd(
            RE::NiAVObject* a_faceNode, const std::vector<std::string>& a_names) {
            std::vector<StrippedFmd>       out;
            static const RE::BSFixedString fmdKey{ "FMD" };
            for (const auto& n : a_names) {
                const RE::BSFixedString nm{ n.c_str() };
                auto* const             obj = a_faceNode->GetObjectByName(nm);
                if (!obj) {
                    continue;
                }
                RE::BSVisit::TraverseScenegraphGeometries(
                    obj, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                        if (auto* const xd = a_geom->GetExtraData(fmdKey)) {
                            // Ref taken before the remove, which may drop the
                            // array's own reference.
                            out.push_back({ a_geom->name.c_str(),
                                            RE::NiPointer<RE::NiExtraData>{ xd } });
                            a_geom->RemoveExtraData(fmdKey);
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
            }
            return out;
        }

        void RestoreFmd(RE::NiAVObject*                 a_faceNode,
                        const std::vector<StrippedFmd>& a_stripped) {
            for (const auto& s : a_stripped) {
                if (!s.data) {
                    continue;
                }
                const RE::BSFixedString nm{ s.geomName.c_str() };
                if (auto* const obj = a_faceNode->GetObjectByName(nm)) {
                    obj->AddExtraData(s.data.get());
                }
            }
        }

        struct DetachTally {
            std::size_t detached{ 0 }, stuck{ 0 }, missing{ 0 };
        };

        DetachTally DetachByNames(RE::NiNode* a_faceNode, const std::vector<std::string>& a_names) {
            DetachTally t;
            for (const auto& n : a_names) {
                const RE::BSFixedString nm{ n.c_str() };
                auto* const             obj = a_faceNode->GetObjectByName(nm);
                if (!obj) {
                    ++t.missing;  // gone already, most likely a head rebuild
                    continue;
                }
                {
                    RE::NiPointer<RE::NiAVObject> keep{ obj };  // survive the detach
                    a_faceNode->DetachChild(obj);
                }
                if (a_faceNode->GetObjectByName(nm)) {
                    ++t.stuck;  // still there: the detach did not take
                } else {
                    ++t.detached;
                }
            }
            return t;
        }

        void DetachGeometryLeaves(RE::NiNode*                     a_faceNode,
                                  const std::vector<std::string>& a_names) {
            for (const auto& n : a_names) {
                const RE::BSFixedString nm{ n.c_str() };
                auto* const             obj = a_faceNode->GetObjectByName(nm);
                if (!obj) {
                    continue;
                }
                // Collect first: detaching mid-traversal would mutate the
                // child lists the visit is walking.
                std::vector<RE::NiPointer<RE::BSGeometry>> leaves;
                RE::BSVisit::TraverseScenegraphGeometries(
                    obj, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                        if (a_geom != obj) {
                            leaves.emplace_back(a_geom);
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
                for (const auto& g : leaves) {
                    if (auto* const parent = g->parent) {
                        parent->DetachChild(g.get());
                    }
                }
            }
        }

        [[nodiscard]] std::vector<std::string> ClaimFreshRoots(
            RE::NiNode* a_faceNode, const std::vector<RE::NiAVObject*>& a_before,
            std::size_t a_asked) {
            std::vector<std::string> renamed;
            if (!a_faceNode) {
                return renamed;
            }
            for (auto& child : a_faceNode->GetChildren()) {
                auto* const obj = child.get();
                if (!obj) {
                    continue;
                }
                if (std::find(a_before.begin(), a_before.end(), obj) !=
                    a_before.end()) {
                    continue;  // hers, or older ours: not this attach's work
                }
                std::string fresh{ kOwnPrefix };
                fresh += obj->name.c_str() ? obj->name.c_str() : "part";
                obj->name = RE::BSFixedString(fresh.c_str());
                OS::FsmpXmlOverrides::SwapIfMapped(obj);
                renamed.push_back(std::move(fresh));
            }
            if (renamed.size() != a_asked) {
                spdlog::debug("NpcHair: attach planted {} fresh root(s) against {} part name(s)",
                              renamed.size(), a_asked);
            }
            return renamed;
        }

        std::size_t CountRenamedBones(RE::NiNode* a_skeleton) {
            std::size_t n = 0;
            if (!a_skeleton) {
                return n;
            }
            RE::BSVisit::TraverseScenegraphObjects(
                a_skeleton, [&](RE::NiAVObject* a_obj) -> RE::BSVisit::BSVisitControl {
                    const char* const nm = a_obj->name.c_str();
                    if (nm && std::string_view{ nm }.starts_with(
                                  "hdtSSEPhysics_AutoRename_")) {
                        ++n;
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            return n;
        }

        constexpr float kUnplacedMarginZ = 20.0f;

        void ReportUnplacedGeometry(RE::NiNode* a_faceNode, const char* a_edid,
                                    RE::FormID a_actor,
                                    const std::vector<std::string>& a_names) {
            if (!a_faceNode) {
                return;
            }
            const float originZ = a_faceNode->world.translate.z;
            for (const auto& n : a_names) {
                const RE::BSFixedString nm{ n.c_str() };
                auto* const             obj = a_faceNode->GetObjectByName(nm);
                if (!obj) {
                    continue;
                }
                RE::BSVisit::TraverseScenegraphGeometries(
                    obj, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                        const auto& b   = a_geom->worldBound;
                        const float low = b.center.z - b.radius;
                        if (low < originZ + kUnplacedMarginZ) {
                            spdlog::warn(
                                "NpcHair: actor {:08X} style '{}' geometry '{}' reaches the face node origin (low z "
                                "{:.2f} vs {:.2f}, centre z {:.2f}, r={:.2f}), so vertices were left unplaced",
                                a_actor, a_edid, a_geom->name.c_str(), low, originZ,
                                b.center.z, b.radius);
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
            }
        }

        struct Head {
            RE::TESNPC*           base{ nullptr };
            RE::BSFaceGenNiNode*  faceNode{ nullptr };
            RE::NiNode*           skeleton{ nullptr };
            RE::BSFaceGenManager* mgr{ nullptr };
            [[nodiscard]] bool    Ok() const { return base && faceNode && skeleton && mgr; }
        };

        Head ResolveHead(RE::Actor* a_actor) {
            Head h;
            if (!a_actor) {
                return h;
            }
            h.base = a_actor->GetActorBase();
            auto* const proc = a_actor->GetActorRuntimeData().currentProcess;
            auto* const mid  = proc ? proc->middleHigh : nullptr;
            h.faceNode = mid ? mid->faceNodeSkinned : nullptr;
            if (auto* const root = a_actor->Get3D(false)) {
                h.skeleton = root->AsNode();
            }
            h.mgr = RE::BSFaceGenManager::GetSingleton();
            return h;
        }

        // How many times this actor's face node has been published. Drift is
        // the open question, so the count is the x-axis of every reading.
        std::unordered_map<RE::FormID, int> g_publishes;

        void DumpFace(const Head& a_head, RE::FormID a_id, const char* a_when) {
            if (!Settings::GetSingleton().hairFaceDump || !a_head.faceNode) {
                return;
            }
            auto&       kids = a_head.faceNode->GetChildren();
            std::size_t live = 0;
            for (const auto& c : kids) {
                if (c) {
                    ++live;
                }
            }
            const auto& fw = a_head.faceNode->world.translate;
            spdlog::info("[hair/face] {:08X} {} publish#{} slots={} live={} "
                         "faceWorld=({:.2f},{:.2f},{:.2f})",
                         a_id, a_when, g_publishes[a_id],
                         static_cast<std::size_t>(kids.size()), live, fw.x, fw.y, fw.z);
            RE::BSVisit::TraverseScenegraphGeometries(
                a_head.faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    const auto& gd    = a_geom->GetGeometryRuntimeData();
                    auto* const skin  = gd.skinInstance.get();
                    auto* const sdata = skin ? skin->skinData.get() : nullptr;
                    const char* bone0 = "(no skin)";
                    if (skin) {
                        bone0 = (skin->bones && skin->bones[0]) ? skin->bones[0]->name.c_str()
                                                                : "(no bones)";
                    }
                    const char*   gtype   = "other";
                    std::uint16_t verts   = 0;
                    std::uint16_t tris    = 0;
                    const void*   dynData = nullptr;
                    std::uint32_t dynSize = 0;
                    const auto    ty      = a_geom->GetType().get();
                    if (ty == RE::BSGeometry::Type::kTriShape ||
                        ty == RE::BSGeometry::Type::kDynamicTriShape) {
                        const auto& td = static_cast<RE::BSTriShape*>(a_geom)
                                             ->GetTrishapeRuntimeData();
                        verts = td.vertexCount;
                        tris  = td.triangleCount;
                        gtype = "tri";
                    }
                    if (ty == RE::BSGeometry::Type::kDynamicTriShape) {
                        const auto& dd = static_cast<RE::BSDynamicTriShape*>(a_geom)
                                             ->GetDynamicTrishapeRuntimeData();
                        dynData = dd.dynamicData;
                        dynSize = dd.dataSize;
                        gtype   = "dyn";
                    }
                    const char* feat    = "(no shader)";
                    const char* tintTex = "";
                    char        tintRGB[32]{};
                    if (auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                            a_geom->GetGeometryRuntimeData()
                                .shaderProperty
                                .get());
                        prop && prop->material) {
                        using F = RE::BSShaderMaterial::Feature;
                        switch (prop->material->GetFeature()) {
                            case F::kFaceGen: {
                                feat        = "faceGen";
                                auto* const m = static_cast<
                                    RE::BSLightingShaderMaterialFacegen*>(prop->material);
                                tintTex = m->tintTexture ? m->tintTexture->name.c_str()
                                                         : "(NULL tintTexture)";
                                break;
                            }
                            case F::kFaceGenRGBTint: {
                                feat        = "faceGenRGB";
                                auto* const m = static_cast<
                                    RE::BSLightingShaderMaterialFacegenTint*>(prop->material);
                                std::snprintf(tintRGB, sizeof(tintRGB), "%.4f,%.4f,%.4f",
                                              m->tintColor.red, m->tintColor.green,
                                              m->tintColor.blue);
                                break;
                            }
                            case F::kHairTint: {
                                feat        = "hairTint";
                                auto* const m = static_cast<
                                    RE::BSLightingShaderMaterialHairTint*>(prop->material);
                                std::snprintf(tintRGB, sizeof(tintRGB), "%.4f,%.4f,%.4f",
                                              m->tintColor.red, m->tintColor.green,
                                              m->tintColor.blue);
                                break;
                            }
                            case F::kDefault: feat = "default"; break;
                            case F::kEye: feat = "eye"; break;
                            default: feat = "other"; break;
                        }
                    }
                    const auto& w = a_geom->world.translate;
                    const auto& b = a_geom->worldBound;
                    spdlog::info("[hair/face]   geom '{}' skin={} boneCount={} bone0='{}' "
                                 "world=({:.2f},{:.2f},{:.2f}) "
                                 "bound=({:.2f},{:.2f},{:.2f}) r={:.3f} "
                                 "type={} verts={} tris={} dyn={} dynSize={} "
                                 "feat={} tintTex='{}' tintRGB={}",
                                 a_geom->name.c_str(), skin ? "yes" : "no",
                                 sdata ? sdata->bones : 0u, bone0, w.x, w.y, w.z,
                                 b.center.x, b.center.y, b.center.z, b.radius,
                                 gtype, verts, tris, dynData ? "yes" : "no", dynSize,
                                 feat, tintTex, tintRGB[0] ? tintRGB : "-");
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
        }

        using OS::FaceGen::DynVertex;

        RE::BSDynamicTriShape* FindHeadDynShape(RE::NiAVObject* a_faceNode) {
            RE::BSDynamicTriShape* found = nullptr;
            if (!a_faceNode) {
                return nullptr;
            }
            RE::BSVisit::TraverseScenegraphGeometries(
                a_faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                        a_geom->GetGeometryRuntimeData()
                            .shaderProperty
                            .get());
                    if (!prop || !prop->material ||
                        prop->material->GetFeature() !=
                            RE::BSShaderMaterial::Feature::kFaceGen ||
                        a_geom->GetType().get() != RE::BSGeometry::Type::kDynamicTriShape) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    found = static_cast<RE::BSDynamicTriShape*>(a_geom);
                    return RE::BSVisit::BSVisitControl::kStop;
                });
            return found;
        }

        void NudgeFsmpReclaim(const Head& a_head) {
            if (!FsmpBridge::IsAvailable()) {
                return;
            }
            if (FsmpBridge::Route() == FsmpBridge::Coop::kSkinAllEntry) {
                return;
            }
            if (auto* const headShape = FindHeadDynShape(a_head.faceNode)) {
                FsmpBridge::NudgeSingle(a_head.faceNode, a_head.skeleton, headShape);
            }
        }

        using FaceBaseline = std::unordered_map<std::string, std::vector<DynVertex>>;
        std::unordered_map<RE::FormID, FaceBaseline> g_faceSnapshot;

        using OS::FaceGen::FodView;
        using OS::FaceGen::ResolveFod;
        using OS::FaceGen::kFodFloatsPerVertex;

        using FodBaseline = std::unordered_map<std::string, std::vector<float>>;
        std::unordered_map<RE::FormID, FodBaseline> g_fodSnapshot;

        void DumpExtraBlocks(const RE::NiObjectNET* a_obj, RE::FormID a_id, const char* a_what,
                             std::uint16_t a_verts) {
            if (!a_obj) {
                return;
            }
            const auto n = a_obj->GetExtraDataSize();
            spdlog::info("[hair/xdata] actor {:08X} {} '{}' verts={} blocks={}", a_id, a_what,
                         a_obj->name.empty() ? "(unnamed)" : a_obj->name.c_str(), a_verts, n);
            for (std::uint16_t i = 0; i < n; ++i) {
                const auto* const xd = a_obj->GetExtraDataAt(i);
                if (!xd) {
                    continue;
                }
                const auto* const rtti = xd->GetRTTI();
                spdlog::info("[hair/xdata]   [{}] class='{}' key='{}'", i,
                             rtti && rtti->GetName() ? rtti->GetName() : "(no rtti)",
                             xd->name.empty() ? "(unnamed)" : xd->name.c_str());
            }
        }

        void DumpFaceExtraData(const Head& a_head, RE::FormID a_id) {
            if (!a_head.faceNode) {
                return;
            }
            // The node first: the block may hang off the face node rather than
            // off any one geometry, and assuming which would be a guess.
            DumpExtraBlocks(a_head.faceNode, a_id, "faceNode", 0);
            RE::BSVisit::TraverseScenegraphGeometries(
                a_head.faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    std::uint16_t verts = 0;
                    if (a_geom->GetType().get() == RE::BSGeometry::Type::kDynamicTriShape) {
                        verts = static_cast<RE::BSDynamicTriShape*>(a_geom)
                                    ->GetTrishapeRuntimeData()
                                    .vertexCount;
                    }
                    DumpExtraBlocks(a_geom, a_id, "geom", verts);
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
        }

        void EnsureFaceSnapshot(const Head& a_head, RE::FormID a_id) {
            {
                std::scoped_lock l(g_lock);
                if (g_faceSnapshot.contains(a_id)) {
                    return;
                }
            }
            if (!a_head.faceNode) {
                return;
            }
            FaceBaseline baseline;
            FodBaseline  fodBase;
            RE::BSVisit::TraverseScenegraphGeometries(
                a_head.faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (a_geom->GetType().get() != RE::BSGeometry::Type::kDynamicTriShape) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const ds = static_cast<RE::BSDynamicTriShape*>(a_geom);
                    const auto& dd = ds->GetDynamicTrishapeRuntimeData();
                    const auto  n  = ds->GetTrishapeRuntimeData().vertexCount;
                    if (!dd.dynamicData || n == 0 || a_geom->name.empty()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto* const v = static_cast<const DynVertex*>(dd.dynamicData);
                    baseline.emplace(a_geom->name.c_str(),
                                     std::vector<DynVertex>(v, v + n));
                    if (const auto fod = ResolveFod(a_geom, n)) {
                        const std::size_t floats = fod.count * kFodFloatsPerVertex;
                        fodBase.emplace(a_geom->name.c_str(),
                                        std::vector<float>(fod.verts, fod.verts + floats));
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            if (baseline.empty()) {
                return;
            }
            std::size_t total = 0;
            for (const auto& [name, verts] : baseline) {
                total += verts.size();
            }
            std::scoped_lock l(g_lock);
            const auto       fodGeoms = fodBase.size();
            g_faceSnapshot.emplace(a_id, std::move(baseline));
            g_fodSnapshot.emplace(a_id, std::move(fodBase));
            spdlog::debug("NpcHair: captured actor {:08X} face baseline, {} geometries, "
                         "{} vertices; FOD baseline on {} of them.",
                         a_id, g_faceSnapshot[a_id].size(), total, fodGeoms);
            if (fodGeoms == 0) {
                spdlog::warn(
                    "NpcHair: no FOD block passed the layout gate on actor {:08X}, so the base-morph offsets are "
                    "wrong for this runtime and the restore does nothing",
                             a_id);
            }
            DumpFaceExtraData(a_head, a_id);
        }

        void RestoreFace(const Head& a_head, RE::FormID a_id) {
            if (!a_head.faceNode) {
                return;
            }
            FaceBaseline baseline;
            {
                std::scoped_lock l(g_lock);
                const auto       it = g_faceSnapshot.find(a_id);
                if (it == g_faceSnapshot.end()) {
                    return;
                }
                baseline = it->second;
            }
            RE::BSVisit::TraverseScenegraphGeometries(
                a_head.faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (a_geom->GetType().get() != RE::BSGeometry::Type::kDynamicTriShape ||
                        a_geom->name.empty()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto it = baseline.find(a_geom->name.c_str());
                    if (it == baseline.end()) {
                        return RE::BSVisit::BSVisitControl::kContinue;  // not hers
                    }
                    auto* const ds = static_cast<RE::BSDynamicTriShape*>(a_geom);
                    const auto& dd = ds->GetDynamicTrishapeRuntimeData();
                    const auto  n  = ds->GetTrishapeRuntimeData().vertexCount;
                    if (!dd.dynamicData || n != it->second.size()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    std::copy(it->second.begin(), it->second.end(),
                              static_cast<DynVertex*>(dd.dynamicData));
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
        }

        struct FaceDrift {
            float       maxDelta = 0.0f;
            std::string geom;
            std::size_t moved = 0;  // vertices further than 0.0001 from baseline
        };

        FaceDrift MeasureFaceDrift(const Head& a_head, RE::FormID a_id) {
            FaceDrift drift;
            if (!a_head.faceNode) {
                return drift;
            }
            FaceBaseline baseline;
            {
                std::scoped_lock l(g_lock);
                const auto       it = g_faceSnapshot.find(a_id);
                if (it == g_faceSnapshot.end()) {
                    return drift;
                }
                baseline = it->second;
            }
            RE::BSVisit::TraverseScenegraphGeometries(
                a_head.faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (a_geom->GetType().get() != RE::BSGeometry::Type::kDynamicTriShape ||
                        a_geom->name.empty()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto it = baseline.find(a_geom->name.c_str());
                    if (it == baseline.end()) {
                        return RE::BSVisit::BSVisitControl::kContinue;  // not hers
                    }
                    auto* const ds = static_cast<RE::BSDynamicTriShape*>(a_geom);
                    const auto& dd = ds->GetDynamicTrishapeRuntimeData();
                    const auto  n  = ds->GetTrishapeRuntimeData().vertexCount;
                    if (!dd.dynamicData || n != it->second.size()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto* const v = static_cast<const DynVertex*>(dd.dynamicData);
                    for (std::uint16_t i = 0; i < n; ++i) {
                        const float dx = v[i].x - it->second[i].x;
                        const float dy = v[i].y - it->second[i].y;
                        const float dz = v[i].z - it->second[i].z;
                        const float d  = std::sqrt(dx * dx + dy * dy + dz * dz);
                        if (d > 0.0001f) {
                            ++drift.moved;
                        }
                        if (d > drift.maxDelta) {
                            drift.maxDelta = d;
                            drift.geom     = a_geom->name.c_str();
                        }
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            return drift;
        }

        void RestoreFod(const Head& a_head, RE::FormID a_id) {
            if (!a_head.faceNode) {
                return;
            }
            FodBaseline baseline;
            {
                std::scoped_lock l(g_lock);
                const auto       it = g_fodSnapshot.find(a_id);
                if (it == g_fodSnapshot.end()) {
                    return;
                }
                baseline = it->second;
            }
            if (baseline.empty()) {
                return;
            }
            RE::BSVisit::TraverseScenegraphGeometries(
                a_head.faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (a_geom->GetType().get() != RE::BSGeometry::Type::kDynamicTriShape ||
                        a_geom->name.empty()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto it = baseline.find(a_geom->name.c_str());
                    if (it == baseline.end()) {
                        return RE::BSVisit::BSVisitControl::kContinue;  // not hers
                    }
                    const auto n = static_cast<RE::BSDynamicTriShape*>(a_geom)
                                       ->GetTrishapeRuntimeData()
                                       .vertexCount;
                    const auto fod = ResolveFod(a_geom, n);
                    if (!fod || fod.count * kFodFloatsPerVertex != it->second.size()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    std::copy(it->second.begin(), it->second.end(), fod.verts);
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
        }

        FaceDrift MeasureFodDrift(const Head& a_head, RE::FormID a_id) {
            FaceDrift drift;
            if (!a_head.faceNode) {
                return drift;
            }
            FodBaseline baseline;
            {
                std::scoped_lock l(g_lock);
                const auto       it = g_fodSnapshot.find(a_id);
                if (it == g_fodSnapshot.end()) {
                    return drift;
                }
                baseline = it->second;
            }
            RE::BSVisit::TraverseScenegraphGeometries(
                a_head.faceNode, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (a_geom->GetType().get() != RE::BSGeometry::Type::kDynamicTriShape ||
                        a_geom->name.empty()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto it = baseline.find(a_geom->name.c_str());
                    if (it == baseline.end()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto n = static_cast<RE::BSDynamicTriShape*>(a_geom)
                                       ->GetTrishapeRuntimeData()
                                       .vertexCount;
                    const auto fod = ResolveFod(a_geom, n);
                    if (!fod || fod.count * kFodFloatsPerVertex != it->second.size()) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    for (std::uint32_t i = 0; i < fod.count; ++i) {
                        const std::size_t o  = static_cast<std::size_t>(i) * kFodFloatsPerVertex;
                        const float       dx = fod.verts[o + 0] - it->second[o + 0];
                        const float       dy = fod.verts[o + 1] - it->second[o + 1];
                        const float       dz = fod.verts[o + 2] - it->second[o + 2];
                        const float       d  = std::sqrt(dx * dx + dy * dy + dz * dz);
                        if (d > 0.0001f) {
                            ++drift.moved;
                        }
                        if (d > drift.maxDelta) {
                            drift.maxDelta = d;
                            drift.geom     = a_geom->name.c_str();
                        }
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            return drift;
        }

        void LogNeckRing(const Head& a_head, RE::FormID a_id, const char* a_phase) {
            auto* const ds = FindHeadDynShape(a_head.faceNode);
            if (!ds) {
                return;
            }
            const auto& dd = ds->GetDynamicTrishapeRuntimeData();
            const auto  n  = ds->GetTrishapeRuntimeData().vertexCount;
            if (!dd.dynamicData || n == 0) {
                return;
            }
            const auto* const v = static_cast<const DynVertex*>(dd.dynamicData);
            float             minZ = v[0].z, maxZ = v[0].z;
            for (std::uint16_t i = 1; i < n; ++i) {
                minZ = v[i].z < minZ ? v[i].z : minZ;
                maxZ = v[i].z > maxZ ? v[i].z : maxZ;
            }
            const float band = minZ + std::min((maxZ - minZ) * 0.20f, 4.5f);
            double      sx = 0.0, sy = 0.0, sz = 0.0;
            std::size_t cnt = 0;
            for (std::uint16_t i = 0; i < n; ++i) {
                if (v[i].z <= band) {
                    sx += v[i].x;
                    sy += v[i].y;
                    sz += v[i].z;
                    ++cnt;
                }
            }
            if (cnt == 0) {
                return;
            }
            const auto drift = MeasureFaceDrift(a_head, a_id);
            const auto fod   = MeasureFodDrift(a_head, a_id);
            spdlog::info("[hair/neck] actor {:08X} publish#{} {} head='{}' verts={} "
                         "minZ={:.4f} maxZ={:.4f} neckVerts={} "
                         "neckCentroid=({:.4f},{:.4f},{:.4f}) "
                         "drift={:.4f} on '{}' moved={} "
                         "fod={:.4f} on '{}' fodMoved={}",
                         a_id, g_publishes[a_id], a_phase, ds->name.c_str(), n, minZ, maxZ,
                         cnt, sx / cnt, sy / cnt, sz / cnt, drift.maxDelta,
                         drift.geom.empty() ? "-" : drift.geom.c_str(), drift.moved,
                         fod.maxDelta, fod.geom.empty() ? "-" : fod.geom.c_str(), fod.moved);
        }

        void PushToRenderer(const Head& a_head, RE::FormID a_id) {
            if (!a_head.faceNode) {
                return;
            }
            FaceBaseline baseline;
            {
                std::scoped_lock l(g_lock);
                const auto       it = g_faceSnapshot.find(a_id);
                if (it != g_faceSnapshot.end()) {
                    baseline = it->second;
                }
            }
            RE::NiUpdateData data{};
            data.time  = a_head.faceNode->GetRuntimeData().lastTime;
            data.flags = RE::NiUpdateData::Flag::kNone;
            a_head.faceNode->UpdateWorldData(&data);

            RE::BSVisit::TraverseScenegraphGeometries(
                a_head.faceNode,
                [&baseline](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    if (a_geom->GetType().get() != RE::BSGeometry::Type::kDynamicTriShape) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    if (baseline.find(a_geom->name.c_str()) == baseline.end()) {
                        return RE::BSVisit::BSVisitControl::kContinue;  // not hers
                    }
                    auto* const ds = static_cast<RE::BSDynamicTriShape*>(a_geom);
                    const auto& dd = ds->GetDynamicTrishapeRuntimeData();
                    const auto  n  = ds->GetTrishapeRuntimeData().vertexCount;
                    if (!dd.dynamicData || n == 0) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    const auto* const v = static_cast<const DynVertex*>(dd.dynamicData);
                    float loX = v[0].x, hiX = v[0].x;
                    float loY = v[0].y, hiY = v[0].y;
                    float loZ = v[0].z, hiZ = v[0].z;
                    for (std::uint16_t i = 1; i < n; ++i) {
                        loX = std::min(loX, v[i].x);
                        hiX = std::max(hiX, v[i].x);
                        loY = std::min(loY, v[i].y);
                        hiY = std::max(hiY, v[i].y);
                        loZ = std::min(loZ, v[i].z);
                        hiZ = std::max(hiZ, v[i].z);
                    }
                    const RE::NiPoint3 c{ (loX + hiX) * 0.5f, (loY + hiY) * 0.5f,
                                          (loZ + hiZ) * 0.5f };
                    float              r2 = 0.0f;
                    for (std::uint16_t i = 0; i < n; ++i) {
                        const float dx = v[i].x - c.x;
                        const float dy = v[i].y - c.y;
                        const float dz = v[i].z - c.z;
                        const float d2 = dx * dx + dy * dy + dz * dz;
                        r2             = d2 > r2 ? d2 : r2;
                    }
                    auto& md             = ds->GetModelData();
                    md.modelBound.center = c;
                    md.modelBound.radius = std::sqrt(r2);
                    ds->UpdateWorldBound();
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
        }

        [[maybe_unused]] void ScanActorGeometry(RE::NiNode* a_root, RE::FormID a_id) {
            if (!a_root) {
                return;
            }
            struct Entry {
                float       radius = 0.0f;
                std::string name;
                std::string parent;
                float       cx = 0.0f, cy = 0.0f, cz = 0.0f;
            };
            std::vector<Entry> all;
            RE::BSVisit::TraverseScenegraphGeometries(
                a_root, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    const auto& b = a_geom->worldBound;
                    Entry       e;
                    e.radius = b.radius;
                    e.name   = a_geom->name.empty() ? "(unnamed)" : a_geom->name.c_str();
                    e.parent = (a_geom->parent && !a_geom->parent->name.empty())
                                   ? a_geom->parent->name.c_str()
                                   : "(no parent)";
                    e.cx     = b.center.x;
                    e.cy     = b.center.y;
                    e.cz     = b.center.z;
                    all.push_back(std::move(e));
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            if (all.empty()) {
                return;
            }
            const std::size_t top = all.size() < 5 ? all.size() : 5;
            std::partial_sort(all.begin(), all.begin() + top, all.end(),
                              [](const Entry& a, const Entry& b) { return a.radius > b.radius; });
            for (std::size_t i = 0; i < top; ++i) {
                spdlog::info("[hair/scene] actor {:08X} publish#{} #{} r={:.1f} '{}' under '{}' "
                             "at ({:.1f},{:.1f},{:.1f})",
                             a_id, g_publishes[a_id], i, all[i].radius, all[i].name,
                             all[i].parent, all[i].cx, all[i].cy, all[i].cz);
            }
        }

        void PublishHead(const Head& a_head, RE::FormID a_id) {
            // Counted at the top so one publish carries one number across all
            // four lines it can emit.
            ++g_publishes[a_id];
            DumpFace(a_head, a_id, "before");
            a_head.faceNode->FixSkinInstances(a_head.skeleton, false);
            RE::NiUpdateData data{};
            data.time  = 0.0f;
            data.flags = RE::NiUpdateData::Flag::kNone;
            a_head.faceNode->UpdateDownwardPass(data, 0);
            LogNeckRing(a_head, a_id, "pre ");
            RestoreFod(a_head, a_id);
            RestoreFace(a_head, a_id);
            PushToRenderer(a_head, a_id);
            DumpFace(a_head, a_id, "after ");
            LogNeckRing(a_head, a_id, "post");

            if (auto* const form = RE::TESForm::LookupByID(a_id)) {
                if (auto* const actor = form->As<RE::Actor>()) {
                    HairColor::Repaint(actor);
                }
            }
        }

        constexpr float kSmpBrokenMinRadius = 150.0f;

        constexpr std::uint32_t kSmpSettleLooks = 3;

        constexpr auto kSmpLookMinSpacing = std::chrono::milliseconds(250);

        constexpr auto kSmpTickDwell = std::chrono::milliseconds(700);

        void RunDeferredSmpCheck(
            RE::Actor* a_actor, Kind a_kind,
            std::chrono::steady_clock::time_point a_onlyIfWrittenAt = {}) {
            if (!a_actor) {
                return;
            }
            const Slot slot = SlotKey(a_actor->GetFormID(), a_kind);
            SmpPendingCheck check;
            {
                std::scoped_lock l(g_lock);
                const auto       it = g_smpPendingCheck.find(slot);
                if (it == g_smpPendingCheck.end()) {
                    return;
                }
                if (a_onlyIfWrittenAt != std::chrono::steady_clock::time_point{} &&
                    it->second.writtenAt != a_onlyIfWrittenAt) {
                    return;  // a newer arm owns the entry; not ours
                }
                check = it->second;
            }
            const auto age = std::chrono::steady_clock::now() - check.writtenAt;
            if (age < kSmpLookMinSpacing ||
                (check.looks + 1 >= kSmpSettleLooks && age < kSmpTickDwell)) {
                return;
            }
            const auto eraseOurEntry = [&]() {
                std::scoped_lock l(g_lock);
                const auto       it = g_smpPendingCheck.find(slot);
                if (it != g_smpPendingCheck.end() &&
                    it->second.writtenAt == check.writtenAt) {
                    g_smpPendingCheck.erase(it);
                    return true;
                }
                return false;
            };
            const Head head = ResolveHead(a_actor);
            if (!head.Ok()) {
                eraseOurEntry();  // her head is gone; nothing measurable
                return;
            }
            float       worst = 0.0f;
            std::string worstGeom;
            for (const auto& n : check.geomNames) {
                const RE::BSFixedString nm{ n.c_str() };
                auto* const             obj = head.faceNode->GetObjectByName(nm);
                if (!obj) {
                    continue;  // a rebuild took it already; nothing to judge
                }
                RE::BSVisit::TraverseScenegraphGeometries(
                    obj, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                        if (a_geom->worldBound.radius > worst) {
                            worst     = a_geom->worldBound.radius;
                            worstGeom = a_geom->name.c_str();
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
            }
            const std::uint32_t lookN = check.looks + 1;
            if (worst <= kSmpBrokenMinRadius) {
                eraseOurEntry();
                spdlog::info("[hair/smp] '{}' deferred check clean r={:.1f} on '{}' (look {})",
                             check.edid, worst,
                             worstGeom.empty() ? "-" : worstGeom.c_str(), lookN);
                return;
            }
            if (lookN < kSmpSettleLooks) {
                {
                    std::scoped_lock l(g_lock);
                    const auto       it = g_smpPendingCheck.find(slot);
                    if (it != g_smpPendingCheck.end() &&
                        it->second.writtenAt == check.writtenAt) {
                        it->second.looks      = lookN;
                        it->second.writtenAt  = std::chrono::steady_clock::now();
                        it->second.queuedTick = false;
                        spdlog::info("[hair/smp] '{}' settle probe look={} r={:.1f} on '{}'",
                                     check.edid, lookN, worst,
                                     worstGeom.empty() ? "-" : worstGeom.c_str());
                    }
                }
                return;
            }
            if (!eraseOurEntry()) {
                return;
            }
            Applied rec;
            {
                std::scoped_lock l(g_lock);
                const auto       it = g_applied.find(slot);
                if (it == g_applied.end() || !it->second.part ||
                    it->second.part->GetFormID() != check.styleFormID) {
                    // The record moved on under us. Should be unreachable:
                    // both entries that change it run this check first.
                    return;
                }
                rec = std::move(it->second);
                g_applied.erase(it);
            }
            DetachGeometryLeaves(head.faceNode, rec.attached);
            const auto t = DetachByNames(head.faceNode, rec.attached);
            for (const auto& hn : rec.hidden) {
                SetHiddenByName(head.faceNode, hn, false);
            }
            PublishHead(head, a_actor->GetFormID());
            RestoreFace(head, a_actor->GetFormID());
            NudgeFsmpReclaim(head);
            {
                std::scoped_lock l(g_lock);
                // An FSMP-side build failure, not an absent route: FSMP was
                // live and admitted the style, and its bound stayed blown out.
                MarkUnsupportedSessionLocked(rec.part, false);
            }
            const auto totalS =
                std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                              check.firstArmedAt)
                    .count();
            spdlog::warn(
                "NpcHair: '{}' was admitted for FSMP but its bound stayed at {:.0f} after {} looks over {:.1f}s "
                "(settled styles stay under {:.0f}), so it's backed out (detached {}, stuck {}) for this session",
                         check.edid, worst, lookN, totalS, kSmpBrokenMinRadius,
                         t.detached, t.stuck);
        }

        void OnGameThread(RE::ActorHandle a_handle, std::function<void(RE::Actor*)> a_work,
                          std::function<void()> a_onDead = {}) {
            auto* const task = SKSE::GetTaskInterface();
            if (!task) {
                if (a_onDead) {
                    a_onDead();  // nothing will ever drain; un-latch now
                }
                return;
            }
            task->AddTask([a_handle, work = std::move(a_work),
                           onDead = std::move(a_onDead)] {
                auto       ptr   = a_handle.get();
                RE::Actor* actor = ptr.get();
                if (!actor) {
                    if (onDead) {
                        onDead();
                    }
                    return;
                }
                try {
                    work(actor);
                } catch (const std::exception& e) {
                    spdlog::error("NpcHair task threw: {}", e.what());
                } catch (...) {
                    spdlog::error("NpcHair task threw a non-standard exception.");
                }
            });
        }

        void RunDeferredSmpChecks(RE::Actor* a_actor) {
            for (const auto kind : kKinds) {
                RunDeferredSmpCheck(a_actor, kind);
            }
        }

        void ArmSettle(RE::Actor* a_actor) {
            if (!a_actor) {
                return;
            }
            std::scoped_lock l(g_lock);
            auto& w   = g_settle[a_actor->GetFormID()];
            w.handle  = a_actor->GetHandle();
            w.armedAt = std::chrono::steady_clock::now();
            w.stage   = 0;
            w.queued  = false;
            g_settlePending.store(true, std::memory_order_release);
        }

        void ArmSettleIfIdle(RE::Actor* a_actor) {
            if (!a_actor) {
                return;
            }
            {
                std::scoped_lock l(g_lock);
                if (g_settle.find(a_actor->GetFormID()) != g_settle.end()) {
                    return;
                }
            }
            ArmSettle(a_actor);
        }
    }  // namespace

    // The real work, always on the game thread
    static bool ApplyNow(RE::Actor* a_actor, RE::BGSHeadPart* a_part);
    static bool RestoreNow(RE::Actor* a_actor, Kind a_kind);
    static void ReassertNow(RE::Actor* a_actor);

    static bool ApplyNow(RE::Actor* a_actor, RE::BGSHeadPart* a_part) {
        if (!a_part) {
            return false;
        }
        // The kind comes off the part, and a part of a kind this module does
        // not handle stops here rather than culling her hair to attach it.
        const auto kindOpt = KindOfPart(a_part);
        if (!kindOpt) {
            return false;
        }
        const Kind kind = *kindOpt;
        const Slot slot = SlotKey(a_actor->GetFormID(), kind);
        RunDeferredSmpChecks(a_actor);
        const Head head = ResolveHead(a_actor);
        if (!head.Ok()) {
            return false;
        }
        EnsureFaceSnapshot(head, a_actor->GetFormID());
        auto* const current = head.base->GetCurrentHeadPartByType(EngineTypeOf(kind));
        if (current == a_part && !AppliedTo(a_actor, kind)) {
            return false;  // already her own; nothing to do
        }

        spdlog::debug("NpcHair: actor {:08X} applying {} '{}' ({} part(s) incl. extras)...",
                     a_actor->GetFormID(), KindWord(kind),
                     a_part->GetFormEditorID() ? a_part->GetFormEditorID() : "(no edid)",
                     a_part->extraParts.size() + 1);

        RestoreNow(a_actor, kind);

        Applied rec;
        rec.part = a_part;
        std::vector<std::string> toHide;
        CollectPartNames(current, toHide);
        std::vector<std::string> toAttach;
        CollectPartNames(a_part, toAttach);

        // 1. Cull first. Attaching over her own hair leaves her wearing both,
        //    which reads as "nothing happened" when it worked perfectly.
        for (const auto& n : toHide) {
            if (SetHiddenByName(head.faceNode, n, true)) {
                rec.hidden.push_back(n);
            }
        }

        const REL::Relocation<AttachHeadPart_t>   attach{ REL::RelocationID(26257, 26836) };
        const REL::Relocation<UpdateFaceModels_t> updateModels{ REL::RelocationID(26458, 27044) };
        const REL::Relocation<ApplyFaceGenData_t> applyData{ REL::RelocationID(26259, 26838) };

        std::vector<RE::NiAVObject*> before;
        for (auto& child : head.faceNode->GetChildren()) {
            if (auto* const obj = child.get()) {
                before.push_back(obj);
            }
        }

        // 2. Attach the part and its extraParts. Hair without its hairline is a
        //    partial head by construction; the engine's list carries both.
        attach(head.mgr, head.faceNode, a_part, head.base, false);
        for (auto* const ep : a_part->extraParts) {
            if (ep) {
                attach(head.mgr, head.faceNode, ep, head.base, false);
            }
        }

        head.base->UpdateNeck(head.faceNode);
        updateModels(head.faceNode);

        applyData(head.mgr, head.faceNode, a_part, head.base);
        for (auto* const ep : a_part->extraParts) {
            if (ep) {
                applyData(head.mgr, head.faceNode, ep, head.base);
            }
        }

        toAttach = ClaimFreshRoots(head.faceNode, before, toAttach.size());

        const auto reading = MeasureBinding(head.faceNode, head.skeleton, toAttach);
        const auto smp  = MeasureSmp(head.faceNode, toAttach);
        const auto fsmp = FsmpBridge::IsAvailable();
        const auto routeName =
            FsmpBridge::Route() == FsmpBridge::Coop::kSkinAllEntry    ? "skinall"
            : FsmpBridge::Route() == FsmpBridge::Coop::kSkinSingleEntry ? "skinsingle"
                                                                       : "none";
        const char* const edid =
            a_part->GetFormEditorID() ? a_part->GetFormEditorID() : "(no edid)";
        spdlog::info("[hair/smp] '{}' capable={} fsmp={} route={} fmd={}/{} xml='{}' via '{}'",
                     edid, smp.capable, fsmp, routeName, smp.fmdDirectChildren,
                     smp.fmdGeoms.size(), smp.capable ? smp.xml.c_str() : "-",
                     smp.capable ? smp.geomName.c_str() : "-");
        bool demoted = false;
        {
            std::scoped_lock l(g_lock);
            if (smp.capable) {
                g_smpMeasuredCapable.insert(a_part->GetFormID());
            } else {
                demoted = g_smpMeasuredCapable.contains(a_part->GetFormID());
            }
        }
        if (demoted) {
            spdlog::warn(
                "[hair/smp] '{}' demoted: its FMD chain didn't resolve on this attach, so it's treated as an ordinary "
                "head part and will likely exceed the {}-bone limit",
                         edid, kMaxHeadPartBones);
        }
        const auto verdict = NpcHairPlan::JudgeStyle(reading.maxBones, reading.unbound,
                                                     reading.partDefect, smp.capable,
                                                     fsmp);
        if (verdict != NpcHairPlan::Admission::kAdmit &&
            verdict != NpcHairPlan::Admission::kAdmitSmp) {
            const bool fsmpAbsentDecline = smp.capable && !fsmp;
            const auto t = DetachByNames(head.faceNode, toAttach);
            for (const auto& n : rec.hidden) {
                SetHiddenByName(head.faceNode, n, false);
            }
            PublishHead(head, a_actor->GetFormID());
            RestoreFace(head, a_actor->GetFormID());
            {
                std::scoped_lock l(g_lock);
                if (demoted || fsmpAbsentDecline) {
                    MarkUnsupportedSessionLocked(a_part, fsmpAbsentDecline);
                } else {
                    MarkUnsupportedLocked(a_part);
                }
                g_pending.erase(slot);
            }
            if (fsmpAbsentDecline) {
                spdlog::warn(
                    "NpcHair: '{}' is an SMP style and no supported FSMP build is live, so it's declined for this "
                    "session",
                             edid);
            }
            for (const auto& g : reading.perGeom) {
                spdlog::info("[hair/bind] '{}' geom '{}' bones={} unbound={} ceiling={}", edid,
                             g.name, g.bones, g.unbound, kMaxHeadPartBones);
            }
            spdlog::info("[hair/part] '{}' partitionDefect={} on '{}' mapLen={} skinBones={}",
                         edid, reading.partDefect,
                         reading.partDefect ? reading.partGeom : "-", reading.partMapLen,
                         reading.partSkinBones);
            const char* const scope = (demoted || fsmpAbsentDecline)
                                          ? "declined for THIS SESSION ONLY"
                                          : "declined and marked unsupported for good";
            // Name the fault, not just the refusal. The two look identical from
            // the outside and want different answers from whoever reads this.
            if (verdict == NpcHairPlan::Admission::kTooManyBones) {
                spdlog::warn(
                    "NpcHair: '{}' needs {} bones on '{}' and head-part skinning binds at most {}, so it is {} "
                    "(detached {}, stuck {})",
                             edid, reading.maxBones, reading.worstGeom, kMaxHeadPartBones,
                             scope, t.detached, t.stuck);
            } else if (verdict == NpcHairPlan::Admission::kBadPartition) {
                spdlog::warn(
                    "NpcHair: '{}' has a skin partition on '{}' whose bone map addresses {} of {} bone(s), so it is "
                    "{} (detached {}, stuck {})",
                             edid, reading.partGeom, reading.partMapLen,
                             reading.partSkinBones, scope, t.detached, t.stuck);
            } else {
                spdlog::warn(
                    "NpcHair: '{}' binds {} bone(s) not on this skeleton, first '{}' on '{}', so it is {} (detached "
                    "{}, stuck {})",
                             edid, reading.unbound, reading.firstUnboundBone,
                             reading.unboundGeom, scope, t.detached, t.stuck);
            }
            return false;
        }

        const auto coop           = FsmpBridge::Route();
        const bool coopIsPreOwned = coop == FsmpBridge::Coop::kSkinAllEntry;

        std::vector<StrippedFmd> fmdStripped;
        if (verdict == NpcHairPlan::Admission::kAdmitSmp && coopIsPreOwned) {
            const auto bonesBefore = CountRenamedBones(head.skeleton);
            FsmpBridge::CooperativeSkin(head.faceNode, head.skeleton, smp.fmdGeoms);
            const auto bonesAfter = CountRenamedBones(head.skeleton);
            spdlog::debug(
                "[hair/smp] '{}' cooperative pass via SkinAllGeometry (vf62), fmd geoms {} ({} direct children), "
                "merged-bone nodes before: {}, after: {}",
                         edid, smp.fmdGeoms.size(), smp.fmdDirectChildren, bonesBefore,
                         bonesAfter);
            if (smp.fmdDirectChildren < smp.fmdGeoms.size()) {
                spdlog::warn(
                    "[hair/smp] '{}' has {} FMD geometry(ies) nested below a part root, which the sweep can't reach, "
                    "so expect a back-out or invisible strands",
                             edid, smp.fmdGeoms.size() - smp.fmdDirectChildren);
            }
            fmdStripped = StripFmd(head.faceNode, toAttach);
        } else if (verdict == NpcHairPlan::Admission::kAdmitSmp) {
            fmdStripped = StripFmd(head.faceNode, toAttach);
        }

        PublishHead(head, a_actor->GetFormID());

        if (verdict == NpcHairPlan::Admission::kAdmitSmp && !coopIsPreOwned) {
            RestoreFmd(head.faceNode, fmdStripped);
            const auto bonesBefore = CountRenamedBones(head.skeleton);
            FsmpBridge::CooperativeSkin(head.faceNode, head.skeleton, smp.fmdGeoms);
            fmdStripped = StripFmd(head.faceNode, toAttach);
            const auto bonesAfter = CountRenamedBones(head.skeleton);
            spdlog::info("[hair/smp] '{}' merged-bone nodes before skin: {}, after: {}",
                         edid, bonesBefore, bonesAfter);

            float       worst = 0.0f;
            std::string worstGeom;
            for (const auto& n : toAttach) {
                const RE::BSFixedString nm{ n.c_str() };
                if (auto* const obj = head.faceNode->GetObjectByName(nm)) {
                    RE::BSVisit::TraverseScenegraphGeometries(
                        obj, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                            if (a_geom->worldBound.radius > worst) {
                                worst     = a_geom->worldBound.radius;
                                worstGeom = a_geom->name.c_str();
                            }
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                }
            }
            spdlog::info("[hair/smp] '{}' post-skin bound r={:.1f} on '{}'",
                         edid, worst, worstGeom.empty() ? "-" : worstGeom.c_str());
        }

        for (const auto& n : toAttach) {
            const RE::BSFixedString nm{ n.c_str() };
            if (head.faceNode->GetObjectByName(nm)) {
                rec.attached.push_back(n);
            }
        }

        if (verdict != NpcHairPlan::Admission::kAdmitSmp) {
            ReportUnplacedGeometry(head.faceNode, a_part->GetFormEditorID()
                                                      ? a_part->GetFormEditorID()
                                                      : "(no edid)",
                                   a_actor->GetFormID(), rec.attached);
        }

        // Asked vs landed, never one number: one number would log a part that
        // attached nothing exactly like one that attached everything.
        const std::size_t hid    = rec.hidden.size();
        const std::size_t landedN = rec.attached.size();
        const bool        landed  = !rec.attached.empty();
        if (verdict == NpcHairPlan::Admission::kAdmitSmp) {
            rec.smp = true;
            rec.fmd = std::move(fmdStripped);  // the shield rides the record
        }
        {
            std::scoped_lock l(g_lock);
            if (rec.smp) {
                SmpPendingCheck pc;
                pc.styleFormID  = a_part->GetFormID();
                pc.edid         = edid;
                pc.geomNames    = rec.attached;
                pc.handle       = a_actor->GetHandle();
                pc.writtenAt    = std::chrono::steady_clock::now();
                pc.firstArmedAt = pc.writtenAt;
                g_smpPendingCheck[slot] = std::move(pc);
            }
            g_applied[slot] = std::move(rec);
            g_everApplied.store(true, std::memory_order_release);
            // The decision has landed, so stop shadowing reality with it.
            g_pending.erase(slot);
        }
        spdlog::debug("NpcHair: actor {:08X} {} -> '{}' (culled {}/{}, attached {}/{}).",
                     a_actor->GetFormID(), KindWord(kind),
                     a_part->GetFormEditorID() ? a_part->GetFormEditorID() : "(no edid)",
                     hid, toHide.size(), landedN, toAttach.size());
        if (landed) {
            OutfitDye::QueueRepaint(a_actor->GetHandle());
        }
        ArmSettle(a_actor);
        return landed;
    }

    static bool RestoreNow(RE::Actor* a_actor, Kind a_kind) {
        if (!a_actor) {
            return false;
        }
        const Slot slot = SlotKey(a_actor->GetFormID(), a_kind);
        RunDeferredSmpChecks(a_actor);
        Applied rec;
        {
            std::scoped_lock l(g_lock);
            const auto       it = g_applied.find(slot);
            if (it == g_applied.end()) {
                return false;
            }
            rec = std::move(it->second);
            g_applied.erase(it);
            g_pending.erase(slot);
            // The settle window lets a mid-settle look re-arm the pending check instead of consuming it, so the
            // record's teardown erases any survivor here; a pending look must not outlive the style it measures
            g_smpPendingCheck.erase(slot);
        }
        const Head head = ResolveHead(a_actor);
        if (!head.Ok()) {
            return false;
        }
        // A restore publishes too, so it deforms too, and on the path where the
        // editor opens straight onto a reset it is the first thing to run.
        EnsureFaceSnapshot(head, a_actor->GetFormID());

        if (rec.smp) {
            DetachGeometryLeaves(head.faceNode, rec.attached);
        }
        const auto  t = DetachByNames(head.faceNode, rec.attached);
        std::size_t reshown = 0;
        for (const auto& n : rec.hidden) {
            if (SetHiddenByName(head.faceNode, n, false)) {
                ++reshown;
            }
        }
        PublishHead(head, a_actor->GetFormID());
        if (rec.smp) {
            NudgeFsmpReclaim(head);
        }
        spdlog::debug("NpcHair: actor {:08X} {} restored (re-shown {}/{}, detached {}/{}, "
                     "stuck {}, already gone {}).",
                     a_actor->GetFormID(), KindWord(a_kind), reshown, rec.hidden.size(),
                     t.detached, rec.attached.size(), t.stuck, t.missing);
        return true;
    }

    bool IsUnsupported(RE::BGSHeadPart* a_part) {
        if (!a_part) {
            return false;
        }
        std::scoped_lock l(g_lock);
        return g_unsupported.find(a_part->GetFormID()) != g_unsupported.end();
    }

    bool IsSessionUnsupported(RE::BGSHeadPart* a_part) {
        if (!a_part) {
            return false;
        }
        std::scoped_lock l(g_lock);
        return g_unsupportedSession.find(a_part->GetFormID()) !=
               g_unsupportedSession.end();
    }

    void TickPendingSmpChecks() {
        struct Aged {
            Slot                                  slot{ 0 };  // (actor, kind)
            RE::ActorHandle                       handle;
            std::chrono::steady_clock::time_point writtenAt;
        };
        std::vector<Aged> aged;
        const auto        now = std::chrono::steady_clock::now();
        {
            std::scoped_lock l(g_lock);
            for (auto& kv : g_smpPendingCheck) {
                auto& pc = kv.second;
                if (pc.queuedTick || now - pc.writtenAt < kSmpTickDwell) {
                    continue;
                }
                pc.queuedTick = true;  // edge-triggered: never queued twice
                aged.push_back({ kv.first, pc.handle, pc.writtenAt });
            }
        }
        // Marshal outside the lock, through the module's own queue
        for (const auto& a : aged) {
            OnGameThread(
                a.handle,
                [kind = SlotKind(a.slot), stamp = a.writtenAt](RE::Actor* a_live) {
                    RunDeferredSmpCheck(a_live, kind, stamp);
                },
                [slot = a.slot, stamp = a.writtenAt] {
                    std::scoped_lock l(g_lock);
                    const auto       it = g_smpPendingCheck.find(slot);
                    if (it != g_smpPendingCheck.end() &&
                        it->second.writtenAt == stamp) {
                        it->second.queuedTick = false;
                    }
                });
        }
    }

    bool SettleChecksPending() {
        // Lock-free on purpose: the ticker window's IsOpen calls this every gameplay frame, and the card window's
        // contract (a data query, never engine work) holds here too
        return g_settlePending.load(std::memory_order_acquire);
    }

    void TickSettleChecks() {
        if (!g_settlePending.load(std::memory_order_acquire)) {
            return;
        }
        struct Due {
            RE::FormID                            id{ 0 };
            RE::ActorHandle                       handle;
            std::chrono::steady_clock::time_point armedAt;
        };
        std::vector<Due> due;
        const auto       now = std::chrono::steady_clock::now();
        {
            std::scoped_lock l(g_lock);
            for (auto& [id, w] : g_settle) {
                if (w.queued || w.stage >= kSettleDelays.size() ||
                    now - w.armedAt < kSettleDelays[w.stage]) {
                    continue;
                }
                w.queued = true;  // edge-triggered, one walk in flight per arm
                due.push_back({ id, w.handle, w.armedAt });
            }
        }
        for (const auto& d : due) {
            OnGameThread(
                d.handle,
                [id = d.id, stamp = d.armedAt](RE::Actor* a_live) {
                    ReassertNow(a_live);
                    bool pending = true;
                    {
                        std::scoped_lock l(g_lock);
                        const auto       it = g_settle.find(id);
                        if (it != g_settle.end() && it->second.armedAt == stamp) {
                            it->second.queued = false;
                            if (++it->second.stage >= kSettleDelays.size()) {
                                g_settle.erase(it);  // three quiet walks: done
                            }
                        }
                        pending = !g_settle.empty();
                    }
                    g_settlePending.store(pending, std::memory_order_release);
                },
                [id = d.id, stamp = d.armedAt] {
                    bool pending = true;
                    {
                        std::scoped_lock l(g_lock);
                        const auto       it = g_settle.find(id);
                        if (it != g_settle.end() && it->second.armedAt == stamp) {
                            g_settle.erase(it);
                        }
                        pending = !g_settle.empty();
                    }
                    g_settlePending.store(pending, std::memory_order_release);
                });
        }
    }

    bool Handles(Kind a_kind) {
        for (const auto kind : kKinds) {
            if (kind == a_kind) {
                return true;
            }
        }
        return false;
    }

    void Apply(RE::Actor* a_actor, RE::BGSHeadPart* a_part) {
        if (!a_actor || !a_part) {
            return;
        }
        const auto kind = KindOfPart(a_part);
        if (!kind) {
            static std::unordered_set<RE::FormID> s_said;
            bool first = false;
            {
                std::scoped_lock l(g_lock);
                first = s_said.insert(a_part->GetFormID()).second;
            }
            if (first) {
                spdlog::warn("NpcHair: '{}' is head part type {} and this route takes hair "
                             "and facial hair only; ignored.",
                             a_part->GetFormEditorID() ? a_part->GetFormEditorID()
                                                       : "(no edid)",
                             a_part->type.underlying());
            }
            return;
        }
        if (IsUnsupported(a_part)) {
            return;
        }
        {
            std::scoped_lock l(g_lock);
            g_pending[SlotKey(a_actor->GetFormID(), *kind)] = a_part;
        }
        OnGameThread(a_actor->GetHandle(),
                     [a_part](RE::Actor* a_live) { ApplyNow(a_live, a_part); });
    }

    void Restore(RE::Actor* a_actor, Kind a_kind) {
        if (!a_actor || !Handles(a_kind)) {
            return;
        }
        {
            std::scoped_lock l(g_lock);
            // decided: back to her own, in this kind
            g_pending[SlotKey(a_actor->GetFormID(), a_kind)] = nullptr;
        }
        OnGameThread(a_actor->GetHandle(),
                     [a_kind](RE::Actor* a_live) { RestoreNow(a_live, a_kind); });
    }

    void OnPreLoadGame() {
        std::vector<Slot> slots;
        {
            std::scoped_lock l(g_lock);
            if (g_applied.empty()) {
                return;  // nothing attached, so nothing for FSMP to hold
            }
            slots.reserve(g_applied.size());
            for (const auto& [slot, rec] : g_applied) {
                slots.push_back(slot);
            }
        }
        // Outside the lock: RestoreNow takes g_lock itself.
        std::size_t restored = 0;
        for (const auto slot : slots) {
            auto* const form  = RE::TESForm::LookupByID(SlotId(slot));
            auto* const actor = form ? form->As<RE::Actor>() : nullptr;
            if (!actor) {
                continue;  // already gone; RestoreNow's early-out would say the same
            }
            if (RestoreNow(actor, SlotKind(slot))) {
                ++restored;
            }
        }
        spdlog::debug("NpcHair: pre-load teardown restored {} of {} applied capture(s)",
                     restored, slots.size());
    }

    RE::BGSHeadPart* AppliedTo(RE::Actor* a_actor, Kind a_kind) {
        if (!a_actor) {
            return nullptr;
        }
        const Slot       slot = SlotKey(a_actor->GetFormID(), a_kind);
        std::scoped_lock l(g_lock);
        const auto pending = g_pending.find(slot);
        if (pending != g_pending.end()) {
            return pending->second;
        }
        const auto it = g_applied.find(slot);
        return it == g_applied.end() ? nullptr : it->second.part;
    }

    std::vector<std::string> AttachedRootNames(RE::Actor* a_actor, Kind a_kind) {
        if (!a_actor) {
            return {};
        }
        const Slot       slot = SlotKey(a_actor->GetFormID(), a_kind);
        std::scoped_lock l(g_lock);
        const auto       it = g_applied.find(slot);
        return it == g_applied.end() ? std::vector<std::string>{} : it->second.attached;
    }

    void Reassert(RE::Actor* a_actor) {
        if (!a_actor) {
            return;
        }
        OnGameThread(a_actor->GetHandle(), [](RE::Actor* a_live) { ReassertNow(a_live); });
    }

    bool HoldsHeadPartFor(RE::Actor* a_actor) {
        if (!a_actor) {
            return false;
        }
        const auto       id = a_actor->GetFormID();
        std::scoped_lock l(g_lock);
        for (const auto& [slot, rec] : g_applied) {
            if (SlotId(slot) == id && rec.part) {
                return true;
            }
        }
        return false;
    }

    void NoteEngineHeadBuild() {
        // Nothing of ours has ever been on a head, so no build can have
        // disturbed it. One relaxed load on the ordinary path.
        if (!g_everApplied.load(std::memory_order_acquire)) {
            return;
        }
        if (g_buildReassertQueued.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        auto* const task = SKSE::GetTaskInterface();
        if (!task) {
            g_buildReassertQueued.store(false, std::memory_order_release);
            return;
        }
        task->AddTask([] {
            g_buildReassertQueued.store(false, std::memory_order_release);
            std::vector<RE::FormID> actors;
            {
                std::scoped_lock l(g_lock);
                actors.reserve(g_applied.size());
                for (const auto& [slot, rec] : g_applied) {
                    const auto id = SlotId(slot);
                    if (std::find(actors.begin(), actors.end(), id) == actors.end()) {
                        actors.push_back(id);
                    }
                }
            }
            for (const auto id : actors) {
                if (auto* const actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
                    ReassertNow(actor);
                }
            }
        });
    }

    static void ReassertKindNow(RE::Actor* a_actor, const Head& a_head, Kind a_kind) {
        const Slot               slot = SlotKey(a_actor->GetFormID(), a_kind);
        RE::BGSHeadPart*         want = nullptr;
        std::vector<std::string> attached;
        std::vector<std::string> hidden;
        {
            std::scoped_lock l(g_lock);
            const auto       it = g_applied.find(slot);
            if (it == g_applied.end()) {
                return;
            }
            want     = it->second.part;
            attached = it->second.attached;
            hidden   = it->second.hidden;
        }
        if (!want) {
            return;
        }

        bool ours = false;
        for (const auto& n : attached) {
            const RE::BSFixedString nm{ n.c_str() };
            if (a_head.faceNode->GetObjectByName(nm)) {
                ours = true;
                break;
            }
        }

        if (ours) {
            std::vector<std::string> shouldBeHidden = hidden;
            CollectPartNames(a_head.base->GetCurrentHeadPartByType(EngineTypeOf(a_kind)),
                             shouldBeHidden);
            std::size_t recovered = 0;
            for (const auto& n : shouldBeHidden) {
                if (!VisibleByName(a_head.faceNode, n)) {
                    continue;  // absent or still hidden: nothing came back
                }
                if (!SetHiddenByName(a_head.faceNode, n, true)) {
                    continue;
                }
                ++recovered;
                std::scoped_lock l(g_lock);
                if (const auto it = g_applied.find(slot); it != g_applied.end()) {
                    auto& names = it->second.hidden;
                    if (std::find(names.begin(), names.end(), n) == names.end()) {
                        names.push_back(n);
                    }
                }
            }
            if (recovered != 0) {
                spdlog::debug("NpcHair: actor {:08X} had {} of her own {} piece(s) come back "
                             "under our style; culled again.",
                             a_actor->GetFormID(), recovered, KindWord(a_kind));
                ArmSettle(a_actor);
            }
            return;
        }

        {
            std::scoped_lock l(g_lock);
            g_applied.erase(slot);
            // Any mid-settle pending look dies with the record;
            // its geometry names describe the pre-rebuild scenegraph.
            g_smpPendingCheck.erase(slot);
        }
        spdlog::debug("NpcHair: actor {:08X} lost its attached {} to a rebuild; re-applying.",
                     a_actor->GetFormID(), KindWord(a_kind));
        Apply(a_actor, want);
    }

    static void ReassertNow(RE::Actor* a_actor) {
        if (!a_actor) {
            return;
        }
        const Head head = ResolveHead(a_actor);
        if (!head.Ok()) {
            // A dropped head build must not end here in silence
            if (HoldsHeadPartFor(a_actor)) {
                spdlog::debug(
                    "NpcHair: actor {:08X} had a head build before her face node resolved, so the settle ladder "
                    "re-culls",
                             a_actor->GetFormID());
                ArmSettleIfIdle(a_actor);
            }
            return;  // nothing on screen to re-assert onto
        }
        // Every kind, because a rebuild drops the beard and the hair alike and the seams that call this (a load, a race
        // switch, a 3D refresh) do not know which of the two she was wearing through us
        for (const auto kind : kKinds) {
            ReassertKindNow(a_actor, head, kind);
        }
    }

    void Clear() {
        std::scoped_lock l(g_lock);
        g_applied.clear();
        g_pending.clear();
        // A pending SMP check names scenegraph nodes on the character being
        // torn down, so it goes with the captures.
        g_smpPendingCheck.clear();
        g_settle.clear();
        g_settlePending.store(false, std::memory_order_release);
        g_faceSnapshot.clear();
    }

    void ClearFsmpAbsentDeclines() {
        std::size_t cleared = 0;
        {
            std::scoped_lock l(g_lock);
            for (const auto id : g_unsupportedFsmpAbsent) {
                g_unsupported.erase(id);
                g_unsupportedSession.erase(id);
                ++cleared;
            }
            g_unsupportedFsmpAbsent.clear();
        }
        if (cleared != 0) {
            spdlog::debug(
                "NpcHair: an FSMP route armed after {} style(s) were declined for want of one, so those declines are "
                "dropped",
                         cleared);
        }
    }

    void LoadUnsupportedAtStartup() {
        std::error_code ec;
        if (!std::filesystem::exists(kUnsupportedPath, ec)) {
            return;  // first run, or nothing ever declined
        }
        Json::Value root;
        {
            std::ifstream in(kUnsupportedPath);
            if (!in || !(in >> root)) {
                spdlog::warn("NpcHair: {} exists but does not parse; a freshly "
                             "declined style will overwrite it.",
                             kUnsupportedPath.string());
                return;
            }
        }
        std::vector<StyleRefKey> keys;
        if (!JsonCodec::JsonToUnsupportedHair(root, keys)) {
            spdlog::warn("NpcHair: '{}' is unreadable or an outdated schema; "
                         "starting with no persisted declines (each style "
                         "re-measures once).",
                         kUnsupportedPath.string());
            return;
        }
        auto* const dh = RE::TESDataHandler::GetSingleton();
        std::size_t resolved = 0;
        {
            std::scoped_lock l(g_lock);
            g_unsupportedKeys = std::move(keys);
            for (const auto& k : g_unsupportedKeys) {
                auto* const part =
                    dh ? dh->LookupForm<RE::BGSHeadPart>(k.localFormID, k.modName)
                       : nullptr;
                if (part) {
                    g_unsupported.insert(part->GetFormID());
                    ++resolved;
                }
            }
        }
        spdlog::debug("NpcHair: {} unsupported style(s) loaded from disk ({} resolved here)",
                     g_unsupportedKeys.size(), resolved);
    }
}  // namespace OS::NpcHair
