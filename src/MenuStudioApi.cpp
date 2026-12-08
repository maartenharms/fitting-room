#include "MenuStudioApi.h"

#include <Windows.h>

namespace OS::MenuStudioApi {
    namespace {
        using GetApiVersion_t = std::uint32_t (*)();
        using SetFramedCompanion_t = bool (*)(std::uint32_t);
        using TookEffect_t = bool (*)();
        using CanBeFramed_t = bool (*)(std::uint32_t);
        using SetActionVisible_t = bool (*)(const char*, bool);
        using SetActionEnabled_t = bool (*)(const char*, bool, const char*);
        using SetItemPreviewSuppressed_t = bool (*)(const char*, bool);
        using SetActionMeter_t = bool (*)(const char*, float);
        using GetActionRect_t = bool (*)(const char*, float*);
        using OpenCharacterEditor_t = void (*)();

        constexpr std::uint32_t kMinApi = 1;

        struct Api {
            SetFramedCompanion_t setCompanion{ nullptr };
            TookEffect_t         tookEffect{ nullptr };
            CanBeFramed_t        canBeFramed{ nullptr };
            SetActionVisible_t   setActionVisible{ nullptr };
            SetActionEnabled_t   setActionEnabled{ nullptr };
            SetItemPreviewSuppressed_t setItemPreviewSuppressed{ nullptr };
            SetActionMeter_t setActionMeter{ nullptr };
            OpenCharacterEditor_t openCharacterEditor{ nullptr };
            GetActionRect_t       getActionRect{ nullptr };
            bool                 resolved{ false };
        };

        const Api& Resolve() {
            static Api api = [] {
                Api out;
                out.resolved = true;
                auto* mod = GetModuleHandleW(L"MenuStudio.dll");
                if (!mod) {
                    spdlog::info(
                        "MenuStudioApi: MenuStudio.dll not loaded, so followers are framed by the editor's own camera");
                    return out;
                }
                auto version = reinterpret_cast<GetApiVersion_t>(
                    GetProcAddress(mod, "MenuStudio_GetApiVersion"));
                if (!version) {
                    spdlog::warn("MenuStudioApi: MenuStudio.dll is loaded but exports no "
                                 "MenuStudio_GetApiVersion - it predates the public API.");
                    return out;
                }
                const std::uint32_t v = version();
                if (v < kMinApi) {
                    spdlog::warn("MenuStudioApi: Menu Studio reports API version {}, older than {}, so it isn't used",
                                 v, kMinApi);
                    return out;
                }
                out.setCompanion = reinterpret_cast<SetFramedCompanion_t>(
                    GetProcAddress(mod, "MenuStudio_SetFramedCompanion"));
                out.tookEffect = reinterpret_cast<TookEffect_t>(
                    GetProcAddress(mod, "MenuStudio_FramedCompanionTookEffect"));
                out.canBeFramed = reinterpret_cast<CanBeFramed_t>(
                    GetProcAddress(mod, "MenuStudio_CompanionCanBeFramed"));
                out.setActionVisible = reinterpret_cast<SetActionVisible_t>(
                    GetProcAddress(mod, "MenuStudio_SetActionVisible"));
                out.setActionEnabled = reinterpret_cast<SetActionEnabled_t>(
                    GetProcAddress(mod, "MenuStudio_SetActionEnabled"));
                out.setItemPreviewSuppressed =
                    reinterpret_cast<SetItemPreviewSuppressed_t>(
                        GetProcAddress(mod, "MenuStudio_SetItemPreviewSuppressed"));
                out.openCharacterEditor = reinterpret_cast<OpenCharacterEditor_t>(
                    GetProcAddress(mod, "MenuStudio_OpenCharacterEditor"));
                out.setActionMeter = reinterpret_cast<SetActionMeter_t>(
                    GetProcAddress(mod, "MenuStudio_SetActionMeter"));
                out.getActionRect = reinterpret_cast<GetActionRect_t>(
                    GetProcAddress(mod, "MenuStudio_GetActionRect"));
                spdlog::debug(
                    "MenuStudioApi: Menu Studio API v{} resolved (setCompanion={}, tookEffect={}, canBeFramed={}, "
                    "setActionVisible={}, setActionEnabled={}, setItemPreviewSuppressed={}, setActionMeter={})",
                             v, out.setCompanion != nullptr, out.tookEffect != nullptr,
                             out.canBeFramed != nullptr,
                             out.setActionVisible != nullptr,
                             out.setActionEnabled != nullptr,
                             out.setItemPreviewSuppressed != nullptr,
                             out.setActionMeter != nullptr);
                return out;
            }();
            return api;
        }
    }  // namespace

    bool Available() { return Resolve().setCompanion != nullptr; }

    bool SetFramedCompanion(RE::Actor* a_actor) {
        const auto& api = Resolve();
        if (!api.setCompanion) {
            return false;
        }
        return api.setCompanion(a_actor ? a_actor->GetFormID() : 0u);
    }

    void SetFramedCompanionDeferred(RE::ActorHandle a_actor) {
        if (auto* task = SKSE::GetTaskInterface()) {
            task->AddTask([a_actor]() {
                const auto ptr = a_actor.get();
                SetFramedCompanion(ptr ? ptr.get() : nullptr);
            });
        }
    }

    bool TookEffect() {
        const auto& api = Resolve();
        return api.tookEffect ? api.tookEffect() : false;
    }

    bool CanBeFramed(RE::Actor* a_actor) {
        if (!a_actor) {
            return false;
        }
        const auto& api = Resolve();
        if (!api.canBeFramed) {
            return true;
        }
        return api.canBeFramed(a_actor->GetFormID());
    }

    void SetActionEnabled(const char* a_id, bool a_enabled, const char* a_reason) {
        const auto& api = Resolve();
        if (!api.setActionEnabled || !a_id) {
            return;
        }
        api.setActionEnabled(a_id, a_enabled, a_reason);
    }

    void SetActionVisible(const char* a_id, bool a_visible) {
        const auto& api = Resolve();
        if (!api.setActionVisible || !a_id) {
            return;
        }
        api.setActionVisible(a_id, a_visible);
    }

    bool SetItemPreviewSuppressed(bool a_suppressed) {
        const auto& api = Resolve();
        if (!api.setItemPreviewSuppressed) {
            return false;
        }
        return api.setItemPreviewSuppressed("FittingRoom", a_suppressed);
    }

    bool OpenCharacterEditor() {
        const auto& api = Resolve();
        if (!api.openCharacterEditor) {
            return false;
        }
        api.openCharacterEditor();
        return true;
    }

    bool ActionRect(const char* a_id, float (&a_out)[4]) {
        const auto& api = Resolve();
        return api.getActionRect && a_id && api.getActionRect(a_id, a_out);
    }

    bool SetActionMeter(const char* a_id, float a_fraction) {
        const auto& api = Resolve();
        if (!api.setActionMeter || !a_id) {
            return false;
        }
        return api.setActionMeter(a_id, a_fraction);
    }
}  // namespace OS::MenuStudioApi
