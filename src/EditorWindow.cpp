#include "PCH.h"

#include "EditorWindow.h"

#include "DirectEntry.h"  // the summoned host, dismissed on close

#include "ApparelPreviewSignal.h"  // suspend/resume AP's hover preview
#include "BuildChannel.h"
#include "CameraFrame.h"  // the editor's camera
#include "OverlayThumbs.h" // the overlay picker's thumbnail handles
#include "PreviewCache.h" // the grid's drain, pending release and close hook
#include "DyeTexture.h"  // render-thread pump for the tint cache
#include "OverlayBake.h"  // render-thread pump for the overlay bake
#include "EditorGate.h"   // ShouldCloseOnOwnEscape, who owns this Escape
#include "EditorUI.h"
#include "FuckCompat.h"   // ui::StyleColor
#include "HeadPart.h"
#include "HostGuard.h"    // the one list of menus this window may live over
#include "LoreModule.h"  // the Seamstone gate, asked here as well as at the hotkey
#include "SettingsUI.h"
#include "MenuStudioApi.h"  // the appearance button rides this window's edges
#include "ControllerSupport.h"  // the pad bindings
#include "SamCompat.h"
#include "Hotkeys.h"
#include "Settings.h"
#include "SceneGuard.h"
#include "StyleCatalog.h"
#include "WorldWatch.h"

#include "FUCK/FUCK_API.h"

#include <imgui.h>

#include <algorithm>  // std::clamp
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

namespace {
    template <class Name>
    void SetMenuRootAlpha(const Name& a_menu, double a_alpha) {
        if (auto* ui = RE::UI::GetSingleton()) {
            if (auto menu = ui->GetMenu(a_menu); menu && menu->uiMovie) {
                menu->uiMovie->SetVariable("_root._alpha", RE::GFxValue(a_alpha));
            }
        }
    }

    // The inventory or magic menu's own way out and back, as when it flips to the other: its lists slide away (SkyUI's hidePanel) as the
    // whole menu fades (ItemMenu's ToggleMenuFade), with its sounds. Not ItemMenu's own hide, which takes the item's 3D preview away too.
    // Whether it played, so another host is simply hidden
    bool PlayItemMenuFade(const std::string& a_menu, bool a_in) {
        if (a_menu != OS::HostGuard::kInventoryMenu && a_menu != OS::HostGuard::kMagicMenu) {
            return false;
        }
        auto* ui   = RE::UI::GetSingleton();
        auto  menu = ui ? ui->GetMenu(a_menu) : nullptr;
        RE::GFxValue root, lists, fadedIn;
        if (!menu || !menu->uiMovie || !menu->uiMovie->GetVariable(&root, "_root.Menu_mc") || !root.IsObject() ||
            !root.HasMember("ToggleMenuFade") || !root.GetMember("inventoryLists", &lists) || !lists.IsObject()) {
            return false;
        }
        if (root.GetMember("bFadedIn", &fadedIn) && fadedIn.IsBool() && fadedIn.GetBool() != a_in) {
            root.Invoke("ToggleMenuFade", nullptr, nullptr, 0);
        }
        if (a_in) {
            RE::GFxValue sound(true);
            lists.Invoke("showPanel", nullptr, &sound, 1);
        } else {
            lists.Invoke("hidePanel", nullptr, nullptr, 0);
        }
        spdlog::info("Editor: played the {}'s way {}", a_menu, a_in ? "back in" : "out");  // temporary
        return true;
    }

