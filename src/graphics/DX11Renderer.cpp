#include "graphics/DX11Renderer.h"

#include <d3dcompiler.h>
#include <cstring>

namespace lse {

namespace {

constexpr const char* kFullscreenVSCode = R"(
struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut main(uint id : SV_VertexID) {
    VSOut o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return o;
}
)";

constexpr const char* kBlitPSCode = R"(
cbuffer OverlayParams : register(b1) {
    float4 clockRect; // xy = minUV, zw = maxUV; z <= x disables overlay
};

Texture2D srcTex   : register(t0);
Texture2D clockTex : register(t1);
SamplerState srcSampler : register(s0);

struct PSIn {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

float4 main(PSIn input) : SV_Target {
    float3 col = saturate(srcTex.Sample(srcSampler, input.uv).rgb);
    if (clockRect.z > clockRect.x &&
        input.uv.x >= clockRect.x && input.uv.x <= clockRect.z &&
        input.uv.y >= clockRect.y && input.uv.y <= clockRect.w) {
        float2 cuv = (input.uv - clockRect.xy) / (clockRect.zw - clockRect.xy);
        float4 clk = clockTex.Sample(srcSampler, cuv);
        // clockTex is premultiplied BGRA from Direct2D
        col = col * (1.0f - clk.a) + clk.rgb;
    }
    return float4(saturate(col), 1.0f);
}
)";

} // namespace

DX11Renderer::~DX11Renderer() {
    Shutdown();
}

bool DX11Renderer::Initialize(HWND hwnd, UINT width, UINT height) {
    Shutdown();

    if (!hwnd || width == 0 || height == 0) {
        return false;
    }

    width_ = width;
    height_ = height;

    UINT createFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
    createFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    const D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0
    };
    D3D_FEATURE_LEVEL createdLevel = D3D_FEATURE_LEVEL_11_0;

    auto tryCreate = [&](DXGI_SWAP_EFFECT swapEffect, UINT bufferCount) -> HRESULT {
        DXGI_SWAP_CHAIN_DESC scd{};
        scd.BufferCount = bufferCount;
        scd.BufferDesc.Width = width_;
        scd.BufferDesc.Height = height_;
        scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        scd.BufferDesc.RefreshRate.Numerator = 0;
        scd.BufferDesc.RefreshRate.Denominator = 1;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.OutputWindow = hwnd;
        scd.SampleDesc.Count = 1;
        scd.SampleDesc.Quality = 0;
        scd.Windowed = TRUE;
        scd.SwapEffect = swapEffect;
        scd.Flags = 0;

        return D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            createFlags,
            featureLevels,
            ARRAYSIZE(featureLevels),
            D3D11_SDK_VERSION,
            &scd,
            &swapChain_,
            &device_,
            &createdLevel,
            &context_
        );
    };

    // Try modern Flip-Model swapchain first; fall back to Discard if unavailable.
    HRESULT hr = tryCreate(DXGI_SWAP_EFFECT_FLIP_DISCARD, 2);
    if (FAILED(hr)) {
        // Retry without debug layer if debug SDK isn't installed
        if (createFlags & D3D11_CREATE_DEVICE_DEBUG) {
            createFlags &= ~D3D11_CREATE_DEVICE_DEBUG;
            hr = tryCreate(DXGI_SWAP_EFFECT_FLIP_DISCARD, 2);
        }
    }
    if (FAILED(hr)) {
        hr = tryCreate(DXGI_SWAP_EFFECT_DISCARD, 1);
    }
    if (FAILED(hr)) {
        return false;
    }

    // Disable Alt+Enter fullscreen switching on the wallpaper window
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    if (SUCCEEDED(device_.As(&dxgiDevice))) {
        Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
        if (SUCCEEDED(dxgiDevice->GetAdapter(&adapter))) {
            Microsoft::WRL::ComPtr<IDXGIFactory> factory;
            if (SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(&factory)))) {
                factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
            }
        }
    }

    if (!CreateBackBufferRTV()) {
        Shutdown();
        return false;
    }

    if (!CreatePipelineResources()) {
        Shutdown();
        return false;
    }

    if (!pingPong_.Create(device_.Get(), width_, height_)) {
        Shutdown();
        return false;
    }

    pingPong_.Clear(context_.Get());
    return true;
}

