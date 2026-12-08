#include "PreviewPng.h"

#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <system_error>

namespace OS::PreviewPng {
    namespace {
        using Microsoft::WRL::ComPtr;

        bool EnsureCom() {
            const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
        }
    }  // namespace

    bool WriteRgba(const std::filesystem::path& a_dest,
                   const std::vector<std::uint8_t>& a_rgba, std::uint32_t a_width,
                   std::uint32_t a_height) {
        if (a_rgba.size() != static_cast<std::size_t>(a_width) * a_height * 4u) {
            spdlog::warn("PreviewPng: refusing a buffer of {} bytes for {}x{}.",
                         a_rgba.size(), a_width, a_height);
            return false;
        }
        if (!EnsureCom()) {
            spdlog::warn("PreviewPng: com would not initialise, no png written.");
            return false;
        }

        std::error_code ec;
        std::filesystem::create_directories(a_dest.parent_path(), ec);

        ComPtr<IWICImagingFactory>    factory;
        ComPtr<IWICStream>            stream;
        ComPtr<IWICBitmapEncoder>     encoder;
        ComPtr<IWICBitmapFrameEncode> frame;
        // As UTF-8, as string() throws on a name the system's code page can't hold
        const auto u8   = a_dest.u8string();
        const auto name = std::string{ u8.begin(), u8.end() };
        const auto abandon = [&](const char* a_why) {
            spdlog::warn("PreviewPng: {} for '{}'.", a_why, name);
            frame.Reset();
            encoder.Reset();
            stream.Reset();
            std::error_code rmEc;
            std::filesystem::remove(a_dest, rmEc);
            return false;
        };

        if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                      CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(factory.GetAddressOf())))) {
            spdlog::warn("PreviewPng: no wic factory.");
            return false;
        }
        if (FAILED(factory->CreateStream(stream.GetAddressOf())) ||
            FAILED(stream->InitializeFromFilename(a_dest.c_str(), GENERIC_WRITE))) {
            spdlog::warn("PreviewPng: could not open '{}'.", name);
            return false;
        }
        if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr,
                                          encoder.GetAddressOf())) ||
            FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
            FAILED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) ||
            FAILED(frame->Initialize(nullptr)) ||
            FAILED(frame->SetSize(a_width, a_height))) {
            return abandon("encoder setup failed");
        }

        WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
        if (FAILED(frame->SetPixelFormat(&fmt)) ||
            !IsEqualGUID(fmt, GUID_WICPixelFormat32bppBGRA)) {
            return abandon("BGRA was refused");
        }

        // RGBA (the readback) to BGRA (what WIC takes): one swizzled copy.
        std::vector<std::uint8_t> bgra(a_rgba.size());
        for (std::size_t i = 0; i + 3 < a_rgba.size(); i += 4) {
            bgra[i + 0] = a_rgba[i + 2];
            bgra[i + 1] = a_rgba[i + 1];
            bgra[i + 2] = a_rgba[i + 0];
            bgra[i + 3] = a_rgba[i + 3];
        }
        const UINT stride = a_width * 4u;
        if (FAILED(frame->WritePixels(a_height, stride, static_cast<UINT>(bgra.size()),
                                      bgra.data())) ||
            FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
            return abandon("encode failed");
        }
        frame.Reset();
        encoder.Reset();
        stream.Reset();
        return true;
    }
}  // namespace OS::PreviewPng