    // Runs a_task on the game's thread after a_seconds, for a menu's tween to finish first
    template <class F>
    void After(double a_seconds, F&& a_task) {
        std::thread([a_seconds, task = std::forward<F>(a_task)]() mutable {
            std::this_thread::sleep_for(std::chrono::duration<double>(a_seconds));
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask(std::move(task));
            }
        }).detach();
    }

    // Menu Studio normally owns this handoff. Without it, wait for the inventory and Tween Menu
    // to release the gameplay camera before showing RaceMenu.
    void WaitForRaceMenuHost(std::string a_host, bool a_fromSam, int a_attempt = 0) {
        auto* ui = RE::UI::GetSingleton();
        auto* queue = RE::UIMessageQueue::GetSingleton();
        if (!ui || !queue || OS::EditorWindow::IsOpen() || ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) {
            return;
        }
        const auto* camera = RE::PlayerCamera::GetSingleton();
        const bool cameraReady = camera && camera->currentState &&
                                 camera->currentState->id != RE::CameraState::kTween &&
                                 camera->currentState->id != RE::CameraState::kPCTransition;
        if (a_fromSam || ((a_host.empty() || !ui->IsMenuOpen(a_host)) &&
                          !ui->GameIsPaused() && !ui->IsMenuOpen(RE::TweenMenu::MENU_NAME) &&
                          !OS::CameraFrame::Held() && cameraReady)) {
            queue->AddMessage(RE::RaceSexMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
        } else if (a_attempt < 20) {
            After(0.1, [host = std::move(a_host), a_attempt] {
                WaitForRaceMenuHost(host, false, a_attempt + 1);
            });
        } else {
            spdlog::warn("Fitting Room: menu or camera did not settle before RaceMenu launch.");
        }
    }

    // The HUD's subtitles faded out while the editor is open, so nearby chatter isn't written across the character
    void SetSubtitleAlpha(double a_alpha) {
        if (auto* ui = RE::UI::GetSingleton()) {
            if (auto menu = ui->GetMenu(RE::HUDMenu::MENU_NAME); menu && menu->uiMovie) {
                menu->uiMovie->SetVariable("_root.HUDMovieBaseInstance.SubtitleTextHolder._alpha", RE::GFxValue(a_alpha));
            }
        }
    }

    void SuppressGridInventory(bool a_suppress) {
        constexpr std::uint32_t kMsgSuppressUI = 0x47495355;  // 'GISU'
        struct SuppressUI {
            std::uint32_t structSize;
            std::uint32_t abiVersion;
            std::uint32_t suppress;
        };
        if (auto* const messaging = SKSE::GetMessagingInterface()) {
            SuppressUI msg{ static_cast<std::uint32_t>(sizeof(SuppressUI)), 1u,
                            a_suppress ? 1u : 0u };
            messaging->Dispatch(kMsgSuppressUI, &msg,
                                static_cast<std::uint32_t>(sizeof(msg)), "GridInventory");
        }
        spdlog::info("Grid Inventory: asked it to {} ('GISU'). An older build "
                     "ignores this and stays drawn.",
                     a_suppress ? "stop drawing" : "come back");

        if (!OS::Settings::GetSingleton().gridInventoryHide) {
            return;
        }
        if (auto* const ui = RE::UI::GetSingleton()) {
            if (auto* const q = RE::UIMessageQueue::GetSingleton()) {
                q->AddMessage(OS::HostGuard::kGridInventoryMenu,
                              a_suppress ? RE::UI_MESSAGE_TYPE::kHide
                                         : RE::UI_MESSAGE_TYPE::kShow,
                              nullptr);
                spdlog::warn(
                    "Grid Inventory: also sent {} (bGridInventoryHide=1). If the editor closes at once, turn this "
                    "back off. Grid open: {}",
                             a_suppress ? "kHide" : "kShow",
                             ui->IsMenuOpen(OS::HostGuard::kGridInventoryMenu));
            }
        }
    }

    class EditorIWindow : public FUCK::IWindow {
    public:
        const char* Id() const override { return "OutfitSlotsEditor"; }
        const char* Title() const override {
            static const auto title = OS::BuildChannel::Label();
            return title.c_str();
        }

        bool IsOpen() const override { return open_.load(std::memory_order_relaxed); }

        // The game's menu keys (Inventory, Magic, Map, Journal and the like) kept from the game while open, as they'd close or swap
        // the menu the editor's over, leaving it different or gone once the editor closes. Only those, so the rest still reach it
        bool OnAsyncInput(const void* a_events) override {
            const auto* events     = static_cast<RE::InputEvent* const*>(a_events);
            const auto* userEvents = RE::UserEvents::GetSingleton();
            if (!IsOpen() || !events || !userEvents) {
                return false;
            }
            for (auto* event = *events; event; event = event->next) {
                auto* button = event->AsButtonEvent();
                if (!button) {
                    continue;
                }
                const auto& cmd = button->QUserEvent();
                if (cmd == userEvents->tweenMenu || cmd == userEvents->journal || cmd == userEvents->map ||
                    cmd == userEvents->quickMap || cmd == userEvents->inventory || cmd == userEvents->quickInventory ||
                    cmd == userEvents->quickMagic || cmd == userEvents->stats || cmd == userEvents->quickStats ||
                    cmd == userEvents->favorites || cmd == userEvents->wait) {
                    auto& data        = button->GetRuntimeData();
                    data.value        = 0.0f;
                    data.heldDownSecs = 0.0f;
                }
            }
            return false;
        }
        // SAM framed this shot, so SAM owns the camera. Read from other
        // threads, so atomic.
        bool OpenedFromSam() const { return openedFromSam_.load(std::memory_order_relaxed); }

        // Over the inventory or magic menu, opened only once that menu's own way out has played, and that menu brought back only once
        // the editor's faded out, as the menus flip one after the other. Both before and after, as FUCK pauses the menu's movie while
        // the editor takes the input, which would freeze its tween part way
        static constexpr double kHostOut   = 8.0 / 60.0;  // SkyUI's PanelHide, 7 frames at 60, and one more
        static constexpr double kEditorOut = 9.0 / 60.0;  // FUCK's kFadeInQuick, 8 frames at 60, and one more

        void SetOpen(bool a_open) override {
            if (a_open) {
                if (open_.load(std::memory_order_relaxed) || opening_.load(std::memory_order_relaxed)) {
                    return;
                }
                const auto host = OS::HostGuard::CurrentHost();
                if (!host.isSam && !OS::SceneGuard::Active() && PlayItemMenuFade(host.name, false)) {
                    opening_.store(true, std::memory_order_relaxed);
                    const auto transition = ++transition_;
                    After(kHostOut, [this, transition, hostName = host.name] {
                        if (transition_.load() == transition && opening_.exchange(false, std::memory_order_relaxed) &&
                            OS::HostGuard::CurrentHost().name == hostName) {
                            tweenedHost_ = true;
                            Apply(true);
                        }
                    });
                    return;
                }
                tweenedHost_ = false;
                Apply(true);
                return;
            }
            // Closed before it showed: the menu comes back as it went
            if (opening_.exchange(false, std::memory_order_relaxed)) {
                ++transition_;
                PlayItemMenuFade(OS::HostGuard::CurrentHost().name, true);
                return;
            }
            Apply(false);
        }

        std::atomic<bool>          opening_{ false };    // its menu's way out playing, before it opens
        std::atomic<std::uint32_t> transition_{ 0 };     // each open or close, so a late one that's been overtaken does nothing
        bool                       tweenedHost_ = false;  // its menu went out by its own tween, so it comes back by it

        void Apply(bool a_open) {
            const bool was = open_.exchange(a_open, std::memory_order_relaxed);
            if (a_open == was) {
                return;
            }
            OS::WorldWatch::SetEditorOpen(a_open);
            if (a_open) {
                ready_.store(false, std::memory_order_relaxed);
                drawFaulted_.store(false, std::memory_order_relaxed);
                // Refuse during a scene (OStim etc.): transmog is suspended and
                // the editor would hijack the scene camera/input.
                if (OS::SceneGuard::Active()) {
                    open_.store(false, std::memory_order_relaxed);
                    RE::SendHUDMessage::ShowHUDMessage("$MFR_NoEditInScene"_T);
                    return;
                }
                forceLayout_.store(true, std::memory_order_relaxed);
                hotkeyWasDown_ = true;
                // Re-evaluate style fit if the race changed (RaceMenu); must run
                // before FUCK's Present thread draws rows (fitsBody read unsynced).
                OS::StyleCatalog::GetSingleton().EnsureFitCurrent();
                (void)OS::HeadPart::DiscoveredSlots();
                const auto host    = OS::HostGuard::CurrentHost();
                const bool fromSam = host.isSam;
                hiddenHost_        = host.name;
                openedFromSam_.store(fromSam, std::memory_order_relaxed);
                if (fromSam) {
                    OS::SamCompat::ArmEscapeGuard();
                }
                if (!fromSam) {
                    menuStudioItemPreviewClaimHeld_ =
                        OS::MenuStudioApi::SetItemPreviewSuppressed(true);
                }
                OS::NotifyApparelPreview(true);
                // In SAM the shot is already framed, so leave the camera alone.
                if (!fromSam) {
                    if (auto* cam = RE::PlayerCamera::GetSingleton()) {
                        wasFirstPerson_ = cam->IsInFirstPerson();
                        cam->ForceThirdPerson();
                    }
                }
                // Finish hiding the host before the editor takes input and pauses its movie.
                if (!hiddenHost_.empty()) {
                    SetMenuRootAlpha(hiddenHost_, 0.0);
                }
                SetSubtitleAlpha(0.0);
                if (hiddenHost_ == OS::HostGuard::kGridInventoryMenu) {
                    SuppressGridInventory(true);
                }
                if (!fromSam) {
                    if (auto* inv3d = RE::Inventory3DManager::GetSingleton()) {
                        inv3d->UnloadInventoryItem();
                    }
                }
                try {
                    OS::EditorUI::OnOpen();
                } catch (const std::exception& e) {
                    spdlog::critical(
                        "EditorWindow: populating the editor threw, so it won't open: {}",
                        e.what() ? e.what() : "a std::exception with no message");
                    if (const auto logger = spdlog::default_logger()) {
                        logger->flush();
                    }
                    try {
                        SetOpen(false);
                    } catch (...) {
                        open_.store(false, std::memory_order_relaxed);
                        spdlog::critical("EditorWindow: the teardown after that "
                                         "threw as well; the window is marked "
                                         "closed and nothing further is run.");
                    }
                    return;
                } catch (...) {
                    spdlog::critical(
                        "EditorWindow: populating the editor threw something "
                        "that does not derive from std::exception, so the open "
                        "is refused.");
                    if (const auto logger = spdlog::default_logger()) {
                        logger->flush();
                    }
                    try {
                        SetOpen(false);
                    } catch (...) {
                        open_.store(false, std::memory_order_relaxed);
                    }
                    return;
                }
                ready_.store(true, std::memory_order_release);  // Draw may run
                // The editor's camera, carrying on SPII's. Screen Archer Menu
                // keeps its own
                if (!openedFromSam_.load(std::memory_order_relaxed)) {
                    OS::CameraFrame::Begin(OS::EditorUI::CurrentNpcTargetHandle());
                }
                FUCK::ForceCursor(true);  // belt-and-suspenders; the game cursor stays now
                FUCK::SetGamepadNavBlocked(true);  // the pad is ours, so RB can't move focus to another window
                OS::EditorUI::PublishLooksMenuAffordability(true);
            } else {
                OS::SettingsUI::SetWindowOpen(false);
                OS::Settings::GetSingleton().Save();
                ready_.store(false, std::memory_order_release);  // stop Draw rendering before OnClose tears state down
                OS::CameraFrame::Release(true);  // back to the inventory, facing as it showed them
                FUCK::ForceCursor(false);
                FUCK::SetGamepadNavBlocked(false);
                OS::NotifyApparelPreview(false);
                OS::EditorUI::OnClose();
                // The preview cache flushes its manifest and reports its
                // harness with the editor it only ever runs inside.
                OS::PreviewCache::OnEditorClose();
                const bool wasFromSam = openedFromSam_.load(std::memory_order_relaxed);
                SetSubtitleAlpha(100.0);
                if (!hiddenHost_.empty() && tweenedHost_) {
                    const auto transition = ++transition_;
                    After(kEditorOut, [this, transition, host = hiddenHost_] {
                        if (transition_.load() == transition && !open_.load(std::memory_order_relaxed)) {
                            PlayItemMenuFade(host, true);
                        }
                    });
                }
                tweenedHost_ = false;
                if (!hiddenHost_.empty()) {
                    SetMenuRootAlpha(hiddenHost_, 100.0);
                    if (hiddenHost_ == OS::HostGuard::kGridInventoryMenu) {
                        SuppressGridInventory(false);
                    }
                    hiddenHost_.clear();
                }
                if (auto* cam = RE::PlayerCamera::GetSingleton();
                    cam && wasFirstPerson_ && !wasFromSam) {
                    cam->ForceFirstPerson();
                }
                if (menuStudioItemPreviewClaimHeld_) {
                    (void)OS::MenuStudioApi::SetItemPreviewSuppressed(false);
                    menuStudioItemPreviewClaimHeld_ = false;
                }
                OS::DirectEntry::OnEditorClosed();
            }
        }

        FUCK::WindowFlags GetFlags() const override {
            FUCK::WindowFlags flags = FUCK::WindowFlags::kBlockVanity |
                                      FUCK::WindowFlags::kRenderDuringTM |
                                      FUCK::WindowFlags::kIgnoreUserScale |
                                      FUCK::WindowFlags::kWASDNavigation |
                                      FUCK::WindowFlags::kEActivate;
            flags = flags | FUCK::WindowFlags::kNoMove |
                    FUCK::WindowFlags::kNoDecoration |
                    FUCK::WindowFlags::kCustomPosition |
                    FUCK::WindowFlags::kFadeInQuick;  // as the inventory and magic menus' panels flip in
            if (OS::Settings::GetSingleton().lockLayout) {
                flags = flags | FUCK::WindowFlags::kNoResize;
            }
            // A drag isn't passed on, as our session already turns the player and the inventory would turn them again
            const bool overUI    = cursorOverUI_.load(std::memory_order_relaxed);

            using Key = RE::BSWin32KeyboardDevice::Key;
            constexpr Key navKeys[]{
                Key::kW, Key::kA, Key::kS, Key::kD, Key::kE, Key::kEnter, Key::kKP_Enter,
                Key::kUp, Key::kDown, Key::kLeft, Key::kRight
            };
            const bool keyboardNav = !FUCK::IsModifierPressed(FUCK::Modifier::kCtrl) &&
                                     !FUCK::IsModifierPressed(FUCK::Modifier::kAlt) &&
                                     std::ranges::any_of(navKeys, [](Key a_key) {
                                         return FUCK::IsInputDown(static_cast<std::uint32_t>(a_key));
                                     });
            const bool samCamera   = !overUI && !keyboardNav && openedFromSam_.load(std::memory_order_relaxed);
            if (samCamera || rStickActive_.load(std::memory_order_relaxed)) {
                flags = flags | FUCK::WindowFlags::kPassInputToGame;
            }
            return flags;
        }

        // Narrow enough to sit beside SkyUI, never so thin the content cannot
        // lay out. Scaled by the resolution like every other bound here.
        static constexpr float kMinWidth = 260.0f;

        ImVec2 GetDefaultSize() const override {
            const ImVec2 d = FUCK::GetDisplaySize();
            const float  s = std::max(1.0f, FUCK::GetResolutionScale());
            const float h = d.y > 96.0f ? d.y : 720.0f;
            // Off a 16:9 screen as tall as this one, so ultrawide gets 16:9's panel and the extra width goes to the view
            const float wide = std::min(d.x, h * 16.0f / 9.0f);
            const float w    = std::clamp(wide * 0.466f, 840.0f * s, 1230.0f * s);
            const auto& cfg = OS::Settings::GetSingleton();
            if (!cfg.lockLayout && cfg.uiWidth > 0.0f) {
                return ImVec2(std::clamp(cfg.uiWidth, kMinWidth * s, d.x), h);
            }
            return ImVec2(w, h);
        }
        ImVec2 GetDefaultPos() const override {
            if (openedFromSam_.load(std::memory_order_relaxed)) {
                const ImVec2 d = FUCK::GetDisplaySize();
                const float  w = GetDefaultSize().x;
                return ImVec2(d.x > w ? d.x - w : 0.0f, 0.0f);
            }
            return ImVec2(0.0f, 0.0f);
        }

        void RenderOverlay() override {
            OS::DyeTexture::Pump();
            OS::OverlayBake::Pump();
            static std::atomic<bool> s_said{ false };
            if (!open_.load(std::memory_order_relaxed) &&
                !s_said.exchange(true, std::memory_order_relaxed)) {
                spdlog::debug("DyeTexture: RenderOverlay runs with the editor closed, so the "
                             "pump is reachable without it.");
            }
        }

        // An exception out of the editor would kill the game with no crash log, and that is the whole reason this
        // wrapper exists
        void Draw() override {
            if (drawFaulted_.load(std::memory_order_relaxed)) {
                return;
            }
            try {
                DrawContents();
            } catch (const std::exception& e) {
                OnDrawFault(e.what() ? e.what() : "a std::exception with no message");
            } catch (...) {
                OnDrawFault("an exception that does not derive from std::exception");
            }
        }

        void OnDrawFault(const char* a_what) {
            drawFaulted_.store(true, std::memory_order_relaxed);
            spdlog::critical(
                "EditorWindow: drawing the editor threw, so it's closing: {}",
                a_what);
            if (const auto logger = spdlog::default_logger()) {
                logger->flush();
            }
            if (auto* const task = SKSE::GetTaskInterface()) {
                task->AddTask([this] { SetOpen(false); });
            }
        }

        void DrawContents() {
            auto&      cfg     = OS::Settings::GetSingleton();
            const bool fresh   = forceLayout_.exchange(false, std::memory_order_relaxed) ||
                               FUCK::IsWindowAppearing();
            const ImVec2 def = GetDefaultSize();
            if (cfg.lockLayout && fresh) {
                FUCK::SetWindowSize(def);
                FUCK::SetWindowPos(GetDefaultPos());
            } else if (!cfg.lockLayout) {
                const ImVec2 cur = FUCK::GetWindowSize();
                const float  s   = std::max(1.0f, FUCK::GetResolutionScale());
                float        w   = cur.x > 1.0f ? cur.x : def.x;
                if (fresh && cfg.uiWidth > 0.0f) {
                    w = cfg.uiWidth;
                }
                w = std::clamp(w, kMinWidth * s, FUCK::GetDisplaySize().x);
                FUCK::SetWindowSize(ImVec2(w, def.y));
                cfg.uiWidth = w;
                FUCK::SetWindowPos(GetDefaultPos());
            }

            // Slides in a little from its edge as it fades in (kFadeInQuick), as SkyUI's inventory and magic panels do: 125 of their
            // 720-high stage over 8 frames at 60, linear
            constexpr double kSlideSeconds = 8.0 / 60.0;
            if (FUCK::IsWindowAppearing()) {
                openedAt_         = FUCK::GetTime();
                focusRailOnReady_ = true;
            }
            if (const double since = FUCK::GetTime() - openedAt_; since <= kSlideSeconds + 0.05) {
                const float  t     = static_cast<float>(std::clamp(since / kSlideSeconds, 0.0, 1.0));
                const float  slide = FUCK::GetDisplaySize().y * (125.0f / 720.0f);
                const ImVec2 rest  = GetDefaultPos();
                const float  away  = openedFromSam_.load(std::memory_order_relaxed) ? slide : -slide;
                FUCK::SetWindowPos(ImVec2(rest.x + away * (1.0f - t), rest.y));
            }

            OS::DyeTexture::Pump();
            OS::OverlayBake::Pump();

            if (ready_.load(std::memory_order_acquire)) {
                // Child panes drawn clear, as each translucent ChildBg would stack on the last and band the
                // panel. Pushed round the whole draw so every early return in it is covered
                OS::ui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
                OS::EditorUI::Draw(std::exchange(focusRailOnReady_, false));
                FUCK::PopStyleColor();
                OS::CameraFrame::Tick();
            }
            const bool overUI =
                FUCK::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) || FUCK::IsAnyItemActive();
            cursorOverUI_.store(overUI, std::memory_order_relaxed);

            rStickActive_.store(false, std::memory_order_relaxed);

            const bool passing = !overUI && (FUCK::IsMouseDown(0) || FUCK::IsMouseDown(1));

            if (!passing) {
                FUCK::ForceCursor(true);
            }

            if (!openedFromSam_.load(std::memory_order_relaxed)) {
                if (auto* inv3d = RE::Inventory3DManager::GetSingleton()) {
                    const auto& models = inv3d->GetRuntimeData().loadedModels;
                    const auto  count  = models.size();
                    std::uint32_t visible = 0;
                    for (const auto& m : models) {
                        const auto* node = m.spModel.get();
                        if (node && !node->GetFlags().any(RE::NiAVObject::Flag::kHidden)) {
                            ++visible;
                        }
                    }
                    if (visible != 0 &&
                        !item3dClearQueued_.exchange(true, std::memory_order_relaxed)) {
                        SKSE::GetTaskInterface()->AddTask([this, count, visible]() {
                            if (open_.load(std::memory_order_relaxed)) {
                                if (auto* i3d = RE::Inventory3DManager::GetSingleton()) {
                                    // The engine's own teardown first: it hides the last entry and drops the item's
                                    // ExtraDataList, which we must not reimplement
                                    i3d->UnloadInventoryItem();
                                    std::uint32_t extra = 0;
                                    for (auto& m : i3d->GetRuntimeData().loadedModels) {
                                        auto* node = m.spModel.get();
                                        if (node &&
                                            !node->GetFlags().any(
                                                RE::NiAVObject::Flag::kHidden)) {
                                            node->GetFlags().set(
                                                RE::NiAVObject::Flag::kHidden);
                                            ++extra;
                                        }
                                    }
                                    const auto n = item3dClears_.fetch_add(
                                                       1, std::memory_order_relaxed) +
                                                   1;
                                    spdlog::debug(
                                        "Inventory3D: hid the item preview ({} model(s) loaded, {} visible, {} beyond "
                                        "Clear3D, {} time(s) this session)",
                                        count, visible, extra, n);
                                }
                            }
                            item3dClearQueued_.store(false, std::memory_order_relaxed);
                        });
                    }
                }
            }

            const bool flickMenu = FUCK::IsMenuOpen();
            const bool ownEscape = OS::EditorGate::ShouldCloseOnOwnEscape(
                flickMenu, flickMenuWasOpen_) && !OS::SettingsUI::IsWindowOpen();
            flickMenuWasOpen_ = flickMenu;
            const bool popupOpen = FUCK::IsPopupOpen(nullptr, FUCK::PopupFlags::kAnyPopup);
            const bool padBack = OS::ControllerSupport::kEnabled &&
                                 FUCK::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) &&
                                 !popupOpen;
            const bool tabBack = FUCK::IsKeyPressed(ImGuiKey_Tab, false) &&
                                 !popupOpen && !FUCK::IsAnyItemActive() &&
                                 !FUCK::IsModifierPressed(FUCK::Modifier::kShift) &&
                                 !FUCK::IsModifierPressed(FUCK::Modifier::kCtrl) &&
                                 !FUCK::IsModifierPressed(FUCK::Modifier::kAlt);
            auto&      hotkey     = OS::Hotkeys::Editor();
            const bool hotkeyDown = OS::Hotkeys::Bound(hotkey) && !hotkey.isBinding &&
                                    FUCK::IsManagedHotkeyDown(hotkey);
            const bool hotkeyEdge = hotkeyDown && !hotkeyWasDown_;
            hotkeyWasDown_        = hotkeyDown;
            if (ownEscape && (tabBack || padBack || FUCK::IsKeyPressed(ImGuiKey_GamepadStart, false) ||
                              FUCK::IsKeyPressed(ImGuiKey_Escape, false))) {
                // Asking: this is a deliberate exit, so unpaid work gets a
                // question rather than being dropped.
                OS::EditorWindow::RequestCloseAsking();
            } else if (ownEscape && hotkeyEdge && !FUCK::IsAnyItemActive()) {
                // The line is what separates "the key was seen here" from "the
                // sink happened to be fed", the two ways this can close.
                spdlog::info("editor hotkey: closing from the draw loop (the input sink is "
                             "starved while FLICK owns input).");
                // The press is spent here, so the input sink, which opens it once it's closed, waits for the key to come back up
                // rather than taking the same press to open it again
                hotkey.waitForRelease = true;
                OS::EditorWindow::RequestCloseAsking();
            }
        }

        void Restage() {
            if (!open_.load(std::memory_order_relaxed)) {
                return;
            }
            ready_.store(false, std::memory_order_release);
            OS::StyleCatalog::GetSingleton().EnsureFitCurrent();
            OS::EditorUI::OnOpen(true);
            ready_.store(true, std::memory_order_release);
        }

        bool WantsPreviewPump() const {
            return open_.load(std::memory_order_relaxed) &&
                   ready_.load(std::memory_order_acquire);
        }

    private:
        std::atomic<bool> open_{ false };
        std::atomic<bool> ready_{ false };        // Draw waits for OnOpen
        std::atomic<bool> drawFaulted_{ false };
        bool              focusRailOnReady_{ true };
        double            openedAt_{ -100.0 };  // when it last appeared, for its slide in
        std::atomic<bool> cursorOverUI_{ true };
        std::atomic<bool> forceLayout_{ false };  // Draw re-applies defaults
        std::atomic<bool> rStickActive_{ false }; // always false, see Draw
        std::atomic<bool> item3dClearQueued_{ false };  // AE async item-3D re-clear: one queued main-thread task at a time
        std::atomic<std::uint32_t> item3dClears_{ 0 };
        bool              wasFirstPerson_{ false };
        std::string       hiddenHost_;
        // Main-thread debt: true only when Menu Studio accepted this editor's
        // non-SAM item-preview suppression claim.
        bool              menuStudioItemPreviewClaimHeld_{ false };
        bool              flickMenuWasOpen_{ false };
        bool              hotkeyWasDown_{ false };  // the editor hotkey's last level, for its press edge (Draw)
        std::atomic<bool> openedFromSam_{ false };
    };

    EditorIWindow g_editorWindow;
}