bool DX11Renderer::CreateBackBufferRTV() {
    backBufferRTV_.Reset();

    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer)))) {
        return false;
    }
    if (FAILED(device_->CreateRenderTargetView(backBuffer.Get(), nullptr, &backBufferRTV_))) {
        return false;
    }
    return true;
}

bool DX11Renderer::CreatePipelineResources() {
    // 1. Fullscreen SV_VertexID Vertex Shader
    {
        Microsoft::WRL::ComPtr<ID3DBlob> vsBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> errBlob;
        HRESULT hr = D3DCompile(
            kFullscreenVSCode,
            std::strlen(kFullscreenVSCode),
            "FullscreenVS",
            nullptr,
            nullptr,
            "main",
            "vs_5_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0,
            &vsBlob,
            &errBlob
        );
        if (FAILED(hr)) {
            if (errBlob) {
                OutputDebugStringA(static_cast<const char*>(errBlob->GetBufferPointer()));
            }
            return false;
        }
        if (FAILED(device_->CreateVertexShader(
                vsBlob->GetBufferPointer(),
                vsBlob->GetBufferSize(),
                nullptr,
                &fullscreenVS_))) {
            return false;
        }
    }

    // 2. Blit Pixel Shader (PingPong -> SwapChain backbuffer)
    {
        Microsoft::WRL::ComPtr<ID3DBlob> psBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> errBlob;
        HRESULT hr = D3DCompile(
            kBlitPSCode,
            std::strlen(kBlitPSCode),
            "BlitPS",
            nullptr,
            nullptr,
            "main",
            "ps_5_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0,
            &psBlob,
            &errBlob
        );
        if (FAILED(hr)) {
            if (errBlob) {
                OutputDebugStringA(static_cast<const char*>(errBlob->GetBufferPointer()));
            }
            return false;
        }
        if (FAILED(device_->CreatePixelShader(
                psBlob->GetBufferPointer(),
                psBlob->GetBufferSize(),
                nullptr,
                &blitPS_))) {
            return false;
        }
    }

    // 3. Dynamic Constant Buffers (b0 = ShaderConstants, b1 = OverlayParams)
    {
        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = sizeof(ShaderConstants);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(device_->CreateBuffer(&cbd, nullptr, &constantBuffer_))) {
            return false;
        }
        cbd.ByteWidth = 16;
        if (FAILED(device_->CreateBuffer(&cbd, nullptr, &overlayBuffer_))) {
            return false;
        }
    }

    // 4. Linear Clamp Sampler (s0)
    {
        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sd.MinLOD = 0.0f;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(device_->CreateSamplerState(&sd, &linearClampSampler_))) {
            return false;
        }
    }

    return true;
}

bool DX11Renderer::Resize(UINT width, UINT height) {
    if (!swapChain_ || !device_ || width == 0 || height == 0) {
        return false;
    }

    width_ = width;
    height_ = height;

    context_->OMSetRenderTargets(0, nullptr, nullptr);
    backBufferRTV_.Reset();

    if (FAILED(swapChain_->ResizeBuffers(0, width_, height_, DXGI_FORMAT_UNKNOWN, 0))) {
        return false;
    }

    if (!CreateBackBufferRTV()) {
        return false;
    }

    if (!pingPong_.Resize(device_.Get(), width_, height_)) {
        return false;
    }

    pingPong_.Clear(context_.Get());
    return true;
}

void DX11Renderer::ClearHistory() {
    pingPong_.Clear(context_.Get());
}

