#include "OverlaysUI.h"

#include "BodyStudioLayout.h"  // the same two-pane sizing every workbench uses
#include "EditorStyle.h"
#include "Favorites.h"       // the star on a card, and the Favorites filter
#include "FuckCompat.h"
#include "FUCK/IconsFontAwesome6.h"
#include "MakeupApi.h"
#include "MakeupPlan.h"
#include "Mannequin.h"       // BodyPath, SubjectExtras: the parts a skin card is built from
#include "OverlayApi.h"
#include "OverlayBake.h"     // The transient a slider drag shows
#include "OverlayLocations.h"
#include "OverlayPlan.h"
#include "OverlayReconcile.h"  // StoreGeneration + the clone count: the page's second sensor
#include "OverlayTextures.h"
#include "OverlayTransform.h"
#include "EditorNotice.h"   // the centred empty-pane hint
#include "EditorUI.h"       // DrawHideOutfitButton: the one Hide outfit control
#include "OverlayThumbs.h"
#include "PreviewCardUI.h"  // the mod's one card and its grid
#include "RaceTint.h"       // what the race says each tint slot is for
#include "Settings.h"       // the picker's filter is a setting, not a page control
#include "SkinApi.h"        // the skin section: which pack the actor wears
#include "SkinCardScene.h"  // the card that photographs a pack on this character
#include "SkinPacks.h"
#include "SkinRivals.h"     // and which skins it installed and then overrode
#include "Tutorial.h"       // anchors and actions for the page's tutorial
#include "UndoRedoKeys.h"   // Ctrl+Z, Ctrl+Shift+Z and Ctrl+Y, shared with every other page

#include <imgui.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

namespace OS::OverlaysUI {
    namespace {
        // The drag payload's type tag. One per list, as RulesUI's is.
        constexpr const char* kLayerDragType = "FR_OVL_LAYER";

        struct State {
            std::uint32_t owner{ 0 };
            bool          loaded{ false };
            int           selected{ -1 };  // index into OverlayApi::Layers()
            std::uint32_t readAtGeneration{ 0 };
            int           paintedClones{ -1 };

            // Parallel to OverlayApi::Layers(), never indexed independently.
            std::vector<OverlayPlan::LayerState> layers;

            std::string search;
            std::string skinSearch;
            bool        favoritesOnly{ false };
            bool        texturesRequested{ false };
            int         dragFrom{ -1 };
            bool                alphaDragging{ false };
            bool                glowDragging{ false };
            bool                finishDragging{ false };
            bool                posDragging{ false };
            bool                hexEditing{ false };
            bool                glowHexEditing{ false };
            struct Step {
                std::vector<OverlayPlan::LayerState> layers;
                MakeupPlan::Snapshot                 makeup;
                std::string                          skin;
            };
            std::vector<Step> undo;
            std::vector<Step> redo;
            bool        narrowPicker{ false };  // compact layout: showing the picker
            std::string changedNode;

            std::vector<MakeupPlan::Layer> makeupLayers;
            MakeupPlan::Snapshot           makeup;
            // What the race says each slot is for, read once per character beside the layers themselves
            std::vector<RaceTint::Slot>    makeupRace;
            std::vector<RaceTint::OtherSlot> makeupOthers;  // the other playable races', offered as art too
            MakeupPlan::Snapshot makeupArrival;
            bool                 makeupLoaded{ false };
            int                  makeupSelected{ -1 };
            std::string          makeupSearch;
            // The strength slider's latch, so its undo step is taken once as it
            // starts moving
            bool                 makeupStrengthDragging{ false };
            // The position sliders' latch, shared as they're one gesture, so
            // the undo step is taken once as any of them starts moving
            bool                 makeupPosDragging{ false };
            std::uint64_t        makeupFingerprint{ 0 };

            bool        skinSelected{ false };
            std::string skinCurrent;
            bool        skinLinkFailed{ false };
        } g;

        [[nodiscard]] const std::vector<OverlayPlan::Layer>& Layers() {
            return OverlayApi::Layers();
        }

        [[nodiscard]] bool Selected() {
            return g.selected >= 0 && g.selected < static_cast<int>(Layers().size());
        }

        // ---- makeup helpers -------------------------------------------------

        [[nodiscard]] bool MakeupSelected() {
            return g.makeupSelected >= 0 &&
                   g.makeupSelected < static_cast<int>(g.makeup.size());
        }

        void SelectOverlay(int a_index) {
            g.selected       = a_index;
            g.makeupSelected = -1;
            g.skinSelected   = false;
        }

        [[nodiscard]] bool SkinSelected() { return g.skinSelected; }

        void SelectSkin() {
            g.skinSelected   = true;
            g.selected       = -1;
            g.makeupSelected = -1;
        }

        void SelectMakeup(int a_index) {
            g.makeupSelected = a_index;
            g.selected       = -1;
            g.skinSelected   = false;
            // Picking a layer reports too, which is what makes clicking down the
            // list light the face each time. Same call the overlay rows make.
        }

        void ReadMakeup(RE::Actor* a_actor) {
            g.makeupLayers = MakeupApi::Layers(a_actor);
            g.makeup       = MakeupApi::Read(a_actor);
            g.makeupRace   = RaceTint::Slots(a_actor);
            g.makeupOthers = RaceTint::OtherRaces(a_actor);
            g.makeupFingerprint = MakeupApi::Fingerprint(a_actor);
            g.makeupArrival = g.makeup;
            g.makeupLoaded  = true;
        }

        [[nodiscard]] bool MakeupDirty() {
            return !MakeupPlan::Differences(g.makeupArrival, g.makeup).empty();
        }

        void PushMakeup(RE::Actor* a_actor, std::size_t a_index) {
            MakeupApi::Write(a_actor, { a_index }, g.makeup);
        }

        int g_makeupPending{ -1 };

        void QueueMakeup(std::size_t a_index) {
            g_makeupPending = static_cast<int>(a_index);
        }

        void FlushMakeup(RE::Actor* a_actor) {
            if (g_makeupPending < 0) {
                return;
            }
            const auto index = static_cast<std::size_t>(g_makeupPending);
            g_makeupPending  = -1;
            if (index < g.makeup.size()) {
                PushMakeup(a_actor, index);
            }
        }

        void ReadAll(RE::Actor* a_actor) {
            const auto& layers = Layers();
            g.layers.assign(layers.size(), OverlayPlan::LayerState{});
            for (std::size_t i = 0; i < layers.size(); ++i) {
                g.layers[i] = OverlayApi::Read(a_actor, layers[i].node);
            }
            g.readAtGeneration = OverlayReconcile::StoreGeneration();
            // The second sensor, taken beside the first so the pair describes
            // one moment. -1 means "no 3D to count", which is not zero.
            g.paintedClones =
                (a_actor && a_actor == RE::PlayerCharacter::GetSingleton())
                    ? OverlayReconcile::CountPlayerBodyClones()
                    : -1;
        }

        [[nodiscard]] bool StoreLostThePaint() {
            if (g.paintedClones <= 0) {
                return false;  // nothing painted, or nothing countable
            }
            const auto& layers = Layers();
            const auto  n      = std::min(layers.size(), g.layers.size());
            for (std::size_t i = 0; i < n; ++i) {
                if (layers[i].location == OverlayPlan::Location::kBody &&
                    OverlayPlan::Occupied(g.layers[i])) {
                    return false;  // the store still owns a body layer
                }
            }
            return true;
        }

        void EnsureLoaded(RE::Actor* a_actor) {
            if (!g.texturesRequested) {
                g.texturesRequested = true;
                OverlayTextures::RequestScan();
            }
            const std::uint32_t owner = a_actor ? a_actor->GetFormID() : 0u;
            if (g.loaded && g.owner == owner) {
                if (OverlayReconcile::StoreGeneration() != g.readAtGeneration) {
                    ReadAll(a_actor);
                }
                return;
            }
            g.owner  = owner;
            g.loaded = true;
            g.selected = -1;
            g.skinSelected   = false;
            g.skinCurrent    = SkinApi::Current(a_actor);
            g.skinLinkFailed = false;
            SkinPacks::RequestScan();
            // And what fits this character, plus what the default is called:
            // a game-thread walk of the live skin shapes, read by the cards.
            SkinApi::RequestFit(a_actor);
            g.makeupSelected = -1;
            g.changedNode.clear();
            g.makeupLoaded   = false;
            g.alphaDragging          = false;
            g.glowDragging           = false;
            g.finishDragging         = false;
            g.hexEditing             = false;
            g.glowHexEditing         = false;
            g.makeupStrengthDragging = false;
            g.makeupPosDragging      = false;
            g.makeupLayers.clear();
            g.makeup.clear();
            g.makeupArrival.clear();
            g.makeupRace.clear();
            g.makeupOthers.clear();
            g_makeupPending = -1;
            g.undo.clear();
            g.redo.clear();

            if (!OverlayApi::HasOverlays(a_actor)) {
                OverlayApi::Install(a_actor);
            }
            ReadAll(a_actor);

            if (MakeupApi::IsPlayer(a_actor)) {
                ReadMakeup(a_actor);
            }
        }

        void Push(RE::Actor* a_actor, std::size_t a_index) {
            const auto& layers = Layers();
            if (a_index >= layers.size() || a_index >= g.layers.size()) {
                return;
            }
            OverlayApi::Write(a_actor, layers[a_index].node, g.layers[a_index]);
            // An edit after a failed repair earns the repair one more attempt,
            // and arms its check either way.
            if (MakeupApi::IsPlayer(a_actor)) {
                OverlayReconcile::NoteOverlayEdit();
            }
        }

        void NoteChanged(std::size_t a_index) {
            const auto& layers = Layers();
            if (a_index < layers.size()) {
                g.changedNode = layers[a_index].node;
            }
        }

        constexpr std::size_t kUndoLimit = 64;

        // Write out only what actually differs, so an undo costs the engine the
        // handful of layers the step touched rather than all fifteen.
        void ApplyDiff(RE::Actor* a_actor, const std::vector<OverlayPlan::LayerState>& a_from,
                       const std::vector<OverlayPlan::LayerState>& a_to) {
            const auto& layers = Layers();
            for (std::size_t i = 0; i < layers.size() && i < a_to.size(); ++i) {
                if (i < a_from.size() && a_from[i] == a_to[i]) {
                    continue;
                }
                if (OverlayPlan::Occupied(a_to[i])) {
                    OverlayApi::Write(a_actor, layers[i].node, a_to[i]);
                } else {
                    OverlayApi::Clear(a_actor, layers[i].node);
                }
            }
            if (MakeupApi::IsPlayer(a_actor)) {
                OverlayReconcile::NoteOverlayEdit();  // see Push
            }
        }

        // Call before mutating g.layers or g.makeup. Anything that changes what
        // the character wears goes through this, or that change cannot be undone.
        void Remember() {
            g.undo.push_back(State::Step{ g.layers, g.makeup, g.skinCurrent });
            if (g.undo.size() > kUndoLimit) {
                g.undo.erase(g.undo.begin());
            }
            g.redo.clear();
        }

        void ApplyStep(RE::Actor* a_actor, const State::Step& a_from,
                       const State::Step& a_to) {
            ApplyDiff(a_actor, a_from.layers, a_to.layers);
            if (MakeupApi::IsPlayer(a_actor)) {
                MakeupApi::Restore(a_actor, a_from.makeup, a_to.makeup);
            }
            if (a_from.skin != a_to.skin) {
                SkinApi::Apply(a_actor, a_to.skin);
            }
        }

