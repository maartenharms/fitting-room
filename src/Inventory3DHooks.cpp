#include "PCH.h"

#include "Inventory3DHooks.h"

#include "EditorWindow.h"
#include "HookSite.h"      // OwningModule, to name whoever else patched the entry
#include "VersionCheck.h"  // IdOk - membership, not "REL gave me an address"

#include <safetyhook.hpp>

#include <atomic>

namespace {
    constexpr REL::RelocationID kAppendModel{ 50896, 51772 };

    SafetyHookInline           g_hook{};
    std::atomic<bool>          g_installed{ false };
    std::atomic<std::uint32_t> g_hidden{ 0 };
    std::atomic<std::uint32_t> g_calls{ 0 };

    bool ShouldHide() {
        return OS::EditorWindow::IsOpen() && !OS::EditorWindow::OpenedFromSam();
    }

    void AppendModel(RE::Inventory3DManager* a_this, std::uintptr_t a_arg2,
                     std::uintptr_t a_arg3, void* a_arg4) {
        g_hook.call<void, RE::Inventory3DManager*, std::uintptr_t, std::uintptr_t, void*>(
            a_this, a_arg2, a_arg3, a_arg4);

        const auto calls = g_calls.fetch_add(1, std::memory_order_relaxed) + 1;
        if (calls == 1) {
            spdlog::debug("Inventory3D: appender detour live (editor {})",
                         ShouldHide() ? "open" : "closed");
        }

        if (!a_this || !ShouldHide()) {
            return;
        }

        std::uint32_t hid = 0;
        for (auto& model : a_this->GetRuntimeData().loadedModels) {
            auto* node = model.spModel.get();
            if (node && !node->GetFlags().any(RE::NiAVObject::Flag::kHidden)) {
                node->GetFlags().set(RE::NiAVObject::Flag::kHidden);
                ++hid;
            }
        }
        const auto n = g_hidden.fetch_add(hid, std::memory_order_relaxed) + hid;
        spdlog::info("Inventory3D: appender ran with the editor open (call {}), hid {} "
                     "model(s) at creation, {} this session.",
                     calls, hid, n);
    }
}  // namespace

namespace OS::Inventory3DHooks {
    void Install() {
        if (!OS::VersionCheck::IdOk(kAppendModel)) {
            spdlog::error(
                "Inventory3D: appender id {} is missing from this Address Library, so the preview is hidden a frame "
                "late",
                          kAppendModel.id());
            return;
        }

        const auto addr  = kAppendModel.address();
        const auto owner = OS::HookSite::OwningModule(addr);

        g_hook = safetyhook::create_inline(reinterpret_cast<void*>(addr),
                                           reinterpret_cast<void*>(&AppendModel));
        if (!g_hook) {
            spdlog::error(
                "Inventory3D: couldn't detour the appender at 0x{:X} (owned by {}), so the preview is hidden a frame "
                "late",
                          addr, owner);
            return;
        }

        g_installed.store(true, std::memory_order_relaxed);
        spdlog::debug("Inventory3D: item-preview appender detoured at 0x{:X} (id {}, entry owned by {} before us)",
                     addr, kAppendModel.id(), owner);
    }

    bool Installed() {
        return g_installed.load(std::memory_order_relaxed);
    }

    std::uint32_t Hidden() {
        return g_hidden.load(std::memory_order_relaxed);
    }
}  // namespace OS::Inventory3DHooks