namespace OS::EditorWindow {
    void Register() {
        // SettingsUI::Register already called FUCK::Connect; RegisterWindow is a
        // no-op if FUCK is absent (no editor without FUCK.dll).
        FUCK::RegisterWindow(&g_editorWindow);
        spdlog::info("EditorWindow: registered as a FUCK IWindow (editor hotkey opens it).");
    }

    bool IsOpen() { return g_editorWindow.IsOpen(); }

    void PumpPreviews() {
        if (!g_editorWindow.WantsPreviewPump()) {
            return;
        }
        OS::PreviewCache::ReleasePending();
        OS::PreviewCache::Drain();
        OS::OverlayThumbs::Pump();
    }

    bool WantsTextInput() { return FUCK::IsAnyItemActive(); }

    bool OpenedFromSam() { return g_editorWindow.OpenedFromSam(); }

    void Toggle() {
        // The hotkey's close edge is a deliberate exit like Escape, so it asks
        // too. Opening is unchanged.
        if (g_editorWindow.IsOpen()) {
            RequestCloseAsking();
            return;
        }
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] { g_editorWindow.SetOpen(!g_editorWindow.IsOpen()); });
        }
    }

    void RequestOpen() {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] {
                if (g_editorWindow.IsOpen()) {
                    return;
                }
                if (!OS::LoreModule::GateSatisfied()) {
                    spdlog::info(
                        "EditorWindow: open refused, as the lore module is on and the player isn't carrying the "
                        "Seamstone");
                    return;
                }
                if (OS::HostGuard::Blocked()) {
                    spdlog::info("EditorWindow: open refused while riding or in another menu's view.");
                } else if (OS::HostGuard::HostMenuOpen()) {
                    g_editorWindow.SetOpen(true);
                } else {
                    spdlog::info("EditorWindow: open refused, no menu this editor can be "
                                 "hosted by is open.");
                }
            });
        }
    }

    void RequestClose(bool a_openRaceMenu) {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([a_openRaceMenu] {
                if (!g_editorWindow.IsOpen()) {
                    return;
                }
                const auto host = OS::HostGuard::CurrentHost();
                g_editorWindow.SetOpen(false);
                if (!a_openRaceMenu || OS::MenuStudioApi::OpenCharacterEditor()) {
                    return;
                }
                auto* queue = RE::UIMessageQueue::GetSingleton();
                auto* ui = RE::UI::GetSingleton();
                if (!queue || !ui) {
                    return;
                }
                if (host.Present() && !host.isSam) {
                    queue->AddMessage(host.name, RE::UI_MESSAGE_TYPE::kForceHide, nullptr);
                    if (ui->IsMenuOpen(RE::TweenMenu::MENU_NAME)) {
                        queue->AddMessage(RE::TweenMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kForceHide, nullptr);
                    }
                }
                After(0.1, [host] { WaitForRaceMenuHost(host.name, host.isSam); });
            });
        }
    }

    void RequestRestage() {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([] {
                if (!g_editorWindow.IsOpen()) {
                    return;
                }
                spdlog::info("EditorWindow: re-staging in place (an apply moved "
                             "the character under the staged copy).");
                g_editorWindow.Restage();
            });
        }
    }

    void RequestCloseAsking(bool a_openRaceMenu) {
        if (!g_editorWindow.IsOpen()) {
            return;
        }
        if (OS::EditorUI::CloseWouldLoseWork()) {
            OS::EditorUI::RequestCloseConfirm(a_openRaceMenu);
            return;
        }
        RequestClose(a_openRaceMenu);
    }
}  // namespace OS::EditorWindow