        void Undo(RE::Actor* a_actor) {
            if (g.undo.empty()) {
                return;
            }
            auto previous = g.undo.back();
            g.undo.pop_back();
            const State::Step from{ g.layers, g.makeup, g.skinCurrent };
            g.redo.push_back(from);
            g.layers      = previous.layers;
            g.makeup      = previous.makeup;
            g.skinCurrent = previous.skin;
            g_makeupPending = -1;
            ApplyStep(a_actor, from, previous);
        }

        void Redo(RE::Actor* a_actor) {
            if (g.redo.empty()) {
                return;
            }
            auto next = g.redo.back();
            g.redo.pop_back();
            const State::Step from{ g.layers, g.makeup, g.skinCurrent };
            g.undo.push_back(from);
            g.layers        = next.layers;
            g.makeup        = next.makeup;
            g.skinCurrent   = next.skin;
            g_makeupPending = -1;
            ApplyStep(a_actor, from, next);
        }

        [[nodiscard]] std::size_t UsedIn(OverlayPlan::Location a_location) {
            const auto& layers = Layers();
            std::size_t used   = 0;
            for (std::size_t i = 0; i < layers.size() && i < g.layers.size(); ++i) {
                if (layers[i].location == a_location && OverlayPlan::Occupied(g.layers[i])) {
                    ++used;
                }
            }
            return used;
        }

        // ---- the left pane: the layers themselves ---------------------------

        void ReorderWithin(RE::Actor* a_actor, std::size_t a_from, std::size_t a_to) {
            if (a_from == a_to || a_from >= g.layers.size() || a_to >= g.layers.size()) {
                return;
            }
            Remember();
            const auto moved = g.layers[a_from];
            if (a_from < a_to) {
                for (std::size_t i = a_from; i < a_to; ++i) {
                    g.layers[i] = g.layers[i + 1];
                }
            } else {
                for (std::size_t i = a_from; i > a_to; --i) {
                    g.layers[i] = g.layers[i - 1];
                }
            }
            g.layers[a_to] = moved;
            NoteChanged(a_to);

            const auto lo = std::min(a_from, a_to);
            const auto hi = std::max(a_from, a_to);
            for (std::size_t i = lo; i <= hi; ++i) {
                if (OverlayPlan::Occupied(g.layers[i])) {
                    Push(a_actor, i);
                } else {
                    // A slot the rotation emptied has to be told so. Leaving it
                    // is how a texture appears twice after a drag.
                    OverlayApi::Clear(a_actor, Layers()[i].node);
                }
            }
            g.selected = static_cast<int>(a_to);
        }

        // The race's word on one slot, or nothing when there is none to have
        [[nodiscard]] const RaceTint::Slot* RaceSlot(std::size_t a_index) {
            if (a_index >= g.makeupRace.size() || !g.makeupRace[a_index].known) {
                return nullptr;
            }
            const auto live =
                a_index < g.makeupLayers.size() ? g.makeupLayers[a_index].type : 0u;
            const auto* const slot = &g.makeupRace[a_index];
            return slot->type == live ? slot : nullptr;
        }

        [[nodiscard]] MakeupPlan::Category CategoryAt(std::size_t a_index) {
            const auto type =
                a_index < g.makeupLayers.size() ? g.makeupLayers[a_index].type : 0u;
            return MakeupPlan::CategoryOf(type);
        }

        [[nodiscard]] bool InMakeupLibrary(const OverlayTextures::Entry& a_entry, MakeupPlan::Category a_category);

        bool g_showEmpty = false;  // sections with nothing to put in them listed too

