#include "graphics/PingPongBuffer.h"

namespace lse {

bool PingPongBuffer::Create(ID3D11Device* device, UINT width, UINT height) {
    Release();

    if (!device || width == 0 || height == 0) {
        return false;
    }

    width_ = width;
    height_ = height;
    readIndex_ = 0;
    writeIndex_ = 1;

    // Prefer RGBA16F for high-precision fluid/feedback trails; fall back to RGBA8_UNORM if unsupported.
    DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    UINT formatSupport = 0;
    if (FAILED(device->CheckFormatSupport(format, &formatSupport)) ||
        !(formatSupport & D3D11_FORMAT_SUPPORT_RENDER_TARGET) ||
        !(formatSupport & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE)) {
        format = DXGI_FORMAT_R8G8B8A8_UNORM;
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width_;
    desc.Height = height_;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    for (int i = 0; i < 2; ++i) {
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &textures_[i]))) {
            Release();
            return false;
        }
        if (FAILED(device->CreateRenderTargetView(textures_[i].Get(), nullptr, &rtvs_[i]))) {
            Release();
            return false;
        }
        if (FAILED(device->CreateShaderResourceView(textures_[i].Get(), nullptr, &srvs_[i]))) {
            Release();
            return false;
        }
    }

    return true;
}

bool PingPongBuffer::Resize(ID3D11Device* device, UINT width, UINT height) {
    if (width == width_ && height == height_ && textures_[0] && textures_[1]) {
        return true;
    }
    return Create(device, width, height);
}

void PingPongBuffer::Clear(ID3D11DeviceContext* context) {
    if (!context) {
        return;
    }
    const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    for (int i = 0; i < 2; ++i) {
        if (rtvs_[i]) {
            context->ClearRenderTargetView(rtvs_[i].Get(), clearColor);
        }
    }
}

void PingPongBuffer::Swap() {
    readIndex_ = 1 - readIndex_;
    writeIndex_ = 1 - writeIndex_;
}

void PingPongBuffer::Release() {
    for (int i = 0; i < 2; ++i) {
        srvs_[i].Reset();
        rtvs_[i].Reset();
        textures_[i].Reset();
    }
    width_ = 0;
    height_ = 0;
}

} // namespace lse
