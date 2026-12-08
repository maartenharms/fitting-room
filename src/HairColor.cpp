#include "HairColor.h"

#include "ColorSnap.h"
#include "DefaultLook.h"  // the character's default colour, the ladder's middle rung

#include <mutex>
#include <unordered_map>
#include <vector>

namespace OS::HairColor {
    namespace {
        std::vector<RE::BGSColorForm*> g_palette;
        std::vector<std::uint8_t>      g_channels;
        bool                           g_warm{ false };

        std::mutex g_paletteLock;

        void WarmPaletteLocked() {
            if (g_warm) {
                return;
            }
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) {
                return;
            }
            g_warm = true;
            for (auto* form : dh->GetFormArray<RE::BGSColorForm>()) {
                if (!form) {
                    continue;
                }
                g_palette.push_back(form);
                g_channels.push_back(form->color.red);
                g_channels.push_back(form->color.green);
                g_channels.push_back(form->color.blue);
            }
            spdlog::info("HairColor: palette warmed with {} colour forms.", g_palette.size());
        }

        std::mutex g_stateLock;

        struct ActorState {
            CapturedColor     captured;
            bool              attempted{ false };
            RE::BGSColorForm* lastApplied{ nullptr };
            bool              exactSet{ false };
            std::uint8_t      exactR{ 0 };
            std::uint8_t      exactG{ 0 };
            std::uint8_t      exactB{ 0 };

            bool              baseless{ false };
            bool              originalTintSet{ false };
            std::uint8_t      originalR{ 0 };
            std::uint8_t      originalG{ 0 };
            std::uint8_t      originalB{ 0 };
        };
        std::unordered_map<RE::FormID, ActorState> g_state;

        std::unordered_map<RE::FormID, std::uint32_t> g_writes;

        // Both writers go through here, so no SetHairColor can land uncounted.
        // Called with g_stateLock not held.
        void CountWrite(RE::FormID a_actor) {
            std::scoped_lock l(g_stateLock);
            ++g_writes[a_actor];
        }

        RE::TESNPC* BaseOf(RE::Actor* a_actor) {
            return a_actor ? a_actor->GetActorBase() : nullptr;
        }

        constexpr float kTintScale = (1.0f / 255.0f) * 2.0f;

        [[nodiscard]] std::uint8_t ToByte(float a_v) {
            const float b = a_v / kTintScale + 0.5f;
            return static_cast<std::uint8_t>(b < 0.0f ? 0.0f : b > 255.0f ? 255.0f : b);
        }

