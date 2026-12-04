#pragma once

#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <cstdint>
#include <vector>

#include "graphics/PingPongBuffer.h"

namespace lse {

struct alignas(16) ShaderConstants {
    float iTime = 0.0f;
    float iDeltaTime = 0.0f;
    float iResolution[2] = { 0.0f, 0.0f };
    float iMouse[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float iAudioBands[16][4] = {};
    float iAudioEnergy[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float iBackgroundInfo[4] = { 1.0f, 1.0f, 0.0f, 1.0f }; // xy=size, z=hasPhoto, w=aspect
    float iParams0[4] = { 1.0f, 1.0f, 1.0f, 1.0f };        // x=speed, y=intensity, z=scale, w=mouseReact
    float iParams1[4] = { 1.0f, 1.0f, 0.0f, 0.5f };        // x=audioReact, y=blurGlow, z=colorShift, w=vignette
    float iBgColorA[4] = { 0.075f, 0.118f, 0.227f, 0.0f }; // rgb=top/primary bg color, w=colorShiftEnabled (0/1)
    float iBgColorB[4] = { 0.176f, 0.106f, 0.329f, 1.0f }; // rgb=bottom/secondary bg color
};
static_assert(sizeof(ShaderConstants) % 16 == 0, "ShaderConstants must be 16-byte aligned");

class DX11Renderer {
public:
    DX11Renderer() = default;
    ~DX11Renderer();

    DX11Renderer(const DX11Renderer&) = delete;
    DX11Renderer& operator=(const DX11Renderer&) = delete;

    bool Initialize(HWND hwnd, UINT width, UINT height);
    void Shutdown();

    bool Resize(UINT width, UINT height);
    void ClearHistory();

    // Renders activePixelShader into PingPongBuffer (reading iPrevFrame from t0, iBackground from t1,
    // and iBackgroundPrev from t2), blits + composites optional ClockOverlay to the backbuffer,
    // swaps PingPongBuffer, and presents.
    void RenderFrame(ID3D11PixelShader* activePixelShader,
                     const ShaderConstants& constants,
                     bool vsync,
                     ID3D11ShaderResourceView* backgroundSRV = nullptr,
                     ID3D11ShaderResourceView* backgroundPrevSRV = nullptr,
                     ID3D11ShaderResourceView* clockSRV = nullptr,
                     const float clockUvRect[4] = nullptr);

    // Renders a single offscreen GPU preview thumbnail (BGRA8) of any pixel shader.
    bool RenderShaderThumbnail(ID3D11PixelShader* pixelShader,
                               ID3D11ShaderResourceView* backgroundSRV,
                               const ShaderConstants& baseConstants,
                               UINT thumbW,
                               UINT thumbH,
                               std::vector<uint8_t>& outBgraPixels);

    ID3D11Device* GetDevice() const { return device_.Get(); }
    ID3D11DeviceContext* GetContext() const { return context_.Get(); }
    UINT GetWidth() const { return width_; }
    UINT GetHeight() const { return height_; }

private:
    bool CreateBackBufferRTV();
    bool CreatePipelineResources();

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain> swapChain_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> backBufferRTV_;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> fullscreenVS_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> blitPS_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constantBuffer_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> overlayBuffer_;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> linearClampSampler_;

    PingPongBuffer pingPong_;
    UINT width_ = 0;
    UINT height_ = 0;
};

} // namespace lse
