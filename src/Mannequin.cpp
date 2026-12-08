#include "Mannequin.h"

#include <spdlog/spdlog.h>

#include <string>
#include <vector>

namespace OS::Mannequin {
    namespace {
        constexpr const char* kTag = "m16";

        struct Part {
            std::string   path;
            std::uint32_t slots{ 0 };
            bool          isHead{ false };
        };

        struct Store {
            std::vector<Part> parts;
        };

        Store& Get() {
            static Store s;
            return s;
        }
    }  // namespace

    void Clear() {
        Get().parts.clear();
    }

    void Refresh(RE::TESObjectARMO* a_skin, RE::TESRace* a_race, int a_sexIdx) {
        auto& s = Get();
        s.parts.clear();
        if (!a_skin || !a_race) {
            spdlog::info("Mannequin: no skin or no race for this target; cards keep "
                         "today's scene.");
            return;
        }

        RE::TESRace* const armorRace = a_race->armorParentRace;
        for (auto* arma : a_skin->armorAddons) {
            if (!arma) {
                continue;
            }
            const bool raceValid =
                arma->IsValidRace(a_race) ||
                (armorRace && armorRace != a_race && arma->IsValidRace(armorRace));
            if (!raceValid) {
                continue;
            }
            const char* path = arma->bipedModels[a_sexIdx].GetModel();
            if (!path || !*path) {
                continue;
            }
            const auto slots = arma->GetSlotMask().underlying();
            constexpr std::uint32_t kGenitalSlotBit = 1u << 22;  // biped slot 52
            const auto              folded = PreviewGrid::FoldPath(path);
            if ((slots & kGenitalSlotBit) != 0 ||
                folded.find("/tng/") != std::string::npos ||
                folded.find("genital") != std::string::npos ||
                folded.find("schlong") != std::string::npos) {
                spdlog::info("Mannequin: skipping '{}' (slot 52 / genital mesh).", path);
                continue;
            }
            s.parts.push_back(Part{ path, slots, false });
        }

        // The head, from the race's own head part list
        if (auto* face = a_race->faceRelatedData[a_sexIdx];
            face && face->headParts) {
            for (auto* part : *face->headParts) {
                if (!part || part->type != RE::BGSHeadPart::HeadPartType::kFace) {
                    continue;
                }
                const char* model = part->GetModel();
                if (model && *model) {
                    s.parts.push_back(Part{ model, PreviewFilter::kHeadSlotBit, true });
                    break;  // one head
                }
            }
        }

        std::string names;
        for (const auto& p : s.parts) {
            if (!names.empty()) {
                names += ", ";
            }
            names += p.path;
        }
        spdlog::info("Mannequin: {} part(s) for skin {:08X} sex {}: {}", s.parts.size(),
                     a_skin->GetFormID(), a_sexIdx == RE::SEXES::kFemale ? "F" : "M",
                     names.empty() ? "(none)" : names);
    }

    std::size_t PartCount() {
        return Get().parts.size();
    }

    std::string BodyPath() {
        for (const auto& p : Get().parts) {
            if ((p.slots & PreviewFilter::kBodySlotBit) != 0) {
                return p.path;
            }
        }
        return {};
    }

    std::vector<std::string> SubjectExtras() {
        std::vector<std::string> out;
        for (const auto& p : Get().parts) {
            if ((p.slots & PreviewFilter::kBodySlotBit) != 0) {
                continue;
            }
            const bool wanted =
                p.isHead || (p.slots & (PreviewFilter::kHandsSlotBit |
                                        PreviewFilter::kFeetSlotBit)) != 0;
            if (wanted) {
                out.push_back(p.path);
            }
        }
        return out;
    }

    void Compose(PreviewGrid::SceneIdentity& a_id) {
        const auto& s = Get();
        a_id.mannequinPathCount = 0;
        a_id.mannequinHeadIndex = static_cast<std::size_t>(-1);
        a_id.mannequinFeetIndex = static_cast<std::size_t>(-1);
        a_id.mannequinTag.clear();
        if (s.parts.empty()) {
            return;
        }
        const auto want = PreviewGrid::MannequinFor(a_id.kind, a_id.slotMask);
        if (want == PreviewGrid::MannequinKind::kNone) {
            return;
        }

        std::vector<std::string> chosen;
        std::size_t              headAt = static_cast<std::size_t>(-1);
        std::size_t              feetAt = static_cast<std::size_t>(-1);
        for (const auto& p : s.parts) {
            if (p.isHead && (a_id.slotMask & PreviewFilter::kHeadSlotBit) != 0) {
                continue;
            }
            const bool isFoot =
                (p.slots & PreviewFilter::kFeetSlotBit) != 0 && !p.isHead;
            if (isFoot && (a_id.slotMask & PreviewFilter::kFeetSlotBit) != 0) {
                continue;
            }
            if (p.isHead) {
                headAt = chosen.size();
            }
            if (isFoot) {
                feetAt = chosen.size();
            }
            chosen.push_back(p.path);
        }
        if (chosen.empty()) {
            return;
        }

        const auto count = chosen.size();
        chosen.insert(chosen.end(), a_id.modelPaths.begin(), a_id.modelPaths.end());
        a_id.modelPaths        = std::move(chosen);
        a_id.mannequinPathCount = count;
        a_id.mannequinTag       = kTag;
        a_id.mannequinHeadIndex = headAt;
        a_id.mannequinFeetIndex = feetAt;
        if (!a_id.swaps.empty()) {
            a_id.swaps.insert(a_id.swaps.begin(), count,
                              std::vector<PreviewGrid::TextureSwapEntry>{});
        }
    }
}  // namespace OS::Mannequin