        // The masks the character's race carries for a makeup category, the vanilla war paints and dirt among them, which are in
        // the game's archives rather than loose, so the disk scan never finds them. Kept per category until the race's list
        // changes
        [[nodiscard]] const std::vector<OverlayTextures::Entry>& RaceArt(MakeupPlan::Category a_category) {
            static std::array<std::vector<OverlayTextures::Entry>, MakeupPlan::kCategoryCount> s_art;
            static const void*                                                               s_for  = nullptr;
            static std::size_t                                                               s_size = 0;
            if (s_for != g.makeupRace.data() || s_size != g.makeupRace.size()) {
                s_for  = g.makeupRace.data();
                s_size = g.makeupRace.size();
                for (auto& list : s_art) {
                    list.clear();
                }
                std::array<std::unordered_set<std::string>, MakeupPlan::kCategoryCount> seen;
                for (const auto& slot : g.makeupRace) {
                    if (!slot.known || slot.texture.empty()) {
                        continue;
                    }
                    const auto category = MakeupPlan::CategoryOf(slot.type);
                    if (!MakeupPlan::AllowsTexture(category)) {
                        continue;
                    }
                    std::string key = slot.texture;
                    std::ranges::transform(key, key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    const auto at = MakeupPlan::CategoryIndex(category);
                    if (!seen[at].insert(key).second) {
                        continue;
                    }
                    OverlayTextures::Entry entry;
                    entry.path     = slot.texture;
                    entry.name     = MakeupPlan::DisplayName(slot.texture);
                    entry.folder   = FUCK::Translate("$MFR_Mk_RaceArt");
                    entry.tintMask = true;
                    s_art[at].push_back(std::move(entry));
                }
                // Then every other playable race's, grouped under its name, as a war paint isn't tied to the race that ships it
                for (const auto& other : g.makeupOthers) {
                    const auto category = MakeupPlan::CategoryOf(other.slot.type);
                    if (!MakeupPlan::AllowsTexture(category)) {
                        continue;
                    }
                    std::string key = other.slot.texture;
                    std::ranges::transform(key, key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    const auto at = MakeupPlan::CategoryIndex(category);
                    if (!seen[at].insert(key).second) {
                        continue;
                    }
                    OverlayTextures::Entry entry;
                    entry.path     = other.slot.texture;
                    entry.name     = MakeupPlan::DisplayName(other.slot.texture);
                    entry.folder   = other.race;
                    entry.tintMask = true;
                    s_art[at].push_back(std::move(entry));
                }
            }
            return s_art[MakeupPlan::CategoryIndex(a_category)];
        }

        // Whether the overlays picker offers a texture for a location: its filters, but no search or favourites
        [[nodiscard]] bool OffersOverlay(const OverlayTextures::Entry& a_entry, OverlayPlan::Location a_location, bool a_showAll) {
            if (a_entry.tintMask) {
                return false;
            }
            if (a_showAll) {
                return true;
            }
            if (a_entry.maskTwin || (a_entry.warpaint && !OverlayLocations::HasLocation(a_entry.registered))) {
                return false;
            }
            const auto alphaKind = OverlayThumbs::AlphaKind(a_entry.path);
            if (alphaKind == OverlayThumbs::Alpha::kMask ||
                (alphaKind == OverlayThumbs::Alpha::kWhiteMask && !OverlayLocations::HasLocation(a_entry.registered))) {
                return false;
            }
            return OverlayLocations::Allows(a_entry.locations, a_location);
        }

        // RaceMenu's blank, which clears a layer rather than painting it, so it's no reason to list a location
        [[nodiscard]] bool IsBlankArt(const OverlayTextures::Entry& a_entry) {
            std::string name = a_entry.name;
            std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return name == "default" || name == "blank";
        }

        // Which overlay locations and makeup categories have art to pick, the bits by Location and Category. Worked out again
        // when the textures or the filter change, and each second, as thumbnails settle what an image is
        struct ArtOn {
            std::uint32_t locations{ 0 };
            std::uint32_t categories{ 0 };
        };

        [[nodiscard]] const ArtOn& ArtAvailable() {
            static ArtOn         s_art;
            static std::uint64_t s_generation = static_cast<std::uint64_t>(-1);
            static bool          s_showAll    = false;
            static double        s_at         = -1.0;
            const auto           snap         = OverlayTextures::Get();
            const bool           showAll      = Settings::GetSingleton().overlayShowAllArt;
            const std::uint64_t  generation   = snap ? snap->generation : 0;
            if (generation == s_generation && showAll == s_showAll && FUCK::GetTime() - s_at < 1.0) {
                return s_art;
            }
            s_generation = generation;
            s_showAll    = showAll;
            s_at         = FUCK::GetTime();
            s_art        = {};
            if (!snap) {
                return s_art;
            }
            for (const auto& entry : snap->entries) {
                if (IsBlankArt(entry)) {
                    continue;
                }
                for (const auto& info : OverlayPlan::kLocations) {
                    if (OffersOverlay(entry, info.location, showAll)) {
                        s_art.locations |= 1u << static_cast<std::uint32_t>(info.location);
                    }
                }
                for (const auto& info : MakeupPlan::kCategories) {
                    if (showAll || InMakeupLibrary(entry, info.category)) {
                        s_art.categories |= 1u << MakeupPlan::CategoryIndex(info.category);
                    }
                }
            }
            return s_art;
        }

        // A location or makeup category is listed when it has art to pick or something on it already
        [[nodiscard]] bool LocationListed(OverlayPlan::Location a_location, std::size_t a_used) {
            return g_showEmpty || a_used != 0 || ((ArtAvailable().locations >> static_cast<std::uint32_t>(a_location)) & 1u) != 0;
        }

        // Face slots take a colour over the race's own mask, so they always have something to do
        [[nodiscard]] bool CategoryListed(MakeupPlan::Category a_category, std::size_t a_used) {
            return g_showEmpty || a_used != 0 || !MakeupPlan::AllowsTexture(a_category) || !RaceArt(a_category).empty() ||
                   ((ArtAvailable().categories >> MakeupPlan::CategoryIndex(a_category)) & 1u) != 0;
        }

        void DrawMakeupRow(RE::Actor* a_actor, std::size_t a_index) {
            const auto type =
                a_index < g.makeupLayers.size() ? g.makeupLayers[a_index].type : 0u;
            const auto category = MakeupPlan::CategoryOf(type);
            const bool occupied = MakeupPlan::Occupied(g.makeup[a_index]);
            const bool clearable = occupied && MakeupPlan::AllowsClear(category);

            // What fills a slot, else the slot's name, so a long texture name isn't cut short behind the slot's. The slot's name
            // goes to the tooltip
            const std::string slotName{ FUCK::Translate(MakeupPlan::LabelKeyFor(type)) };
            const std::string label = occupied ? MakeupPlan::DisplayName(g.makeup[a_index].texture) : slotName;

            FUCK::PushID(static_cast<int>(a_index) + 10000);
            if (!occupied) {
                FUCK::PushStyleColor(ImGuiCol_Text, OS::ui::StyleColor(ImGuiCol_TextDisabled));
            }
            const float rowW = FUCK::GetContentRegionAvail().x;
            const float clearW =
                clearable ? OS::ui::FontSize() + OS::ui::ItemSpacing().x : 0.0f;
            if (FUCK::Selectable(label.c_str(), g.makeupSelected == static_cast<int>(a_index), 0,
                                 ImVec2(std::max(1.0f, rowW - clearW), 0.0f))) {
                SelectMakeup(static_cast<int>(a_index));
                g.narrowPicker = false;
                // A makeup row is a layer row too; the tutorial's ask is
                // satisfied by either kind.
                Tutorial::NotifyAction(Tutorial::Action::kSelectedOverlayLayer);
            }
            if (!occupied) {
                FUCK::PopStyleColor();
            }

            if (clearable && FUCK::IsItemClicked(1)) {
                Remember();
                g.makeup[a_index].strength = 0.0f;
                PushMakeup(a_actor, a_index);
            }
            if (FUCK::IsItemHovered() && occupied) {
                std::string tip = slotName + "\n" + g.makeup[a_index].texture;
                if (clearable) {
                    tip += "\n";
                    tip += FUCK::Translate("$MFR_Mk_RightClear");
                }
                FUCK::SetTooltip(tip.c_str());
            }
            if (clearable) {
                FUCK::SameLine();
                if (FUCK::Selectable(ICON_FA_XMARK, false, 0,
                                     ImVec2(OS::ui::FontSize(), 0.0f))) {
                    Remember();
                    g.makeup[a_index].strength = 0.0f;
                    PushMakeup(a_actor, a_index);
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Mk_ClearLayer"_T);
                }
            }
            FUCK::PopID();
        }

        void DrawMakeupSection(RE::Actor* a_actor, MakeupPlan::Category a_category) {
            std::vector<std::size_t> rows;
            for (std::size_t i = 0; i < g.makeup.size(); ++i) {
                if (CategoryAt(i) == a_category) {
                    rows.push_back(i);
                }
            }
            if (rows.empty()) {
                return;
            }
            const auto worn = MakeupPlan::UsedIn(g.makeup, g.makeupLayers, a_category);
            if (!CategoryListed(a_category, worn)) {
                return;
            }
            const auto header =
                std::string{ FUCK::Translate(MakeupPlan::CategoryLabelKey(a_category)) } +
                "   " + std::to_string(worn) + " / " + std::to_string(rows.size()) +
                "###ovl_mk_" + MakeupPlan::CategoryId(a_category);
            const bool open =
                FUCK::StickyHeader(header.c_str(), nullptr, -1, ImGuiTreeNodeFlags_DefaultOpen);
            if (a_category == MakeupPlan::Category::kFace && FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_Mk_FaceNote"_T);
            }
            if (!open) {
                return;
            }
            for (const auto row : rows) {
                DrawMakeupRow(a_actor, row);
            }
        }
        void DrawMakeupList(RE::Actor* a_actor) {
            const bool player = MakeupApi::IsPlayer(a_actor);
            if (!player && !g.makeupLoaded) {
                const auto header = std::string{ FUCK::Translate("$MFR_Mk_Section") } +
                                    "###ovl_loc_makeup";
                if (FUCK::StickyHeader(header.c_str())) {
                    OS::ui::TextDisabledWrapped("$MFR_Mk_PlayerOnly"_T);
                }
                return;
            }
            if (!g.makeupLoaded) {
                return;
            }

            if (g.makeup.empty()) {
                const auto header = std::string{ FUCK::Translate("$MFR_Mk_Section") } +
                                    "###ovl_loc_makeup";
                if (FUCK::StickyHeader(header.c_str(), nullptr, -1, ImGuiTreeNodeFlags_DefaultOpen)) {
                    OS::ui::TextDisabledWrapped("$MFR_Mk_NotBuilt"_T);
                }
                return;
            }

            if (MakeupApi::Fingerprint(a_actor) != g.makeupFingerprint) {
                spdlog::debug(
                    "Makeup: the tint list changed under the page, so it was re-read and the selection dropped");
                g.makeupSelected = -1;
                g_makeupPending  = -1;
                g.makeupStrengthDragging = false;
                g.makeupPosDragging      = false;
                ReadMakeup(a_actor);
            }

            const ImVec2 makeupTop = FUCK::GetCursorScreenPos();

            const auto used = MakeupPlan::UsedIn(g.makeup);
            if (used > MakeupPlan::kMaxWornLayers) {
                OS::ui::TextDisabledWrapped("$MFR_Mk_OverCeiling"_T);
            } else if (MakeupPlan::RemainingLayers(g.makeup) == 0) {
                OS::ui::TextDisabledWrapped("$MFR_Mk_AtCeiling"_T);
            }

            for (const auto& info : MakeupPlan::kCategories) {
                DrawMakeupSection(a_actor, info.category);
            }
            const ImVec2 makeupEnd = FUCK::GetCursorScreenPos();
            Tutorial::PublishAnchor(
                Tutorial::Anchor::kMakeupSections, makeupTop,
                ImVec2(makeupTop.x + FUCK::GetContentRegionAvail().x, makeupEnd.y));
        }

        void ChooseSkin(RE::Actor* a_actor, const std::string& a_packId) {
            SelectSkin();
            if (a_packId == g.skinCurrent) {
                return;
            }
            Remember();
            g.skinCurrent = a_packId;
            SkinApi::Apply(a_actor, a_packId);
        }

        [[nodiscard]] std::string SkinSourceOf(RE::Actor* a_actor, const std::string& a_packId) {
            if (!a_packId.empty()) {
                return "textures\\" + std::string{ SkinPlan::kSkinsDir } + a_packId;
            }
            const auto fit = SkinApi::Fit(a_actor);
            return fit.defaultPath.empty() ? std::string{ FUCK::Translate("$MFR_Skin_Default") }
                                           : fit.defaultPath;
        }

        void DrawSkinSection(RE::Actor* a_actor) {
            const std::string header =
                std::string{ FUCK::Translate("$MFR_Skin_Section") } + "###ovl_skin_h";
            const bool open = FUCK::StickyHeader(header.c_str(), nullptr, -1, ImGuiTreeNodeFlags_DefaultOpen);
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_Skin_SectionTip"_T);
            }
            if (!open) {
                return;
            }
            std::string shown = g.skinCurrent;
            if (shown.empty()) {
                const auto fit = SkinApi::Fit(a_actor);
                shown = fit.defaultName.empty() ? std::string{ FUCK::Translate("$MFR_Skin_Default") }
                                                : fit.defaultName;
            }
            const float rowIndent =
                FUCK::CalcTextSize((std::string(ICON_FA_GRIP_VERTICAL) + "  ").c_str()).x;
            FUCK::Indent(rowIndent);
            if (FUCK::Selectable((shown + "###ovl_skin").c_str(), SkinSelected())) {
                SelectSkin();
            }
            if (FUCK::IsItemClicked(1) && !g.skinCurrent.empty()) {
                Remember();
                g.skinCurrent.clear();
                SkinApi::Apply(a_actor, {});
            }
            if (FUCK::IsItemHovered()) {
                // The source, and how to be rid of a pack, the layer rows'
                // shape: nothing on a row says a right click does anything.
                std::string tip = SkinSourceOf(a_actor, g.skinCurrent);
                if (!g.skinCurrent.empty()) {
                    tip += "\n";
                    tip += FUCK::Translate("$MFR_Skin_RightBase");
                }
                FUCK::SetTooltip(tip.c_str());
            }
            FUCK::Unindent(rowIndent);
        }

        void DrawLayerList(RE::Actor* a_actor, bool a_narrow) {
            const auto& layers = Layers();

            if (StoreLostThePaint()) {
                OS::ui::TextDisabledWrapped("$MFR_Ovl_StoreLost"_T);
                FUCK::Spacing();
            }

            // At the top, as it changes what the whole list shows
            static_cast<void>(FUCK::Checkbox("$MFR_ShowEmpty"_T, &g_showEmpty, /*alignFar*/ false));
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_ShowEmptyTip"_T);
            }

            DrawSkinSection(a_actor);

            if (g.dragFrom >= 0 && !FUCK::IsMouseDown(0)) {
                g.dragFrom = -1;
            }

            for (const auto& info : OverlayPlan::kLocations) {
                const std::size_t used = UsedIn(info.location);
                std::size_t       total = 0;
                for (const auto& layer : layers) {
                    if (layer.location == info.location) {
                        ++total;
                    }
                }
                if (total == 0 || !LocationListed(info.location, used)) {
                    continue;
                }

                const auto header = std::string{ FUCK::Translate(info.labelKey) } + "   " +
                                    std::to_string(used) + " / " + std::to_string(total) +
                                    "###ovl_loc_" + info.id;
                const int flags = ImGuiTreeNodeFlags_DefaultOpen;
                if (!FUCK::StickyHeader(header.c_str(), nullptr, -1, flags)) {
                    continue;
                }

                for (std::size_t i = 0; i < layers.size(); ++i) {
                    if (layers[i].location != info.location) {
                        continue;
                    }
                    const bool occupied =
                        i < g.layers.size() && OverlayPlan::Occupied(g.layers[i]);

                    const auto grip = std::string(ICON_FA_GRIP_VERTICAL);
                    std::string label = grip + "  " + std::to_string(layers[i].index + 1) +
                                        ". ";
                    label += occupied ? OverlayPlan::DisplayName(g.layers[i].texture)
                                      : std::string{ FUCK::Translate("$MFR_Ovl_Empty") };

                    FUCK::PushID(static_cast<int>(i));
                    const bool inFlight = g.dragFrom == static_cast<int>(i);
                    if (!occupied || inFlight) {
                        FUCK::PushStyleColor(ImGuiCol_Text,
                                             OS::ui::StyleColor(ImGuiCol_TextDisabled));
                    }
                    const float rowW   = FUCK::GetContentRegionAvail().x;
                    const float clearW = OS::ui::FontSize() + OS::ui::ItemSpacing().x;
                    if (FUCK::Selectable(label.c_str(), g.selected == static_cast<int>(i), 0,
                                         ImVec2(std::max(1.0f, rowW - clearW), 0.0f))) {
                        SelectOverlay(static_cast<int>(i));
                        g.narrowPicker = false;
                        NoteChanged(i);
                        Tutorial::NotifyAction(Tutorial::Action::kSelectedOverlayLayer);
                    }
                    if (!occupied || inFlight) {
                        FUCK::PopStyleColor();
                    }

                    if (occupied && FUCK::IsItemClicked(1)) {
                        Remember();
                        g.layers[i] = OverlayPlan::LayerState{};
                        OverlayApi::Clear(a_actor, layers[i].node);
                        NoteChanged(i);
                    }

                    const ImVec2 rowMin = FUCK::GetItemRectMin();
                    const ImVec2 rowMax = FUCK::GetItemRectMax();

                    if (occupied &&
                        FUCK::BeginDragDropSource(
                            FUCK::DragDropFlags::kSourceNoPreviewTooltip)) {
                        const int payload = static_cast<int>(i);
                        FUCK::SetDragDropPayload(kLayerDragType, &payload, sizeof(payload));
                        g.dragFrom = static_cast<int>(i);
                        FUCK::EndDragDropSource();
                    }
                    if (FUCK::BeginDragDropTarget()) {
                        const float mid    = (rowMin.y + rowMax.y) * 0.5f;
                        const bool  before = FUCK::GetMousePos().y < mid;
                        const bool  sameLocation =
                            g.dragFrom >= 0 &&
                            g.dragFrom < static_cast<int>(layers.size()) &&
                            layers[static_cast<std::size_t>(g.dragFrom)].location ==
                                info.location;
                        if (sameLocation) {
                            const float y = before ? rowMin.y : rowMax.y;
                            const float t = std::max(2.0f, FUCK::GetResolutionScale() * 2.0f);
                            FUCK::DrawRectFilled(
                                ImVec2(rowMin.x, y - t * 0.5f),
                                ImVec2(rowMin.x + rowW, y + t * 0.5f),
                                OS::ui::StyleColor(ImGuiCol_SeparatorActive), t * 0.5f);
                        }
                        if (const auto* accepted =
                                FUCK::AcceptDragDropPayload(kLayerDragType)) {
                            int from = -1;
                            std::memcpy(&from, accepted->Data, sizeof(from));
                            if (from >= 0 && from < static_cast<int>(layers.size()) &&
                                layers[static_cast<std::size_t>(from)].location ==
                                    info.location) {
                                std::size_t to = i;
                                if (!before && to + 1 < layers.size() &&
                                    layers[to + 1].location == info.location) {
                                    ++to;
                                }
                                ReorderWithin(a_actor, static_cast<std::size_t>(from), to);
                            }
                            g.dragFrom = -1;
                        }
                        FUCK::EndDragDropTarget();
                    }

                    if (FUCK::IsItemHovered() && occupied) {
                        const std::string tip = g.layers[i].texture + "\n" +
                                                FUCK::Translate("$MFR_Ovl_RightClear");
                        FUCK::SetTooltip(tip.c_str());
                    }

                    if (occupied) {
                        FUCK::SameLine();
                        if (FUCK::Selectable(ICON_FA_XMARK, false, 0,
                                             ImVec2(OS::ui::FontSize(), 0.0f))) {
                            Remember();
                            g.layers[i] = OverlayPlan::LayerState{};
                            OverlayApi::Clear(a_actor, layers[i].node);
                            NoteChanged(i);
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip("$MFR_Ovl_ClearLayer"_T);
                        }
                    }
                    FUCK::PopID();
                }
            }

            DrawMakeupList(a_actor);

            if (a_narrow && (Selected() || MakeupSelected() || SkinSelected()) &&
                OS::ui::Button("$MFR_Ovl_ToLayer"_T).clicked) {
                g.narrowPicker = true;
            }
        }