void DX11Renderer::RenderFrame(
    ID3D11PixelShader* activePixelShader,
    const ShaderConstants& constants,
    bool vsync,
    ID3D11ShaderResourceView* backgroundSRV,
    ID3D11ShaderResourceView* backgroundPrevSRV,
    ID3D11ShaderResourceView* clockSRV,
    const float clockUvRect[4]) {
    if (!context_ || !swapChain_ || !backBufferRTV_) {
        return;
    }

    // Update constant buffer (b0)
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(context_->Map(constantBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, &constants, sizeof(ShaderConstants));
        context_->Unmap(constantBuffer_.Get(), 0);
    }

    // Update overlay buffer (b1)
    float rectData[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (clockSRV && clockUvRect) {
        std::memcpy(rectData, clockUvRect, sizeof(rectData));
    }
    if (SUCCEEDED(context_->Map(overlayBuffer_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        std::memcpy(mapped.pData, rectData, sizeof(rectData));
        context_->Unmap(overlayBuffer_.Get(), 0);
    }

    D3D11_VIEWPORT vp{};
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = static_cast<float>(width_);
    vp.Height = static_cast<float>(height_);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;

    ID3D11ShaderResourceView* nullSRVs[3] = { nullptr, nullptr, nullptr };
    ID3D11SamplerState* sampler = linearClampSampler_.Get();
    ID3D11Buffer* cbs[2] = { constantBuffer_.Get(), overlayBuffer_.Get() };

    context_->IASetInputLayout(nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(fullscreenVS_.Get(), nullptr, 0);
    context_->RSSetViewports(1, &vp);
    context_->PSSetSamplers(0, 1, &sampler);
    context_->PSSetConstantBuffers(0, 2, cbs);

    if (activePixelShader) {
        // Pass 1: Render active shader into PingPong write RTV while reading t0=iPrevFrame, t1=iBackground, t2=iBackgroundPrev
        ID3D11RenderTargetView* writeRTV = pingPong_.GetWriteRTV();
        ID3D11ShaderResourceView* pass1SRVs[3] = {
            pingPong_.GetReadSRV(),
            backgroundSRV,
            backgroundPrevSRV ? backgroundPrevSRV : backgroundSRV
        };

        context_->PSSetShaderResources(0, 3, nullSRVs);
        context_->OMSetRenderTargets(1, &writeRTV, nullptr);
        context_->PSSetShaderResources(0, 3, pass1SRVs);
        context_->PSSetShader(activePixelShader, nullptr, 0);
        context_->Draw(3, 0);

        // Unbind SRVs and RTV before pass 2 to prevent D3D11 resource hazards
        context_->PSSetShaderResources(0, 3, nullSRVs);
        context_->OMSetRenderTargets(0, nullptr, nullptr);

        // Pass 2: Blit newly rendered PingPong texture + composite optional ClockOverlay to SwapChain backbuffer
        ID3D11RenderTargetView* bbRTV = backBufferRTV_.Get();
        ID3D11ShaderResourceView* pass2SRVs[2] = { pingPong_.GetWriteSRV(), clockSRV };

        context_->OMSetRenderTargets(1, &bbRTV, nullptr);
        context_->PSSetShaderResources(0, 2, pass2SRVs);
        context_->PSSetShader(blitPS_.Get(), nullptr, 0);
        context_->Draw(3, 0);

        context_->PSSetShaderResources(0, 2, nullSRVs);

        // Swap ping-pong buffers for the next frame
        pingPong_.Swap();
    } else {
        const float clearColor[4] = { 0.02f, 0.02f, 0.04f, 1.0f };
        ID3D11RenderTargetView* bbRTV = backBufferRTV_.Get();
        context_->OMSetRenderTargets(1, &bbRTV, nullptr);
        context_->ClearRenderTargetView(bbRTV, clearColor);
    }

    swapChain_->Present(vsync ? 1 : 0, 0);
}

void DX11Renderer::Shutdown() {
    if (context_) {
        context_->ClearState();
        context_->Flush();
    }
    pingPong_.Release();
    linearClampSampler_.Reset();
    overlayBuffer_.Reset();
    constantBuffer_.Reset();
    blitPS_.Reset();
    fullscreenVS_.Reset();
    backBufferRTV_.Reset();
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
    width_ = 0;
    height_ = 0;
}

} // namespace lse
