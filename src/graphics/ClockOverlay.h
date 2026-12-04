#pragma once

#include <d3d11.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace lse {

// Renders a razor-sharp Direct2D + DirectWrite minimalist desktop clock & date
// into a DX11 texture only when the minute or language changes (~0% CPU).
class ClockOverlay {
public:
    ClockOverlay() = default;
    ~ClockOverlay() = default;

    ClockOverlay(const ClockOverlay&) = delete;
    ClockOverlay& operator=(const ClockOverlay&) = delete;

    bool Initialize(ID3D11Device* device);
    void Shutdown();

    // Updates the GPU texture only if the current minute or language changed.
    void UpdateIfNeeded(ID3D11DeviceContext* context, bool turkishLocale);

    ID3D11ShaderResourceView* GetSRV() const { return srv_.Get(); }
    UINT GetWidth() const { return kWidth; }
    UINT GetHeight() const { return kHeight; }

private:
    static constexpr UINT kWidth = 520;
    static constexpr UINT kHeight = 164;

    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<IWICImagingFactory> wicFactory_;
    Microsoft::WRL::ComPtr<IWICBitmap> wicBitmap_;
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> d2dTarget_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtTime_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtDate_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv_;

    int lastMinute_ = -1;
    int lastHour_ = -1;
    int lastDay_ = -1;
    bool lastTurkish_ = true;
};

} // namespace lse