        void DrawTransactionBar(RE::Actor* a_actor) {
            FUCK::Separator();

            OS::EditorUI::DrawHideOutfitButton();
            FUCK::SameLine();

            const bool noUndo  = g.undo.empty();
            const auto undoTxt = std::string(ICON_FA_ARROW_ROTATE_LEFT);
            FUCK::BeginDisabled(noUndo);
            const auto undoBtn = OS::ui::Button(undoTxt.c_str(), noUndo);
            if (undoBtn.clicked) {
                Undo(a_actor);
            }
            FUCK::EndDisabled();
            if (undoBtn.hovered) {
                FUCK::SetTooltip("$MFR_Ovl_Undo"_T);
            }

            FUCK::SameLine();
            const bool noRedo  = g.redo.empty();
            const auto redoTxt = std::string(ICON_FA_ARROW_ROTATE_RIGHT);
            FUCK::BeginDisabled(noRedo);
            const auto redoBtn = OS::ui::Button(redoTxt.c_str(), noRedo);
            if (redoBtn.clicked) {
                Redo(a_actor);
            }
            FUCK::EndDisabled();
            if (redoBtn.hovered) {
                FUCK::SetTooltip("$MFR_Ovl_Redo"_T);
            }

            FUCK::SameLine();
            const auto& layers = Layers();
            bool        anyUsed = false;
            for (std::size_t i = 0; i < layers.size() && i < g.layers.size(); ++i) {
                if (OverlayPlan::Occupied(g.layers[i])) {
                    anyUsed = true;
                    break;
                }
            }
            FUCK::BeginDisabled(!anyUsed);
            const auto clearBtn =
                OS::ui::Button("$MFR_Ovl_ClearAll"_T, !anyUsed);
            if (clearBtn.clicked) {
                Remember();
                for (std::size_t i = 0; i < layers.size() && i < g.layers.size(); ++i) {
                    if (!OverlayPlan::Occupied(g.layers[i])) {
                        continue;
                    }
                    g.layers[i] = OverlayPlan::LayerState{};
                    OverlayApi::Clear(a_actor, layers[i].node);
                }
            }
            FUCK::EndDisabled();
            if (clearBtn.hovered) {
                FUCK::SetTooltip("$MFR_Ovl_ClearAllTip"_T);
            }

            if (g.makeupLoaded) {
                FUCK::SameLine();
                const bool dirty = MakeupDirty();
                FUCK::BeginDisabled(!dirty);
                const auto revertBtn =
                    OS::ui::Button("$MFR_Mk_Revert"_T, !dirty);
                if (revertBtn.clicked) {
                    Remember();
                    MakeupApi::Restore(a_actor, g.makeup, g.makeupArrival);
                    g.makeup        = g.makeupArrival;
                    g_makeupPending = -1;
                }
                FUCK::EndDisabled();
                if (revertBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Mk_RevertTip"_T);
                }

                // How many makeup layers are worn, beside the makeup's own button rather than as a row in the list. Against the
                // ceiling, not the list, as the number of slots a race carries (108 on some) isn't a budget
                if (!g.makeup.empty()) {
                    const auto  used     = MakeupPlan::UsedIn(g.makeup);
                    const auto  faceUsed = MakeupPlan::UsedIn(g.makeup, g.makeupLayers, MakeupPlan::Category::kFace);
                    std::string budget   = std::string{ FUCK::Translate("$MFR_Mk_Budget") } + "  " + std::to_string(used) +
                                         " / " + std::to_string(MakeupPlan::kMaxWornLayers);
                    if (faceUsed != 0) {
                        budget += "  (" + std::to_string(faceUsed) + " " + FUCK::Translate("$MFR_Mk_BudgetFace") + ")";
                    }
                    FUCK::SameLine();
                    FUCK::AlignTextToFramePadding();
                    if (used > MakeupPlan::kMaxWornLayers) {
                        FUCK::TextColored(ImVec4(0.95f, 0.75f, 0.25f, 1.0f), "%s", budget.c_str());
                    } else {
                        FUCK::TextDisabled("%s", budget.c_str());
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Mk_BudgetTip"_T);
                    }
                }
            }
        }

        // ---- the right pane: one layer ---------------------------------------

        void DrawSearchRow(const char* a_id, std::string& a_text, const char* a_tipKey) {
            // The box takes what the checkbox leaves: its label, its square,
            // and the spacing either side.
            const char* favLabel = FUCK::Translate("$MFR_Favorites");
            const float favW = FUCK::CalcTextSize(favLabel).x + FUCK::GetFrameHeight() +
                               OS::ui::ItemSpacing().x * 3.0f;
            const float boxW = FUCK::GetContentRegionAvail().x - favW;
            FUCK::SetNextItemWidth(boxW > OS::ui::FontSize() * 4.0f ? boxW : -1.0f);
            FUCK::FilterBox(a_id, &a_text);
            if (FUCK::IsItemHovered() && a_text.empty()) {
                FUCK::SetTooltip(FUCK::Translate(a_tipKey));
            }
            FUCK::SameLine();
            (void)FUCK::Checkbox(favLabel, &g.favoritesOnly, false, false);
            if (FUCK::IsItemHovered()) {
                FUCK::SetTooltip("$MFR_FavoritesTip"_T);
            }
        }

        void DrawTexturePicker(RE::Actor* a_actor, std::size_t a_index) {
            const auto snap = OverlayTextures::Get();

            DrawSearchRow("##ovl_search", g.search, "$MFR_Ovl_Search");

            if (OverlayTextures::Scanning() && (!snap || snap->entries.empty())) {
                OS::ui::TextDisabledWrapped("$MFR_Ovl_Scanning"_T);
                return;
            }
            if (!snap || snap->entries.empty()) {
                OS::ui::TextDisabledWrapped("$MFR_Ovl_NoTextures"_T);
                return;
            }

            FUCK::BeginChild("ovl_texture_list", ImVec2(0, 0), false);

            std::string       search = g.search;
            std::transform(search.begin(), search.end(), search.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            const float side = OS::ui::FontSize() * 5.6f;

            // Filtered once and grouped, so each pack gets its own heading with
            // a properly laid out grid under it rather than one long run.
            struct Group {
                std::string                              folder;
                std::vector<const OverlayTextures::Entry*> items;
            };
            const auto location = Layers()[a_index].location;
            // The switch lives in settings, not beside the search box: the page must not fill up with controls and
            // explanations for a filter that is right nearly always
            const bool showAll = Settings::GetSingleton().overlayShowAllArt;

            std::vector<Group> placed;
            std::vector<Group> unsorted;
            std::size_t        keptOutAsMakeup = 0;
            for (const auto& entry : snap->entries) {
                if (entry.tintMask) {
                    continue;
                }
                if (!showAll && entry.maskTwin) {
                    continue;
                }
                if (!showAll && entry.warpaint &&
                    !OverlayLocations::HasLocation(entry.registered)) {
                    ++keptOutAsMakeup;
                    continue;
                }
                const auto alphaKind = OverlayThumbs::AlphaKind(entry.path);
                if (!showAll && alphaKind == OverlayThumbs::Alpha::kMask) {
                    continue;
                }
                if (!showAll && alphaKind == OverlayThumbs::Alpha::kWhiteMask &&
                    !OverlayLocations::HasLocation(entry.registered)) {
                    continue;
                }
                if (!showAll && !OverlayLocations::Allows(entry.locations, location)) {
                    continue;
                }
                if (g.favoritesOnly &&
                    !Favorites::IsFavoriteLine(Favorites::OverlayKey(entry.path))) {
                    continue;
                }
                if (!search.empty()) {
                    std::string haystack = entry.folder + " " + entry.name;
                    std::transform(haystack.begin(), haystack.end(), haystack.begin(),
                                   [](unsigned char c) {
                                       return static_cast<char>(std::tolower(c));
                                   });
                    if (haystack.find(search) == std::string::npos) {
                        continue;
                    }
                }
                auto& into =
                    OverlayLocations::Allows(entry.registered, location) ? placed : unsorted;
                if (into.empty() || into.back().folder != entry.folder) {
                    into.push_back(Group{ entry.folder, {} });
                }
                into.back().items.push_back(&entry);
            }

            {
                static std::uint64_t s_saidGeneration = 0;
                static std::size_t   s_saidKeptOut    = static_cast<std::size_t>(-1);
                if (s_saidGeneration != snap->generation || s_saidKeptOut != keptOutAsMakeup) {
                    s_saidGeneration = snap->generation;
                    s_saidKeptOut    = keptOutAsMakeup;
                    spdlog::info(
                        "OverlaysUI: {} texture(s) kept out of the overlays picker as makeup; Show all art is {}",
                                 keptOutAsMakeup, showAll ? "on" : "off");
                }
            }
            if (placed.empty() && unsorted.empty()) {
                OS::ui::TextDisabledWrapped("$MFR_Ovl_NoMatch"_T);
                FUCK::EndChild();
                return;
            }

            const auto drawGroups = [&](const std::vector<Group>& a_groups,
                                        const char*               a_band) {
            for (const auto& group : a_groups) {
                const std::string label =
                    (group.folder.empty() ? std::string{ FUCK::Translate("$MFR_Ovl_Loose") }
                                          : group.folder) +
                    "   " + std::to_string(group.items.size()) + "###ovl_pack_" + a_band +
                    group.folder;
                if (!FUCK::CollapsingHeader(label.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                    continue;
                }
                const OS::ui::HeaderIndent indent;
                PreviewCardUI::DrawCardGrid(
                    group.items.size(), side,
                    [&](std::size_t a_i, float a_fitted) {
                        const auto& entry = *group.items[a_i];
                        PreviewCardUI::PreviewCardDesc desc;
                        desc.pushId = static_cast<std::uint32_t>(
                            std::hash<std::string>{}(entry.path));
                        desc.side       = a_fitted;
                        std::string maskLabel;
                        if (entry.maskTwin) {
                            maskLabel = OS::ui::FormatF("$MFR_Ovl_MaskName"_T,
                                                        entry.name.c_str());
                        }
                        desc.name       = entry.maskTwin ? &maskLabel : &entry.name;
                        desc.nameCol    = OS::ui::Col(
                            entry.maskTwin ? OS::ui::StyleColor(ImGuiCol_TextDisabled)
                                           : OS::ui::StyleColor(ImGuiCol_Text));
                        desc.scene      = nullptr;
                        desc.flat       = true;
                        desc.flatImage  = OverlayThumbs::Texture(entry.path);
                        desc.flatFailed = OverlayThumbs::Failed(entry.path);
                        desc.selected   = g.layers[a_index].hasTexture &&
                                        g.layers[a_index].texture == entry.path;
                        const auto favKey = Favorites::OverlayKey(entry.path);
                        desc.showStar     = true;
                        desc.favourite    = Favorites::IsFavoriteLine(favKey);

                        const auto r = PreviewCardUI::DrawPreviewCard(desc);
                        if (r.favouriteAsked) {
                            Favorites::ToggleLine(favKey);
                            return;
                        }
                        if (r.clicked) {
                            Remember();
                            auto& layer      = g.layers[a_index];
                            layer.hasTexture = true;
                            layer.texture    = entry.path;
                            if (!Settings::GetSingleton().overlayKeepOffset) {
                                layer.transform = OverlayTransform::Transform{};
                            }
                            if (!layer.hasAlpha) {
                                layer.hasAlpha = true;
                                layer.alpha    = 1.0f;
                            }
                            if (!layer.hasTint) {
                                layer.hasTint = true;
                                layer.tint    = OverlayPlan::Rgb{ 255, 255, 255 };
                            }
                            Push(a_actor, a_index);
                            NoteChanged(a_index);
                            Tutorial::NotifyAction(Tutorial::Action::kPickedOverlayTexture);
                        }
                        if (r.hovered) {
                            // The path first, and then what a stencil is when
                            // that is what the card is.
                            std::string tip = entry.path;
                            if (entry.maskTwin) {
                                tip += "\n";
                                tip += "$MFR_Ovl_MaskTip"_T;
                            }
                            FUCK::SetTooltip(tip.c_str());
                        }
                    });
            }
            };

            drawGroups(placed, "p");
            if (!unsorted.empty() && !placed.empty()) {
                FUCK::Spacing();
                FUCK::Separator();
                std::size_t rest = 0;
                for (const auto& group : unsorted) {
                    rest += group.items.size();
                }
                const auto band = std::string{ FUCK::Translate("$MFR_Ovl_Unsorted") } + "   " +
                                  std::to_string(rest);
                OS::ui::TextDisabledWrapped(band.c_str());
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Ovl_UnsortedTip"_T);
                }
            }
            drawGroups(unsorted, "u");
            FUCK::EndChild();
            Tutorial::PublishAnchor(Tutorial::Anchor::kOverlayTextures,
                                    FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
        }

        // ---- the makeup half of the right pane -------------------------------

        [[nodiscard]] bool InMakeupLibrary(const OverlayTextures::Entry& a_entry,
                                           MakeupPlan::Category          a_category) {
            switch (a_category) {
            // A pack's registered war paint, or a loose or archived tint mask that isn't dirt or one of the face's own regions,
            // which is what the vanilla war paints and tattoos are
            case MakeupPlan::Category::kWarPaint: {
                if (a_entry.warpaint) {
                    return true;
                }
                if (!a_entry.tintMask) {
                    return false;
                }
                std::string name = a_entry.name;
                std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                for (const char* region : { "dirt", "lips", "cheek", "eyeliner", "eyesocket", "frownline", "nose", "chin",
                                            "neck", "forehead", "skintone", "freckle" }) {
                    if (name.find(region) != std::string::npos) {
                        return false;
                    }
                }
                return true;
            }
            case MakeupPlan::Category::kDirt: {
                if (!a_entry.tintMask) {
                    return false;
                }
                std::string name = a_entry.name;
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });
                return name.find("dirt") != std::string::npos;
            }
            default:
                return a_entry.warpaint || a_entry.tintMask;
            }
        }

