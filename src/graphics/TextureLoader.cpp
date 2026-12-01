#include "graphics/TextureLoader.h"

#include <windows.h>
#include <wincodec.h>
#include <vector>

namespace lse {

namespace {

bool CreateMipmappedTexture2D(
    ID3D11Device* device,
    ID3D11DeviceContext* context,
    UINT width,
    UINT height,
    const uint8_t* rgbaData,
    UINT rowPitch,
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& outSrv) {
    if (!device || !context || width == 0 || height == 0 || !rgbaData) {
        return false;
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 0; // Full mip chain
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture))) {
        return false;
    }

    context->UpdateSubresource(texture.Get(), 0, nullptr, rgbaData, rowPitch, 0);

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MostDetailedMip = 0;
    srvDesc.Texture2D.MipLevels = static_cast<UINT>(-1);

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device->CreateShaderResourceView(texture.Get(), &srvDesc, &srv))) {
        return false;
    }

    context->GenerateMips(srv.Get());
    outSrv = std::move(srv);
    return true;
}

} // namespace

bool TextureLoader::LoadFromFile(
    ID3D11Device* device,
    ID3D11DeviceContext* context,
    const std::filesystem::path& filePath,
    LoadedTexture& outTexture) {
    if (!device || !context || filePath.empty()) {
        return false;
    }

    std::error_code ec;
    if (!std::filesystem::exists(filePath, ec)) {
        return false;
    }

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool shouldUninit = SUCCEEDED(comHr);

    bool success = false;
    {
        Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
        HRESULT hr = CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory)
        );

        Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
        if (SUCCEEDED(hr)) {
            hr = factory->CreateDecoderFromFilename(
                filePath.c_str(),
                nullptr,
                GENERIC_READ,
                WICDecodeMetadataCacheOnDemand,
                &decoder
            );
        }

        Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
        if (SUCCEEDED(hr)) {
            hr = decoder->GetFrame(0, &frame);
        }

        Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
        if (SUCCEEDED(hr)) {
            hr = factory->CreateFormatConverter(&converter);
        }

        if (SUCCEEDED(hr)) {
            hr = converter->Initialize(
                frame.Get(),
                GUID_WICPixelFormat32bppRGBA,
                WICBitmapDitherTypeNone,
                nullptr,
                0.0,
                WICBitmapPaletteTypeCustom
            );
        }

        UINT width = 0;
        UINT height = 0;
        if (SUCCEEDED(hr)) {
            hr = converter->GetSize(&width, &height);
        }

        // Clamp absurdly huge images to 4096 max edge to keep VRAM tiny
        Microsoft::WRL::ComPtr<IWICBitmapSource> finalSource = converter;
        if (SUCCEEDED(hr) && (width > 4096 || height > 4096)) {
            const double scale = 4096.0 / static_cast<double>(width > height ? width : height);
            const UINT newW = static_cast<UINT>(width * scale);
            const UINT newH = static_cast<UINT>(height * scale);

            Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
            if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                SUCCEEDED(scaler->Initialize(converter.Get(), newW, newH, WICBitmapInterpolationModeFant))) {
                finalSource = scaler;
                width = newW;
                height = newH;
            }
        }

        if (SUCCEEDED(hr) && width > 0 && height > 0) {
            const UINT stride = width * 4;
            std::vector<uint8_t> pixels(static_cast<size_t>(stride) * height);
            hr = finalSource->CopyPixels(nullptr, stride, static_cast<UINT>(pixels.size()), pixels.data());

            if (SUCCEEDED(hr)) {
                Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
                if (CreateMipmappedTexture2D(device, context, width, height, pixels.data(), stride, srv)) {
                    outTexture.srv = std::move(srv);
                    outTexture.width = width;
                    outTexture.height = height;
                    outTexture.isCustomPhoto = true;
                    outTexture.sourcePath = filePath;
                    success = true;
                }
            }
        }
    }

    if (shouldUninit) {
        CoUninitialize();
    }

    return success;
}

bool TextureLoader::CreateFallbackTexture(
    ID3D11Device* device,
    ID3D11DeviceContext* context,
    LoadedTexture& outTexture) {
    // 64x64 smooth twilight gradient fallback when no desktop photo is available
    constexpr UINT kW = 64;
    constexpr UINT kH = 64;
    std::vector<uint8_t> pixels(kW * kH * 4);
    for (UINT y = 0; y < kH; ++y) {
        const float ty = static_cast<float>(y) / static_cast<float>(kH - 1);
        for (UINT x = 0; x < kW; ++x) {
            const float tx = static_cast<float>(x) / static_cast<float>(kW - 1);
            const size_t idx = (static_cast<size_t>(y) * kW + x) * 4;
            pixels[idx + 0] = static_cast<uint8_t>(18 + tx * 45 + ty * 35);
            pixels[idx + 1] = static_cast<uint8_t>(24 + (1.0f - ty) * 55);
            pixels[idx + 2] = static_cast<uint8_t>(52 + ty * 90 + tx * 40);
            pixels[idx + 3] = 255;
        }
    }

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
    if (!CreateMipmappedTexture2D(device, context, kW, kH, pixels.data(), kW * 4, srv)) {
        return false;
    }

    outTexture.srv = std::move(srv);
    outTexture.width = kW;
    outTexture.height = kH;
    outTexture.isCustomPhoto = false;
    outTexture.sourcePath.clear();
    return true;
}

} // namespace lse
