#pragma once
#include "PCH.h"

#include <d3d11.h>
#include <dxgi.h>

namespace OS::Gpu {
    [[nodiscard]] inline RE::BSGraphics::RendererData* Data() {
        auto* const renderer = RE::BSGraphics::Renderer::GetSingleton();
        return renderer ? &renderer->GetRuntimeData() : nullptr;
    }

    [[nodiscard]] inline ID3D11Device* Device() {
        auto* const d = Data();
        return d ? reinterpret_cast<ID3D11Device*>(d->forwarder) : nullptr;
    }

    [[nodiscard]] inline ID3D11DeviceContext* Context() {
        auto* const d = Data();
        return d ? reinterpret_cast<ID3D11DeviceContext*>(d->context) : nullptr;
    }

    [[nodiscard]] inline IDXGISwapChain* SwapChain() {
        auto* const d = Data();
        return d ? reinterpret_cast<IDXGISwapChain*>(d->renderWindows[0].swapChain) : nullptr;
    }

    [[nodiscard]] inline ID3D11ShaderResourceView* FramebufferView() {
        auto* const d = Data();
        return d ? reinterpret_cast<ID3D11ShaderResourceView*>(d->renderWindows[0].resourceView)
                 : nullptr;
    }
}