        void DrawMakeupPicker(RE::Actor* a_actor, std::size_t a_index,
                              MakeupPlan::Category a_category) {
            const auto snap = OverlayTextures::Get();

            DrawSearchRow("##mk_search", g.makeupSearch, "$MFR_Ovl_Search");

            const auto& raceArt = RaceArt(a_category);
            if (raceArt.empty() && OverlayTextures::Scanning() && (!snap || snap->entries.empty())) {
                OS::ui::TextDisabledWrapped("$MFR_Ovl_Scanning"_T);
                return;
            }
            if (raceArt.empty() && (!snap || snap->entries.empty())) {
                OS::ui::TextDisabledWrapped("$MFR_Ovl_NoTextures"_T);
                return;
            }

            if (!MakeupPlan::MayWear(g.makeup, a_index)) {
                OS::ui::TextDisabledWrapped("$MFR_Mk_AtCeilingPick"_T);
            }

            FUCK::BeginChild("mk_texture_list", ImVec2(0, 0), false);

            std::string search = g.makeupSearch;
            std::transform(search.begin(), search.end(), search.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            const bool showAll = Settings::GetSingleton().overlayShowAllArt;

            struct Group {
                std::string                               folder;
                std::vector<const OverlayTextures::Entry*> items;
            };
            std::vector<Group> groups;
            // The race's own first, then the loose and registered art
            std::vector<const OverlayTextures::Entry*> candidates;
            for (const auto& entry : raceArt) {
                candidates.push_back(&entry);
            }
            if (snap) {
                for (const auto& entry : snap->entries) {
                    if (showAll || InMakeupLibrary(entry, a_category)) {
                        candidates.push_back(&entry);
                    }
                }
            }
            for (const auto* const candidate : candidates) {
                const auto& entry = *candidate;
                if (g.favoritesOnly &&
                    !Favorites::IsFavoriteLine(Favorites::OverlayKey(entry.path))) {
                    continue;
                }
                if (!search.empty()) {
                    std::string haystack = entry.folder + " " + entry.name;
                    std::transform(haystack.begin(), haystack.end(), haystack.begin(),
                                   [](unsigned char c) {
                                       return static_cast<char>(std::tolower(c));
                                   });
                    if (haystack.find(search) == std::string::npos) {
                        continue;
                    }
                }
                if (groups.empty() || groups.back().folder != entry.folder) {
                    groups.push_back(Group{ entry.folder, {} });
                }
                groups.back().items.push_back(&entry);
            }

            if (groups.empty()) {
                OS::ui::TextDisabledWrapped("$MFR_Ovl_NoMatch"_T);
                FUCK::EndChild();
                return;
            }

            const float side = OS::ui::FontSize() * 5.6f;
            for (const auto& group : groups) {
                const std::string label =
                    (group.folder.empty() ? std::string{ FUCK::Translate("$MFR_Ovl_Loose") }
                                          : group.folder) +
                    "   " + std::to_string(group.items.size()) + "###mk_pack_" + group.folder;
                if (!FUCK::CollapsingHeader(label.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                    continue;
                }
                const OS::ui::HeaderIndent indent;
                PreviewCardUI::DrawCardGrid(
                    group.items.size(), side, [&](std::size_t a_i, float a_fitted) {
                        const auto& entry = *group.items[a_i];
                        PreviewCardUI::PreviewCardDesc desc;
                        desc.pushId = static_cast<std::uint32_t>(
                            std::hash<std::string>{}("mk" + entry.path));
                        desc.side       = a_fitted;
                        desc.name       = &entry.name;
                        desc.nameCol    = OS::ui::Col(ImGuiCol_Text);
                        desc.scene      = nullptr;
                        desc.flat       = true;
                        desc.flatImage  = OverlayThumbs::Texture(entry.path);
                        desc.flatFailed = OverlayThumbs::Failed(entry.path);
                        desc.selected   = g.makeup[a_index].hasTexture &&
                                        g.makeup[a_index].texture == entry.path;
                        const auto favKey = Favorites::OverlayKey(entry.path);
                        desc.showStar     = true;
                        desc.favourite    = Favorites::IsFavoriteLine(favKey);

                        const auto r = PreviewCardUI::DrawPreviewCard(desc);
                        if (r.favouriteAsked) {
                            Favorites::ToggleLine(favKey);
                            return;
                        }
                        if (r.clicked && !MakeupPlan::MayWear(g.makeup, a_index)) {
                        } else if (r.clicked) {
                            Remember();
                            auto& layer      = g.makeup[a_index];
                            layer.hasTexture = true;
                            layer.texture    = entry.path;
                            if (!Settings::GetSingleton().overlayKeepOffset) {
                                layer.transform = OverlayTransform::Transform{};
                            }
                            if (layer.strength <= 0.0f) {
                                layer.strength = 1.0f;
                            }
                            PushMakeup(a_actor, a_index);
                            Tutorial::NotifyAction(Tutorial::Action::kPickedOverlayTexture);
                        }
                        if (r.hovered) {
                            FUCK::SetTooltip(entry.path.c_str());
                        }
                    });
            }
            FUCK::EndChild();
            Tutorial::PublishAnchor(Tutorial::Anchor::kOverlayTextures,
                                    FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
        }

        void DrawMakeupEditor(RE::Actor* a_actor) {
            const auto index    = static_cast<std::size_t>(g.makeupSelected);
            auto&      state    = g.makeup[index];
            const auto type     = index < g.makeupLayers.size() ? g.makeupLayers[index].type : 0u;
            const auto category = MakeupPlan::CategoryOf(type);

            const auto title = std::string{ FUCK::Translate(MakeupPlan::LabelKeyFor(type)) };
            FUCK::TextUnformatted(title.c_str());
            FUCK::Separator();

            float rgb[3]{ static_cast<float>(state.tint.r) / 255.0f,
                          static_cast<float>(state.tint.g) / 255.0f,
                          static_cast<float>(state.tint.b) / 255.0f };
            const auto toBytes = [&](const float a_rgb[3]) {
                return OverlayPlan::Rgb{
                    static_cast<std::uint8_t>(std::clamp(a_rgb[0], 0.0f, 1.0f) * 255.0f),
                    static_cast<std::uint8_t>(std::clamp(a_rgb[1], 0.0f, 1.0f) * 255.0f),
                    static_cast<std::uint8_t>(std::clamp(a_rgb[2], 0.0f, 1.0f) * 255.0f)
                };
            };

            // Under a Colour section with its labels in one column, as the overlay layers have, so the two pages read alike
            const float widgetX = [] {
                float w = 0.0f;
                for (const char* key : { "$MFR_Ovl_Tint", "$MFR_Mk_Strength" }) {
                    w = std::max(w, FUCK::CalcTextSize(FUCK::Translate(key)).x);
                }
                return w + OS::ui::ItemSpacing().x * 3.0f;
            }();
            const auto label = [&](const char* a_text) {
                FUCK::AlignTextToFramePadding();
                const float x = FUCK::GetCursorPos().x;
                FUCK::TextUnformatted(a_text);
                FUCK::SameLine(x + widgetX);
                FUCK::SetNextItemWidth(-1.0f);
            };
            const auto colourHeader = std::string{ FUCK::Translate("$MFR_Ovl_ColourHeader") } + "   " +
                                      OS::ui::FormatF("%.0f%%", state.strength * 100.0f) + "###mk_colour";
            if (FUCK::CollapsingHeader(colourHeader.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                const OS::ui::HeaderIndent colourIndent;
                label("$MFR_Ovl_Tint"_T);
                // The hex field, then the Dye page's picker under it, either changing the colour
                bool tinted = FUCK::ColorEdit3("##mk_tint", rgb,
                                               ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_PickerHueBar);
                tinted |= OS::EditorUI::DrawColourPicker("mk_pick", rgb);
                if (tinted) {
                    if (!g.hexEditing) {
                        g.hexEditing = true;
                        Remember();
                    }
                    state.tint = toBytes(rgb);
                    PushMakeup(a_actor, index);
                }
                if (g.hexEditing && !FUCK::IsAnyItemActive()) {
                    g.hexEditing = false;
                }

                float strength = state.strength;
                label("$MFR_Mk_Strength"_T);
                const bool mayWear = MakeupPlan::MayWear(g.makeup, index);
                if (FUCK::SliderFloat("##mk_strength", &strength, 0.0f, 1.0f, "%.2f")) {
                    if (!mayWear && strength > 0.0f) {
                        strength = 0.0f;
                    }
                    if (!g.makeupStrengthDragging) {
                        g.makeupStrengthDragging = true;
                        Remember();
                    }
                    state.strength = MakeupPlan::ClampStrength(strength);
                    QueueMakeup(index);
                }
                if (FUCK::IsItemDeactivatedAfterEdit()) {
                    g.makeupStrengthDragging = false;
                    FlushMakeup(a_actor);
                }
                if (FUCK::IsItemHovered()) {
                    FUCK::SetTooltip("$MFR_Mk_StrengthTip"_T);
                }
            }

            const auto* const raceSlot = RaceSlot(index);
            if (raceSlot && (raceSlot->hasTint || !raceSlot->texture.empty())) {
                const auto resetBtn = OS::ui::Button("$MFR_Mk_Reset"_T);
                if (resetBtn.clicked) {
                    Remember();
                    if (raceSlot->hasTint) {
                        state.tint = raceSlot->tint;
                    }
                    if (!raceSlot->texture.empty()) {
                        state.hasTexture = true;
                        state.texture    = raceSlot->texture;
                    }
                    PushMakeup(a_actor, index);
                }
                if (resetBtn.hovered) {
                    FUCK::SetTooltip("$MFR_Mk_ResetTip"_T);
                }
            }
            // Under the controls, so swapping between slots doesn't move them
            if (category == MakeupPlan::Category::kFace) {
                OS::ui::TextDisabledWrapped("$MFR_Mk_FaceSlotNote"_T);
            }

            if (!MakeupPlan::AllowsTexture(category)) {
                return;
            }

            if (MakeupPlan::Occupied(state)) {
                FUCK::PushID("mk_pos");
                const bool moved = !OverlayTransform::IsIdentity(state.transform);
                const auto header =
                    std::string{ FUCK::Translate("$MFR_Ovl_Position") } + "   " +
                    std::string{ FUCK::Translate(moved ? "$MFR_Ovl_PositionMoved"
                                                       : "$MFR_Ovl_PositionAsIs") } +
                    "###mk_pos";
                if (FUCK::CollapsingHeader(header.c_str())) {
                    const OS::ui::HeaderIndent indent;
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Mk_PositionTip"_T);
                    }
                    auto&      t      = state.transform;
                    const auto slider = [&](const char* a_id, const char* a_labelKey,
                                            const char* a_tipKey, float& a_value, float a_min,
                                            float a_max, const char* a_fmt) {
                        FUCK::AlignTextToFramePadding();
                        FUCK::TextUnformatted(FUCK::Translate(a_labelKey));
                        FUCK::SameLine();
                        FUCK::SetNextItemWidth(-1.0f);
                        if (FUCK::SliderFloat(a_id, &a_value, a_min, a_max, a_fmt)) {
                            // One step per gesture, taken when it starts, the
                            // rule every control on this page holds.
                            if (!g.makeupPosDragging) {
                                g.makeupPosDragging = true;
                                Remember();
                            }
                            // Quantised as it goes, so a live drag reuses baked files
                            t = OverlayTransform::Quantise(OverlayTransform::Clamp(t));
                            QueueMakeup(index);
                        }
                        if (FUCK::IsItemDeactivatedAfterEdit()) {
                            g.makeupPosDragging = false;
                            t                   = OverlayTransform::Quantise(t);
                            QueueMakeup(index);
                            FlushMakeup(a_actor);
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip(FUCK::Translate(a_tipKey));
                        }
                    };
                    slider("##mk_pos_x", "$MFR_Ovl_OffsetX", "$MFR_Mk_OffsetXTip", t.offsetX,
                           OverlayTransform::kOffsetMin, OverlayTransform::kOffsetMax, "%.3f");
                    slider("##mk_pos_y", "$MFR_Ovl_OffsetY", "$MFR_Ovl_OffsetYTip", t.offsetY,
                           OverlayTransform::kOffsetMin, OverlayTransform::kOffsetMax, "%.3f");
                    slider("##mk_pos_s", "$MFR_Ovl_Scale", "$MFR_Ovl_ScaleTip", t.scale,
                           OverlayTransform::kScaleMin, OverlayTransform::kScaleMax, "%.2fx");
                    slider("##mk_pos_r", "$MFR_Ovl_Rotation", "$MFR_Ovl_RotationTip",
                           t.rotationDeg, OverlayTransform::kRotMin, OverlayTransform::kRotMax,
                           "%.0f");
                    if (FUCK::Checkbox("$MFR_Ovl_KeepOffset"_T,
                                       &Settings::GetSingleton().overlayKeepOffset)) {
                        Settings::GetSingleton().Save();
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Ovl_KeepOffsetTip"_T);
                    }
                    FUCK::BeginDisabled(!moved);
                    if (OS::ui::Button("$MFR_Ovl_PositionReset"_T).clicked && moved) {
                        Remember();
                        t = OverlayTransform::Transform{};
                        QueueMakeup(index);
                        FlushMakeup(a_actor);
                    }
                    FUCK::EndDisabled();
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Mk_PositionResetTip"_T);
                    }
                }
                FUCK::PopID();
            }

            FUCK::Spacing();
            FUCK::Separator();
            DrawMakeupPicker(a_actor, index, category);
        }

        void DrawSkinEditor(RE::Actor* a_actor) {
            FUCK::TextUnformatted("$MFR_Skin_Section"_T);
            FUCK::Separator();
            if (!SkinApi::Available()) {
                OS::ui::TextDisabledWrapped(FUCK::Translate(SkinApi::UnavailableKey()));
                return;
            }

            const auto snap = SkinPacks::Get();
            const auto fit = SkinApi::Fit(a_actor);

            DrawSearchRow("##skin_search", g.skinSearch, "$MFR_Skin_Search");
            std::string search = g.skinSearch;
            std::transform(search.begin(), search.end(), search.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            std::vector<std::string> parts;
            if (const auto body = Mannequin::BodyPath(); !body.empty()) {
                parts.push_back(body);
            }
            for (auto& extra : Mannequin::SubjectExtras()) {
                parts.push_back(std::move(extra));
            }

            struct Card {
                const SkinPlan::Pack* pack{ nullptr };
                std::string           name;
                bool                  missing{ false };
                bool                  rival{ false };
                bool                  linked{ false };  // the scan already hard linked it
                std::string           mod;  // the folder name, without the suffix
                std::size_t           waiting{ 0 };
            };
            std::vector<Card> cards;
            const std::string baseName =
                fit.defaultName.empty() ? std::string{ FUCK::Translate("$MFR_Skin_Default") }
                                        : fit.defaultName;
            {
                const bool worn = g.skinCurrent.empty();
                bool       show = worn;
                if (!worn) {
                    show = !(g.favoritesOnly &&
                             !Favorites::IsFavoriteLine(
                                 Favorites::SkinKey(SkinPlan::kBaseSkinId)));
                    if (show && !search.empty()) {
                        std::string hay = baseName;
                        std::transform(hay.begin(), hay.end(), hay.begin(),
                                       [](unsigned char c) {
                                           return static_cast<char>(std::tolower(c));
                                       });
                        show = hay.find(search) != std::string::npos;
                    }
                }
                if (show) {
                    cards.push_back(Card{ nullptr, baseName, false });
                }
            }
            if (!g.skinCurrent.empty() && !SkinPacks::Find(*snap, g.skinCurrent)) {
                cards.push_back(Card{ nullptr, g.skinCurrent, true });
            }
            const bool showAll = Settings::GetSingleton().overlayShowAllArt;
            std::size_t hiddenForBody = 0;
            for (const auto& pack : snap->packs) {
                const bool worn = pack.id == g.skinCurrent;
                if (!worn && !showAll && !SkinPlan::Fits(pack, fit.names)) {
                    ++hiddenForBody;
                    continue;
                }
                if (!worn && g.favoritesOnly &&
                    !Favorites::IsFavoriteLine(Favorites::SkinKey(pack.id))) {
                    continue;
                }
                if (!worn && !search.empty()) {
                    std::string hay = pack.id;
                    std::transform(hay.begin(), hay.end(), hay.begin(),
                                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (hay.find(search) == std::string::npos) {
                        continue;
                    }
                }
                Card card{ &pack, pack.id, false };
                card.waiting = SkinRivals::FreshLinks(pack.id);
                cards.push_back(std::move(card));
            }
            const auto rivals = SkinRivals::Get();
            if (rivals) {
                for (const auto& rival : rivals->rivals) {
                    if (SkinPacks::Find(*snap, rival.mod)) {
                        continue;
                    }
                    if (_stricmp(rival.mod.c_str(), baseName.c_str()) == 0) {
                        continue;
                    }
                    if (g.favoritesOnly) {
                        continue;
                    }
                    if (!search.empty()) {
                        std::string hay = rival.mod;
                        std::transform(hay.begin(), hay.end(), hay.begin(),
                                       [](unsigned char c) {
                                           return static_cast<char>(std::tolower(c));
                                       });
                        if (hay.find(search) == std::string::npos) {
                            continue;
                        }
                    }
                    Card card;
                    card.mod    = rival.mod;
                    card.rival  = true;
                    card.linked = SkinRivals::Linked(rival.mod);
                    card.name   = rival.mod + " " +
                                  std::string{ card.linked
                                                   ? FUCK::Translate("$MFR_Skin_RivalLinkedSuffix")
                                                   : FUCK::Translate("$MFR_Skin_RivalSuffix") };
                    cards.push_back(std::move(card));
                }
            }
            if (snap->packs.empty() && (!rivals || rivals->rivals.empty())) {
                OS::ui::TextDisabledWrapped(SkinPacks::Scanning() ? "$MFR_Skin_Scanning"_T
                                                                  : "$MFR_Skin_NoPacks"_T);
            }
            if (rivals && !rivals->Usable() && !SkinRivals::Scanning()) {
                OS::ui::TextDisabledWrapped(fit.ownFileUnderneath ? "$MFR_Skin_RivalsOwnFile"_T
                                                                  : "$MFR_Skin_RivalsMO2"_T);
            }
            if (g.skinLinkFailed) {
                OS::ui::TextDisabledWrapped("$MFR_Skin_RivalFailed"_T);
            }
            if (hiddenForBody != 0) {
                static std::size_t s_saidFor = static_cast<std::size_t>(-1);
                if (s_saidFor != hiddenForBody) {
                    s_saidFor = hiddenForBody;
                    spdlog::info(
                        "OverlaysUI: {} skin pack(s) hidden, as none match this character's skin ({} live name(s))",
                                 hiddenForBody, fit.names.size());
                }
            }

            const float side = OS::ui::FontSize() * 5.6f;

            FUCK::BeginChild("skin_cards", ImVec2(0, 0), false);
            PreviewCardUI::DrawCardGrid(
                cards.size(), side, [&](std::size_t a_i, float a_fitted) {
                    const auto& card = cards[a_i];
                    const auto scene = SkinCardScene::Build(parts, card.pack);
                    PreviewCardUI::PreviewCardDesc desc;
                    desc.pushId = static_cast<std::uint32_t>(
                        (PreviewGrid::Fnv1a64(card.name) ^
                         (static_cast<std::uint64_t>(a_i) * 0x9E3779B97F4A7C15ull)) &
                        0xFFFFFFFFull);
                    desc.side    = a_fitted;
                    desc.name    = &card.name;
                    desc.nameCol = OS::ui::Col(ImGuiCol_Text);
                    desc.scene   = (card.missing || card.rival || parts.empty()) ? nullptr
                                                                                 : &scene;
                    static const std::string kRestart = ICON_FA_ARROW_ROTATE_RIGHT;
                    desc.emptyGlyph = (card.rival && card.linked) ? kRestart.c_str() : nullptr;
                    desc.needsRestart = card.waiting != 0;
                    desc.selected = card.missing  ? true
                                    : card.rival  ? false
                                    : card.pack   ? card.pack->id == g.skinCurrent
                                                  : g.skinCurrent.empty();
                    const std::string favKey =
                        (card.missing || card.rival) ? std::string{}
                        : card.pack                  ? Favorites::SkinKey(card.pack->id)
                                                     : Favorites::SkinKey(SkinPlan::kBaseSkinId);
                    desc.showStar  = !card.missing && !card.rival;
                    desc.favourite = !favKey.empty() && Favorites::IsFavoriteLine(favKey);
                    const auto r = PreviewCardUI::DrawPreviewCard(desc);
                    if (r.favouriteAsked && !favKey.empty()) {
                        Favorites::ToggleLine(favKey);
                        return;
                    }
                    if (r.clicked && card.rival) {
                        if (card.linked) {
                            return;
                        }
                        std::string why;
                        if (SkinRivals::Link(card.mod, why) == 0) {
                            spdlog::warn("OverlaysUI: could not link '{}': {}.", card.mod, why);
                            g.skinLinkFailed = true;
                            EditorStyle::PlayUISound("UIMenuCancel");
                        } else {
                            g.skinLinkFailed = false;
                        }
                        return;
                    }
                    if (r.clicked && !card.missing) {
                        ChooseSkin(a_actor, card.pack ? card.pack->id : std::string{});
                    }
                    if (r.hovered) {
                        std::string tip;
                        if (r.nameTrimmed) {
                            tip = card.name;
                            tip += '\n';
                        }
                        if (card.missing) {
                            tip += "$MFR_Skin_MissingTip"_T;
                            FUCK::SetTooltip(tip.c_str());
                        } else if (card.rival) {
                            tip += card.linked ? "$MFR_Skin_RivalLinkedTip"_T
                                               : "$MFR_Skin_RivalTip"_T;
                            FUCK::SetTooltip(tip.c_str());
                        } else {
                            if (card.waiting != 0) {
                                tip += "$MFR_Skin_PartialTip"_T;
                                tip += '\n';
                            }
                            tip += SkinSourceOf(a_actor,
                                                card.pack ? card.pack->id : std::string{});
                            FUCK::SetTooltip(tip.c_str());
                        }
                    }
                });
            FUCK::EndChild();
        }

        void DrawLayerEditor(RE::Actor* a_actor, bool a_narrow) {
            if (a_narrow && OS::ui::Button("$MFR_Ovl_ToLayers"_T).clicked) {
                g.narrowPicker = false;
            }
            if (SkinSelected()) {
                DrawSkinEditor(a_actor);
                return;
            }
            if (MakeupSelected()) {
                DrawMakeupEditor(a_actor);
                return;
            }
            if (!Selected()) {
                EditorNotice::DrawCentred({ FUCK::Translate("$MFR_Ovl_PickLayer"),
                                            FUCK::Translate("$MFR_Ovl_PickLayer2") });
                return;
            }
            const auto  index = static_cast<std::size_t>(g.selected);
            const auto& layer = Layers()[index];
            auto&       state = g.layers[index];

            const auto title = std::string{ FUCK::Translate(
                                   OverlayPlan::kLocations[OverlayPlan::Slot(layer.location)]
                                       .labelKey) } +
                               "  " + std::to_string(layer.index + 1);
            FUCK::TextUnformatted(title.c_str());
            FUCK::Separator();

            // ---- colour and alpha, the two controls a layer always has ------

            float rgb[3]{ static_cast<float>(state.tint.r) / 255.0f,
                          static_cast<float>(state.tint.g) / 255.0f,
                          static_cast<float>(state.tint.b) / 255.0f };
            const auto toBytes = [&](const float a_rgb[3]) {
                return OverlayPlan::Rgb{
                    static_cast<std::uint8_t>(std::clamp(a_rgb[0], 0.0f, 1.0f) * 255.0f),
                    static_cast<std::uint8_t>(std::clamp(a_rgb[1], 0.0f, 1.0f) * 255.0f),
                    static_cast<std::uint8_t>(std::clamp(a_rgb[2], 0.0f, 1.0f) * 255.0f)
                };
            };

            // Colour and glow as two sections whose widgets start at one column,
            // clear of the longest label, so the four rows line up
            const float widgetX = [] {
                float w = 0.0f;
                for (const char* key : { "$MFR_Ovl_Tint", "$MFR_Ovl_Alpha", "$MFR_Ovl_GlowColour", "$MFR_Ovl_GlowStrength" }) {
                    w = std::max(w, FUCK::CalcTextSize(FUCK::Translate(key)).x);
                }
                return w + OS::ui::ItemSpacing().x * 3.0f;
            }();
            const auto label = [&](const char* a_text) {
                FUCK::AlignTextToFramePadding();
                const float x = FUCK::GetCursorPos().x;
                FUCK::TextUnformatted(a_text);
                FUCK::SameLine(x + widgetX);
                FUCK::SetNextItemWidth(-1.0f);
            };

            const auto colourHeader = std::string{ FUCK::Translate("$MFR_Ovl_ColourHeader") } + "   " +
                                      OS::ui::FormatF("%.0f%%", state.alpha * 100.0f) + "###ovl_colour";
            if (FUCK::CollapsingHeader(colourHeader.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                const OS::ui::HeaderIndent colourIndent;
                label("$MFR_Ovl_Tint"_T);
                bool tinted = FUCK::ColorEdit3("##ovl_tint", rgb,
                                               ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_PickerHueBar);
                tinted |= OS::EditorUI::DrawColourPicker("ovl_pick", rgb);
                if (tinted) {
                    if (!g.hexEditing) {
                        g.hexEditing = true;
                        Remember();
                    }
                    state.hasTint = true;
                    state.tint    = toBytes(rgb);
                    Push(a_actor, index);
                }
                if (g.hexEditing && !FUCK::IsAnyItemActive()) {
                    g.hexEditing = false;
                }

                float alpha = state.alpha;
                label("$MFR_Ovl_Alpha"_T);
                if (FUCK::SliderFloat("##ovl_alpha", &alpha, 0.0f, 1.0f, "%.2f")) {
                    // The step is taken when the drag starts, before the value
                    // moves, as ShapeUI does for every shape slider.
                    if (!g.alphaDragging) {
                        g.alphaDragging = true;
                        Remember();
                    }
                    state.hasAlpha = true;
                    state.alpha    = OverlayPlan::ClampAlpha(alpha);
                    Push(a_actor, index);
                }
                if (FUCK::IsItemDeactivatedAfterEdit()) {
                    g.alphaDragging = false;
                }
            }

            {
                const auto header =
                    std::string{ FUCK::Translate("$MFR_Ovl_Glow") } + "   " +
                    (state.glowStrength > 0.0f
                         ? OS::ui::FormatF("%.0f%%",
                                           OverlayPlan::GlowPercent(state.glowStrength))
                         : std::string{ FUCK::Translate("$MFR_Ovl_GlowOff") }) +
                    "###ovl_glow";
                if (FUCK::CollapsingHeader(header.c_str())) {
                    const OS::ui::HeaderIndent indent;
                    float glowRgb[3]{ static_cast<float>(state.glow.r) / 255.0f,
                                      static_cast<float>(state.glow.g) / 255.0f,
                                      static_cast<float>(state.glow.b) / 255.0f };
                    label("$MFR_Ovl_GlowColour"_T);
                    if (FUCK::ColorEdit3("##ovl_glow_col", glowRgb,
                                         ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_PickerHueBar)) {
                        if (!g.glowHexEditing) {
                            g.glowHexEditing = true;
                            Remember();
                        }
                        state.glow = toBytes(glowRgb);
                        Push(a_actor, index);
                    }
                    if (g.glowHexEditing && !FUCK::IsAnyItemActive()) {
                        g.glowHexEditing = false;
                    }
                    float percent = OverlayPlan::GlowPercent(state.glowStrength);
                    label("$MFR_Ovl_GlowStrength"_T);
                    if (FUCK::SliderFloat("##ovl_glow_mult", &percent, 0.0f, 100.0f,
                                          "%.0f%%")) {
                        if (!g.glowDragging) {
                            g.glowDragging = true;
                            Remember();
                        }
                        state.glowStrength = OverlayPlan::GlowFromPercent(percent);
                        Push(a_actor, index);
                    }
                    if (FUCK::IsItemDeactivatedAfterEdit()) {
                        g.glowDragging = false;
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Ovl_GlowStrengthTip"_T);
                    }
                }
            }

            constexpr bool kFinishSectionShown = false;
            if constexpr (kFinishSectionShown) {
                const auto header =
                    std::string{ FUCK::Translate("$MFR_Ovl_Finish") } + "   " +
                    (state.hasFinish
                         ? OS::ui::FormatF("%.0f%%", OverlayPlan::GlossPercent(state.gloss))
                         : std::string{ FUCK::Translate("$MFR_Ovl_FinishSkin") }) +
                    "###ovl_finish";
                if (FUCK::CollapsingHeader(header.c_str())) {
                    const OS::ui::HeaderIndent indent;
                    float glossPct = OverlayPlan::GlossPercent(state.gloss);
                    FUCK::AlignTextToFramePadding();
                    FUCK::TextUnformatted("$MFR_Ovl_FinishGloss"_T);
                    FUCK::SameLine();
                    FUCK::SetNextItemWidth(-1.0f);
                    if (FUCK::SliderFloat("##ovl_gloss", &glossPct, 0.0f, 100.0f, "%.0f%%")) {
                        if (!g.finishDragging) {
                            g.finishDragging = true;
                            Remember();
                        }
                        state.hasFinish = true;
                        state.gloss     = OverlayPlan::GlossFromPercent(glossPct);
                        Push(a_actor, index);
                    }
                    if (FUCK::IsItemDeactivatedAfterEdit()) {
                        g.finishDragging = false;
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Ovl_FinishGlossTip"_T);
                    }

                    float specular = state.specular;
                    FUCK::AlignTextToFramePadding();
                    FUCK::TextUnformatted("$MFR_Ovl_FinishSpecular"_T);
                    FUCK::SameLine();
                    FUCK::SetNextItemWidth(-1.0f);
                    if (FUCK::SliderFloat("##ovl_specular", &specular, 0.0f,
                                          OverlayPlan::kSpecularMax, "%.1f")) {
                        if (!g.finishDragging) {
                            g.finishDragging = true;
                            Remember();
                        }
                        state.hasFinish = true;
                        state.specular  = OverlayPlan::ClampSpecular(specular);
                        Push(a_actor, index);
                    }
                    if (FUCK::IsItemDeactivatedAfterEdit()) {
                        g.finishDragging = false;
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Ovl_FinishSpecularTip"_T);
                    }

                    FUCK::BeginDisabled(!state.hasFinish);
                    const auto resetFinish = OS::ui::Button("$MFR_Ovl_FinishReset"_T);
                    FUCK::EndDisabled();
                    if (resetFinish.clicked && state.hasFinish) {
                        Remember();
                        state.hasFinish = false;
                        state.gloss     = OverlayPlan::kDefaultGloss;
                        state.specular  = OverlayPlan::kDefaultSpecular;
                        Push(a_actor, index);
                    }
                    if (resetFinish.hovered) {
                        FUCK::SetTooltip("$MFR_Ovl_FinishResetTip"_T);
                    }
                }
            }

            if (OverlayPlan::Occupied(state)) {
                const bool moved = !OverlayTransform::IsIdentity(state.transform);
                const auto header =
                    std::string{ FUCK::Translate("$MFR_Ovl_Position") } + "   " +
                    std::string{ FUCK::Translate(moved ? "$MFR_Ovl_PositionMoved"
                                                       : "$MFR_Ovl_PositionAsIs") } +
                    "###ovl_pos";
                if (FUCK::CollapsingHeader(header.c_str())) {
                    const OS::ui::HeaderIndent indent;
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Ovl_PositionTip"_T);
                    }
                    auto& t        = state.transform;
                    bool  changed  = false;
                    bool  released = false;
                    const auto slider = [&](const char* a_id, const char* a_labelKey,
                                            const char* a_tipKey, float& a_value, float a_min,
                                            float a_max, const char* a_fmt) {
                        FUCK::AlignTextToFramePadding();
                        FUCK::TextUnformatted(FUCK::Translate(a_labelKey));
                        FUCK::SameLine();
                        FUCK::SetNextItemWidth(-1.0f);
                        if (FUCK::SliderFloat(a_id, &a_value, a_min, a_max, a_fmt)) {
                            // The step is taken when the gesture starts, the
                            // rule every slider on this page holds.
                            if (!g.posDragging) {
                                g.posDragging = true;
                                Remember();
                            }
                            changed = true;
                        }
                        if (FUCK::IsItemDeactivatedAfterEdit()) {
                            released = true;
                        }
                        if (FUCK::IsItemHovered()) {
                            FUCK::SetTooltip(FUCK::Translate(a_tipKey));
                        }
                    };
                    slider("##ovl_pos_x", "$MFR_Ovl_OffsetX", "$MFR_Ovl_OffsetXTip", t.offsetX,
                           OverlayTransform::kOffsetMin, OverlayTransform::kOffsetMax, "%.3f");
                    slider("##ovl_pos_y", "$MFR_Ovl_OffsetY", "$MFR_Ovl_OffsetYTip", t.offsetY,
                           OverlayTransform::kOffsetMin, OverlayTransform::kOffsetMax, "%.3f");
                    slider("##ovl_pos_s", "$MFR_Ovl_Scale", "$MFR_Ovl_ScaleTip", t.scale,
                           OverlayTransform::kScaleMin, OverlayTransform::kScaleMax, "%.2fx");
                    slider("##ovl_pos_r", "$MFR_Ovl_Rotation", "$MFR_Ovl_RotationTip",
                           t.rotationDeg, OverlayTransform::kRotMin, OverlayTransform::kRotMax,
                           "%.0f");
                    if (changed) {
                        t = OverlayTransform::Clamp(t);
                        OverlayBake::Preview(a_actor->GetHandle(), layer.node, state.texture, t);
                    }
                    if (released) {
                        g.posDragging = false;
                        t             = OverlayTransform::Quantise(t);
                        Push(a_actor, index);
                    }
                    if (FUCK::Checkbox("$MFR_Ovl_KeepOffset"_T,
                                       &Settings::GetSingleton().overlayKeepOffset)) {
                        Settings::GetSingleton().Save();
                    }
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Ovl_KeepOffsetTip"_T);
                    }
                    FUCK::BeginDisabled(!moved);
                    if (OS::ui::Button("$MFR_Ovl_PositionReset"_T).clicked && moved) {
                        Remember();
                        t = OverlayTransform::Transform{};
                        Push(a_actor, index);
                    }
                    FUCK::EndDisabled();
                    if (FUCK::IsItemHovered()) {
                        FUCK::SetTooltip("$MFR_Ovl_PositionResetTip"_T);
                    }
                }
            }

            FUCK::Spacing();
            FUCK::Separator();
            DrawTexturePicker(a_actor, index);
        }

        // ---- why the page cannot work, when it cannot ------------------------

        [[nodiscard]] const char* UnavailableKey() {
            switch (OverlayApi::GetStatus()) {
                case OverlayApi::Status::kTooOld:
                    return "$MFR_Ovl_TooOld";
                case OverlayApi::Status::kNoOverlay:
                case OverlayApi::Status::kNoOverride:
                    return "$MFR_Ovl_Missing";
                case OverlayApi::Status::kOverlaysDisabled:
                    return "$MFR_Ovl_Disabled";
                case OverlayApi::Status::kNotRequested:
                case OverlayApi::Status::kNoMessaging:
                case OverlayApi::Status::kRaceMenuAbsent:
                case OverlayApi::Status::kReady:
                    break;
            }
            return "$MFR_Ovl_NoRaceMenu";
        }
    }  // namespace

    const char* SelectedOverlayNode() {
        if (!Selected()) {
            return "";
        }
        return Layers()[static_cast<std::size_t>(g.selected)].node.c_str();
    }

    std::string TakeChangedNode() {
        std::string out;
        out.swap(g.changedNode);
        return out;
    }

    std::string ShotSelectionKey() {
        if (MakeupSelected()) {
            return "mk:" + std::to_string(g.makeupSelected);
        }
        if (SkinSelected()) {
            return "skin";
        }
        if (!Selected()) {
            return "ovl:none";
        }
        return "ovl:" + std::to_string(g.selected);
    }

    const char* ShotNode() {
        if (MakeupSelected()) {
            return "NPC Head [Head]";
        }
        // A skin is the whole body, so it takes the body overlays' shot: the
        // torso, framed loosely enough to read the arms too.
        if (SkinSelected()) {
            return "NPC Spine2 [Spn2]";
        }
        if (!Selected()) {
            return "";
        }
        switch (Layers()[static_cast<std::size_t>(g.selected)].location) {
            case OverlayPlan::Location::kFace:
                return "NPC Head [Head]";
            case OverlayPlan::Location::kBody:
                return "NPC Spine2 [Spn2]";
            case OverlayPlan::Location::kHands:
                return "NPC R Hand [RHnd]";
            // The calf, as the Outfits page frames feet, so the shot reaches down to the soles
            case OverlayPlan::Location::kFeet:
                return "NPC L Calf [LClf]";
        }
        return "";
    }

    float ShotCloseness() {
        if (MakeupSelected()) {
            return 0.95f;
        }
        if (SkinSelected()) {
            return 0.3f;  // the body overlays' own closeness, for the same shot
        }
        if (!Selected()) {
            return -1.0f;
        }
        switch (Layers()[static_cast<std::size_t>(g.selected)].location) {
            case OverlayPlan::Location::kFace:
                return 0.85f;
            case OverlayPlan::Location::kBody:
                return 0.3f;
            case OverlayPlan::Location::kHands:
                return 0.8f;
            case OverlayPlan::Location::kFeet:
                return 0.46f;
        }
        return -1.0f;
    }

    void OnOpen(RE::Actor* a_actor) {
        g.loaded        = false;
        g.favoritesOnly = false;  // session-local, off each open, as the editor's is
        if (OverlayApi::Available()) {
            EnsureLoaded(a_actor);
        }
    }

    void Draw(RE::Actor* a_actor) {
        if (!OverlayApi::Available()) {
            OS::ui::TextDisabledWrapped(FUCK::Translate(UnavailableKey()));
            return;
        }
        if (!a_actor) {
            OS::ui::TextDisabledWrapped("$MFR_Ovl_NoTarget"_T);
            return;
        }
        EnsureLoaded(a_actor);

        const bool narrow = BodyStudioLayout::UseCompact(
            FUCK::GetInputDevice() == FUCK::InputDevice::kGamepad,
            FUCK::GetContentRegionAvail().x, OS::ui::FontSize());
        // The bar's room, taken before the panes are sized and fitted to the bar once it's drawn
        static OS::ui::FooterFit s_footer;
        const float              footerH = s_footer.Height();
        const float bodyH = std::max(1.0f, FUCK::GetContentRegionAvail().y - footerH);

        if (narrow) {
            if (g.narrowPicker) {
                FUCK::BeginChild("ovl_workbench_compact", ImVec2(0, bodyH), true);
                DrawLayerEditor(a_actor, true);
                FUCK::EndChild();
            } else {
                FUCK::BeginStickyList("ovl_workbench_compact", ImVec2(0, bodyH), true);
                DrawLayerList(a_actor, true);
                FUCK::EndStickyList();
            }
            if (g.narrowPicker) {
                Tutorial::PublishAnchor(Tutorial::Anchor::kOverlayTextures,
                                        FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
            } else {
                Tutorial::PublishAnchor(Tutorial::Anchor::kOverlayLayers,
                                        FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
            }
        } else {
            const float gap    = OS::ui::ItemSpacing().x;
            const float width  = FUCK::GetContentRegionAvail().x;
            const float listW  = BodyStudioLayout::LibraryWidth(width, OS::ui::FontSize());
            FUCK::BeginStickyList("ovl_layers", ImVec2(listW, bodyH), true);
            DrawLayerList(a_actor, false);
            FUCK::EndStickyList();
            // The whole left pane. The tutorial's first cards are about the
            // list as a thing, so the child's own rect is the honest ring.
            Tutorial::PublishAnchor(Tutorial::Anchor::kOverlayLayers,
                                    FUCK::GetItemRectMin(), FUCK::GetItemRectMax());
            FUCK::SameLine(0.0f, gap);
            FUCK::BeginChild("ovl_layer", ImVec2(0, bodyH), true);
            DrawLayerEditor(a_actor, false);
            FUCK::EndChild();
        }
        s_footer.Pin();
        DrawTransactionBar(a_actor);
        s_footer.Fit();

        switch (OS::ui::UndoRedo::Poll()) {
            case OS::ui::UndoRedo::Action::kNone:
                break;
            case OS::ui::UndoRedo::Action::kUndo:
                Undo(a_actor);
                break;
            case OS::ui::UndoRedo::Action::kRedo:
                Redo(a_actor);
                break;
        }

        FlushMakeup(a_actor);
    }
}  // namespace OS::OverlaysUI