        std::size_t TraverseHairTint(RE::NiAVObject* a_root, const HairTint* a_write, HairTint* a_previous) {
            RE::NiColor tint{};
            if (a_write) {
                tint = RE::NiColor{ a_write->r * kTintScale, a_write->g * kTintScale,
                                    a_write->b * kTintScale };
            }
            std::size_t written = 0;
            RE::BSVisit::TraverseScenegraphGeometries(
                a_root, [&](RE::BSGeometry* a_geom) -> RE::BSVisit::BSVisitControl {
                    auto* const prop = netimmerse_cast<RE::BSLightingShaderProperty*>(
                        a_geom->GetGeometryRuntimeData()
                            .shaderProperty
                            .get());
                    if (!prop || !prop->material) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    if (prop->material->GetFeature() !=
                        RE::BSShaderMaterial::Feature::kHairTint) {
                        return RE::BSVisit::BSVisitControl::kContinue;
                    }
                    auto* const mat =
                        static_cast<RE::BSLightingShaderMaterialHairTint*>(prop->material);
                    if (a_previous && !a_previous->set) {
                        a_previous->set = true;
                        a_previous->r   = ToByte(mat->tintColor.red);
                        a_previous->g   = ToByte(mat->tintColor.green);
                        a_previous->b   = ToByte(mat->tintColor.blue);
                    }
                    if (a_write) {
                        mat->tintColor = tint;
                    }
                    ++written;
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            return written;
        }

        std::mutex                                g_observedLock;
        std::unordered_map<RE::FormID, HairTint>  g_observed;

        // Never call GetLocalFormID unguarded
        CapturedColor Describe(RE::BGSColorForm* a_form) {
            CapturedColor out;
            if (!a_form) {
                return out;  // a null original is a real, capturable state
            }
            auto* const file = a_form->GetFile(0);
            if (!file) {
                spdlog::warn("HairColor: actor's hair colour {:08X} has no defining "
                             "file (runtime form); not capturing it.",
                             a_form->GetFormID());
                return out;
            }
            out.captured    = true;
            out.modName     = std::string{ file->GetFilename() };
            out.localFormID = a_form->GetLocalFormID();
            return out;
        }

        RE::BGSColorForm* Resolve(const CapturedColor& a_captured) {
            if (!a_captured.captured || a_captured.modName.empty()) {
                return nullptr;
            }
            auto* dh = RE::TESDataHandler::GetSingleton();
            return dh ? dh->LookupForm<RE::BGSColorForm>(a_captured.localFormID,
                                                         a_captured.modName)
                      : nullptr;
        }
    }

    void WarmPalette() {
        std::scoped_lock l(g_paletteLock);
        WarmPaletteLocked();
    }

    RE::BGSColorForm* Snap(const HairTint& a_tint) {
        std::scoped_lock l(g_paletteLock);
        WarmPaletteLocked();
        const auto idx = NearestColorIndex(a_tint.r, a_tint.g, a_tint.b, g_channels);
        // The returned pointer outlives the lock, and that is fine: a BGSColorForm is owned by the data handler and
        // stable for the whole session, so the lock protects the CONTAINERS, never the forms in them
        return idx == kNoColorMatch ? nullptr : g_palette[idx];
    }

    std::string NameOf(RE::BGSColorForm* a_form) {
        if (!a_form) {
            return {};
        }
        const char* name = a_form->GetFullName();
        return name ? name : std::string{};
    }

    void Apply(RE::Actor* a_actor, const Outfit& a_outfit) {
        ApplyTint(a_actor, a_outfit.hairTint);
    }

    void Push(RE::Actor* a_actor, const Outfit* a_outfit) {
        if (!a_actor) {
            return;
        }
        const HairTint want = (a_outfit && a_outfit->hairTint.set)
                                  ? a_outfit->hairTint
                                  : DefaultLook::HairColour(a_actor);
        ApplyTint(a_actor, want);
    }

    void ApplyTint(RE::Actor* a_actor, const HairTint& a_tint) {
        if (!a_actor) {
            return;
        }
        auto* const base = BaseOf(a_actor);
        if (!base) {
            return;
        }
        if (!a_tint.set) {
            Restore(a_actor);
            return;
        }
        auto* const want = Snap(a_tint);
        if (!want) {
            spdlog::warn("HairColor: no colour form to snap to; hair colour skipped.");
            return;
        }

        auto* const hrd = base->headRelatedData;
        if (!hrd) {
            std::scoped_lock l(g_stateLock);
            auto&            st = g_state[a_actor->GetFormID()];
            st.baseless    = true;
            st.lastApplied = nullptr;
            st.exactSet    = true;
            st.exactR      = a_tint.r;
            st.exactG      = a_tint.g;
            st.exactB      = a_tint.b;
            spdlog::debug("HairColor: actor {:08X} has no HeadRelatedData; geometry-only "
                          "tint ({},{},{}), not durable across a head rebuild.",
                          a_actor->GetFormID(), a_tint.r, a_tint.g, a_tint.b);
            return;
        }
        auto* const cur = hrd->hairColor;

        {
            std::scoped_lock l(g_stateLock);
            auto&            st = g_state[a_actor->GetFormID()];

            if (!st.attempted || cur != st.lastApplied) {
                st.captured  = Describe(cur);
                st.attempted = true;
            }

            st.lastApplied = want;

            st.exactSet = true;
            st.exactR   = a_tint.r;
            st.exactG   = a_tint.g;
            st.exactB   = a_tint.b;
        }

        base->SetHairColor(want);
        CountWrite(a_actor->GetFormID());
        spdlog::debug("HairColor: actor {:08X} -> {:08X} '{}' for tint ({},{},{})",
                      a_actor->GetFormID(), want->GetFormID(), NameOf(want), a_tint.r,
                      a_tint.g, a_tint.b);
    }

    void Restore(RE::Actor* a_actor) {
        if (!a_actor) {
            return;
        }
        {
            HairTint original{};
            bool     baseless = false;
            {
                std::scoped_lock l(g_stateLock);
                const auto       it = g_state.find(a_actor->GetFormID());
                if (it != g_state.end() && it->second.baseless) {
                    baseless = true;
                    if (it->second.originalTintSet) {
                        original.set = true;
                        original.r   = it->second.originalR;
                        original.g   = it->second.originalG;
                        original.b   = it->second.originalB;
                    }
                    g_state.erase(it);
                }
            }
            if (baseless) {
                // Painted outside the lock: PaintHairTint walks the scenegraph, and g_stateLock is not held across
                // engine work anywhere else in this module either
                if (original.set) {
                    if (auto* const root = a_actor->Get3D(false)) {
                        const auto n = TraverseHairTint(root, &original, nullptr);
                        spdlog::debug("HairColor: actor {:08X} geometry-only restore, "
                                      "repainted {} material(s) to ({},{},{}).",
                                      a_actor->GetFormID(), n, original.r, original.g,
                                      original.b);
                    }
                }
                return;
            }
        }
        auto* const base = BaseOf(a_actor);
        if (!base || !base->headRelatedData) {
            // Same reasoning as Apply: nothing to write through, so keep the
            // capture rather than erasing state we were never able to undo.
            return;
        }
        // Take the baseline by value under the lock, resolve and write outside it, and erase only once the restore
        // actually happened
        CapturedColor captured;
        {
            std::scoped_lock l(g_stateLock);
            const auto       it = g_state.find(a_actor->GetFormID());
            if (it == g_state.end() || !it->second.captured.captured) {
                return;  // never touched this actor: nothing to undo
            }
            captured = it->second.captured;  // copy, do not erase yet
        }
        auto* const original = Resolve(captured);
        if (!original) {
            spdlog::warn(
                "HairColor: the captured original for actor {:08X} ('{}' {:06X}) no longer resolves, so the colour "
                "and baseline are kept",
                         a_actor->GetFormID(), captured.modName, captured.localFormID);
            return;
        }
        base->SetHairColor(original);
        CountWrite(a_actor->GetFormID());
        {
            std::scoped_lock l(g_stateLock);
            const auto       it = g_state.find(a_actor->GetFormID());
            if (it != g_state.end() && it->second.captured.captured &&
                it->second.captured.modName == captured.modName &&
                it->second.captured.localFormID == captured.localFormID) {
                g_state.erase(it);
            }
        }
        spdlog::debug("HairColor: actor {:08X} restored to {:08X}", a_actor->GetFormID(),
                      original->GetFormID());
    }

    bool RestoreIfStillOurs(RE::Actor* a_actor) {
        if (!a_actor) {
            return false;
        }
        auto* const base = BaseOf(a_actor);
        auto* const hrd  = base ? base->headRelatedData : nullptr;
        if (!hrd) {
            return false;  // geometry-only actors have no form to contaminate
        }
        {
            // The guard, under the lock; the restore itself runs through Restore() outside it (non-recursive lock, same
            // rule Apply's no-tint branch follows)
            std::scoped_lock l(g_stateLock);
            const auto       it = g_state.find(a_actor->GetFormID());
            if (it == g_state.end() || !it->second.captured.captured ||
                !it->second.lastApplied ||
                hrd->hairColor != it->second.lastApplied) {
                return false;
            }
        }
        spdlog::info(
            "HairColor: actor {:08X} still wears this session's colour after a load with no look, so the original "
            "goes back",
            a_actor->GetFormID());
        Restore(a_actor);
        return true;
    }

    std::optional<HairTint> CurrentColorOf(RE::Actor* a_actor) {
        if (!a_actor) {
            return std::nullopt;
        }
        auto* const base  = BaseOf(a_actor);
        auto* const hrd   = base ? base->headRelatedData : nullptr;
        auto* const color = hrd ? hrd->hairColor : nullptr;
        if (!color) {
            // Geometry-only actor: no colour form to read, so fall back to what Repaint sampled off the hair material
            // on the game thread
            std::scoped_lock l(g_observedLock);
            const auto       it = g_observed.find(a_actor->GetFormID());
            if (it == g_observed.end()) {
                return std::nullopt;
            }
            return it->second;
        }
        HairTint t;
        t.set = true;
        t.r   = color->color.red;
        t.g   = color->color.green;
        t.b   = color->color.blue;
        return t;
    }

    std::optional<std::uint32_t> CurrentColourFormId(RE::Actor* a_actor) {
        if (!a_actor) {
            return std::nullopt;
        }
        auto* const base = BaseOf(a_actor);
        auto* const hrd  = base ? base->headRelatedData : nullptr;
        if (!hrd) {
            return std::nullopt;
        }
        auto* const color = hrd->hairColor;
        return color ? color->GetFormID() : 0u;
    }

    std::uint32_t WriteCountFor(RE::Actor* a_actor) {
        if (!a_actor) {
            return 0;
        }
        std::scoped_lock l(g_stateLock);
        const auto       it = g_writes.find(a_actor->GetFormID());
        return it == g_writes.end() ? 0u : it->second;
    }

    void ReseedCaptured(RE::Actor* a_actor) {
        if (!a_actor) {
            return;
        }
        auto* const base = BaseOf(a_actor);
        auto* const hrd  = base ? base->headRelatedData : nullptr;
        if (!hrd) {
            return;  // no colour channel to read a new baseline from
        }
        auto* const cur = hrd->hairColor;

        std::scoped_lock l(g_stateLock);
        const auto       it = g_state.find(a_actor->GetFormID());
        if (it == g_state.end() || !it->second.captured.captured) {
            return;
        }
        const auto fresh = Describe(cur);
        if (!fresh.captured && cur) {
            return;
        }
        if (fresh.captured == it->second.captured.captured &&
            fresh.modName == it->second.captured.modName &&
            fresh.localFormID == it->second.captured.localFormID) {
            return;
        }
        spdlog::info("HairColor: actor {:08X} baseline re-pointed at '{}'|{:06X}; what "
                     "they had before was '{}'|{:06X}.",
                     a_actor->GetFormID(), fresh.modName, fresh.localFormID,
                     it->second.captured.modName, it->second.captured.localFormID);
        it->second.captured = fresh;
        it->second.attempted = true;
    }

    std::size_t Repaint(RE::Actor* a_actor) {
        if (!a_actor) {
            return 0;
        }
        auto* const root = a_actor->Get3D(false);
        if (!root) {
            return 0;  // not loaded; the next head build will derive it from the base
        }
        auto* const base  = BaseOf(a_actor);
        auto* const hrd   = base ? base->headRelatedData : nullptr;
        auto* const color = hrd ? hrd->hairColor : nullptr;

        std::uint8_t srcR  = 0;
        std::uint8_t srcG  = 0;
        std::uint8_t srcB  = 0;
        bool         exact = false;
        bool         wantOriginal = false;
        RE::BGSColorForm* reassert = nullptr;
        {
            std::scoped_lock l(g_stateLock);
            const auto       it = g_state.find(a_actor->GetFormID());
            if (it != g_state.end() && it->second.exactSet) {
                if (it->second.lastApplied == color) {
                    exact = true;
                } else if (color && it->second.lastApplied &&
                           color == Resolve(it->second.captured)) {
                    exact    = true;
                    reassert = it->second.lastApplied;
                }
            }
            if (exact) {
                srcR = it->second.exactR;
                srcG = it->second.exactG;
                srcB = it->second.exactB;
                wantOriginal = it->second.baseless && !it->second.originalTintSet;
            }
        }
        if (reassert) {
            // Outside the lock, the way Apply writes it. lastApplied is untouched: it already names this form, which is
            // the whole reason the recapture test in Apply will not fire on the next push
            if (auto* const base2 = BaseOf(a_actor)) {
                base2->SetHairColor(reassert);
                CountWrite(a_actor->GetFormID());
            }
            spdlog::info(
                "HairColor: actor {:08X} base was reset to its original {:08X} after our push, so {:08X} '{}' is "
                "reapplied",
                         a_actor->GetFormID(), color->GetFormID(), reassert->GetFormID(),
                         NameOf(reassert));
        }
        if (!exact) {
            if (!color) {
                bool needed = false;
                {
                    std::scoped_lock l(g_observedLock);
                    needed = !g_observed.contains(a_actor->GetFormID());
                }
                if (needed) {
                    HairTint seen{};
                    TraverseHairTint(root, nullptr, &seen);
                    if (seen.set) {
                        std::scoped_lock l(g_observedLock);
                        g_observed[a_actor->GetFormID()] = seen;
                    }
                }
                return 0;
            }
            srcR = color->color.red;
            srcG = color->color.green;
            srcB = color->color.blue;
        }

        const HairTint want{ true, srcR, srcG, srcB };
        HairTint       previous{};
        std::size_t    written =
            TraverseHairTint(root, &want, wantOriginal ? &previous : nullptr);
        if (wantOriginal && previous.set) {
            std::scoped_lock l(g_stateLock);
            const auto       it = g_state.find(a_actor->GetFormID());
            if (it != g_state.end() && it->second.baseless &&
                !it->second.originalTintSet) {
                it->second.originalTintSet = true;
                it->second.originalR       = previous.r;
                it->second.originalG       = previous.g;
                it->second.originalB       = previous.b;
            }
        }

        spdlog::debug("HairColor: repaint actor {:08X} wrote {} hair-tint material(s) "
                      "rgb=({},{},{}) [{}]",
                      a_actor->GetFormID(), written, srcR, srcG, srcB,
                      exact ? "exact" : "form");
        return written;
    }

    CapturedColor CapturedFor(RE::Actor* a_actor) {
        if (!a_actor) {
            return {};
        }
        std::scoped_lock l(g_stateLock);
        const auto       it = g_state.find(a_actor->GetFormID());
        return it == g_state.end() ? CapturedColor{} : it->second.captured;
    }

    void SeedCaptured(RE::Actor* a_actor, const CapturedColor& a_captured) {
        if (!a_actor || !a_captured.captured) {
            return;
        }
        // Read the actor's current colour before the lock
        auto* const baseNow  = BaseOf(a_actor);
        auto* const hrdNow   = baseNow ? baseNow->headRelatedData : nullptr;
        auto* const colorNow = hrdNow ? hrdNow->hairColor : nullptr;

        std::scoped_lock l(g_stateLock);
        auto&            st = g_state[a_actor->GetFormID()];
        if (st.captured.captured) {
            return;
        }
        st.captured  = a_captured;
        st.attempted = true;

        st.lastApplied = colorNow;
    }

    void Clear() {
        {
            std::scoped_lock l(g_stateLock);
            g_state.clear();
            g_writes.clear();
        }
        {
            std::scoped_lock l(g_observedLock);
            g_observed.clear();
        }
    }
}  // namespace OS::HairColor
