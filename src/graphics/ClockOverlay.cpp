#include "graphics/ClockOverlay.h"

#include <cstdio>
#include <cwchar>
#include <vector>

namespace lse {

namespace {

constexpr const wchar_t* kDaysTR[7] = {
    L"Pazar", L"Pazartesi", L"Sal\u0131", L"\u00C7ar\u015Famba", L"Per\u015Fembe", L"Cuma", L"Cumartesi"
};
constexpr const wchar_t* kMonthsTR[12] = {
    L"Ocak", L"\u015Eubat", L"Mart", L"Nisan", L"May\u0131s", L"Haziran",
    L"Temmuz", L"A\u011Fustos", L"Eyl\u00FCl", L"Ekim", L"Kas\u0131m", L"Aral\u0131k"
};

constexpr const wchar_t* kDaysEN[7] = {
    L"Sunday", L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday"
};
constexpr const wchar_t* kMonthsEN[12] = {
    L"January", L"February", L"March", L"April", L"May", L"June",
    L"July", L"August", L"September", L"October", L"November", L"December"
};

} // namespace

bool ClockOverlay::Initialize(ID3D11Device* device) {
    Shutdown();
    if (!device) return false;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory_.GetAddressOf()))) {
        return false;
    }
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) {
        return false;
    }
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wicFactory_)))) {
        return false;
    }
    if (FAILED(wicFactory_->CreateBitmap(kWidth, kHeight, GUID_WICPixelFormat32bppPBGRA,
                                         WICBitmapCacheOnLoad, &wicBitmap_))) {
        return false;
    }

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f
    );
    if (FAILED(d2dFactory_->CreateWicBitmapRenderTarget(wicBitmap_.Get(), props, &d2dTarget_))) {
        return false;
    }
    d2dTarget_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    d2dTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    d2dTarget_->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush_);

    dwriteFactory_->CreateTextFormat(
        L"Poppins", nullptr, DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        78.0f, L"tr-TR", &fmtTime_
    );
    if (fmtTime_) {
        fmtTime_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmtTime_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    dwriteFactory_->CreateTextFormat(
        L"Poppins", nullptr, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        20.0f, L"tr-TR", &fmtDate_
    );
    if (fmtDate_) {
        fmtDate_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmtDate_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width = kWidth;
    td.Height = kHeight;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &texture_))) {
        return false;
    }
    if (FAILED(device->CreateShaderResourceView(texture_.Get(), nullptr, &srv_))) {
        return false;
    }

    return true;
}

void ClockOverlay::UpdateIfNeeded(ID3D11DeviceContext* context, bool turkishLocale) {
    if (!context || !d2dTarget_ || !wicBitmap_ || !texture_) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);

    if (st.wMinute == lastMinute_ && st.wHour == lastHour_ &&
        st.wDay == lastDay_ && turkishLocale == lastTurkish_) {
        return;
    }

    lastMinute_ = st.wMinute;
    lastHour_ = st.wHour;
    lastDay_ = st.wDay;
    lastTurkish_ = turkishLocale;

    wchar_t timeBuf[16] = {};
    swprintf(timeBuf, ARRAYSIZE(timeBuf), L"%02u:%02u", st.wHour, st.wMinute);

    wchar_t dateBuf[64] = {};
    const int dow = (st.wDayOfWeek < 7) ? st.wDayOfWeek : 0;
    const int mon = (st.wMonth >= 1 && st.wMonth <= 12) ? (st.wMonth - 1) : 0;
    if (turkishLocale) {
        swprintf(dateBuf, ARRAYSIZE(dateBuf), L"%ls, %u %ls", kDaysTR[dow], st.wDay, kMonthsTR[mon]);
    } else {
        swprintf(dateBuf, ARRAYSIZE(dateBuf), L"%ls, %ls %u", kDaysEN[dow], kMonthsEN[mon], st.wDay);
    }

    d2dTarget_->BeginDraw();
    d2dTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    // Subtle frosted glass pill backdrop for crystal-clear legibility on any wallpaper
    D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(14.0f, 10.0f, kWidth - 14.0f, kHeight - 10.0f), 26.0f, 26.0f);
    brush_->SetColor(D2D1::ColorF(0.05f, 0.07f, 0.13f, 0.34f));
    d2dTarget_->FillRoundedRectangle(pill, brush_.Get());
    brush_->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f));
    d2dTarget_->DrawRoundedRectangle(pill, brush_.Get(), 1.2f);

    // Soft shadow for time
    brush_->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.45f));
    d2dTarget_->DrawTextW(timeBuf, static_cast<UINT32>(wcslen(timeBuf)), fmtTime_.Get(),
                          D2D1::RectF(2.0f, 16.0f, static_cast<float>(kWidth) + 2.0f, 108.0f), brush_.Get());

    // Crisp luminous white time
    brush_->SetColor(D2D1::ColorF(0.98f, 0.99f, 1.0f, 0.96f));
    d2dTarget_->DrawTextW(timeBuf, static_cast<UINT32>(wcslen(timeBuf)), fmtTime_.Get(),
                          D2D1::RectF(0.0f, 14.0f, static_cast<float>(kWidth), 106.0f), brush_.Get());

    // Subtle date below
    brush_->SetColor(D2D1::ColorF(0.84f, 0.91f, 1.0f, 0.88f));
    d2dTarget_->DrawTextW(dateBuf, static_cast<UINT32>(wcslen(dateBuf)), fmtDate_.Get(),
                          D2D1::RectF(0.0f, 106.0f, static_cast<float>(kWidth), 144.0f), brush_.Get());

    d2dTarget_->EndDraw();

    // Copy WIC pixels to DX11 texture
    WICRect lockRect{ 0, 0, static_cast<INT>(kWidth), static_cast<INT>(kHeight) };
    Microsoft::WRL::ComPtr<IWICBitmapLock> lock;
    if (SUCCEEDED(wicBitmap_->Lock(&lockRect, WICBitmapLockRead, &lock))) {
        UINT stride = 0;
        UINT bufSize = 0;
        BYTE* ptr = nullptr;
        if (SUCCEEDED(lock->GetStride(&stride)) && SUCCEEDED(lock->GetDataPointer(&bufSize, &ptr)) && ptr) {
            context->UpdateSubresource(texture_.Get(), 0, nullptr, ptr, stride, 0);
        }
    }
}

void ClockOverlay::Shutdown() {
    srv_.Reset();
    texture_.Reset();
    fmtDate_.Reset();
    fmtTime_.Reset();
    brush_.Reset();
    d2dTarget_.Reset();
    wicBitmap_.Reset();
    wicFactory_.Reset();
    dwriteFactory_.Reset();
    d2dFactory_.Reset();
    lastMinute_ = -1;
}

} // namespace lse
