#pragma once

#include <d3d11.h>
#include <wrl/client.h>

namespace lse {

class PingPongBuffer {
public:
    PingPongBuffer() = default;
    ~PingPongBuffer() = default;

    PingPongBuffer(const PingPongBuffer&) = delete;
    PingPongBuffer& operator=(const PingPongBuffer&) = delete;

    bool Create(ID3D11Device* device, UINT width, UINT height);
    bool Resize(ID3D11Device* device, UINT width, UINT height);
    void Clear(ID3D11DeviceContext* context);
    void Swap();
    void Release();

    // Previous frame texture (bind to t0)
    ID3D11ShaderResourceView* GetReadSRV() const { return srvs_[readIndex_].Get(); }

    // Current frame render target
    ID3D11RenderTargetView* GetWriteRTV() const { return rtvs_[writeIndex_].Get(); }

    // Newly rendered texture (for blitting to backbuffer right before Swap)
    ID3D11ShaderResourceView* GetWriteSRV() const { return srvs_[writeIndex_].Get(); }

    UINT GetWidth() const { return width_; }
    UINT GetHeight() const { return height_; }

private:
    Microsoft::WRL::ComPtr<ID3D11Texture2D> textures_[2];
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtvs_[2];
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srvs_[2];

    int readIndex_ = 0;
    int writeIndex_ = 1;
    UINT width_ = 0;
    UINT height_ = 0;
};

} // namespace lse
