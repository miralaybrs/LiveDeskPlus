#include "core/ControlPanel.h"

#include <commdlg.h>
#include <shellapi.h>
#include <wincodec.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwctype>

namespace lse {

namespace {

inline D2D1_COLOR_F Hex(uint32_t rgb, float a = 1.0f) {
    return D2D1::ColorF(
        static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
        static_cast<float>(rgb & 0xFF) / 255.0f,
        a
    );
}

inline bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

struct SliderSpec {
    const wchar_t* labelTR;
    const wchar_t* labelEN;
    float minVal;
    float maxVal;
    float defaultVal;
};

constexpr SliderSpec kSliderSpecs[8] = {
    { L"H\u0131z",                 L"Speed",           0.00f, 3.00f, 1.00f },
    { L"Yo\u011Funluk",            L"Intensity",       0.00f, 2.50f, 1.00f },
    { L"\u00D6l\u00E7ek / S\u0131kl\u0131k", L"Scale / Density", 0.30f, 2.50f, 1.00f },
    { L"Fare Tepkisi",             L"Mouse React",     0.00f, 2.50f, 1.00f },
    { L"Ses Tepkisi",              L"Audio React",     0.00f, 2.50f, 1.00f },
    { L"Bulan\u0131kl\u0131k / Par\u0131lt\u0131", L"Blur / Glow", 0.00f, 2.50f, 1.00f },
    { L"Renk Kayd\u0131rma",       L"Color Shift",     0.00f, 1.00f, 0.00f },
    { L"Vinyet",                   L"Vignette",        0.00f, 1.50f, 0.50f }
};

struct BgGradientPreset {
    COLORREF colA;
    COLORREF colB;
};

constexpr BgGradientPreset kBgPresets[10] = {
    { RGB(29, 46, 94),   RGB(76, 45, 140)  }, // Aurora Indigo
    { RGB(45, 31, 110),  RGB(139, 47, 201) }, // Cyber Violet
    { RGB(22, 101, 138), RGB(34, 184, 207) }, // Tropical Ocean
    { RGB(184, 59, 94),  RGB(240, 138, 93) }, // Sunset Coral
    { RGB(116, 192, 252), RGB(208, 235, 255) }, // Sky Breeze (Bright)
    { RGB(248, 187, 208), RGB(179, 229, 252) }, // Cotton Candy (Pastel)
    { RGB(255, 216, 168), RGB(255, 243, 191) }, // Peach Cream (Warm Light)
    { RGB(150, 242, 215), RGB(227, 250, 252) }, // Mint Pearl (Fresh Light)
    { RGB(208, 191, 255), RGB(243, 217, 250) }, // Lavender Mist (Pastel)
    { RGB(233, 236, 239), RGB(255, 255, 255) }  // Snow Pearl (Pure Light)
};

inline D2D1_COLOR_F ColorRefToD2D(COLORREF c, float a = 1.0f) {
    return D2D1::ColorF(
        static_cast<float>(GetRValue(c)) / 255.0f,
        static_cast<float>(GetGValue(c)) / 255.0f,
        static_cast<float>(GetBValue(c)) / 255.0f,
        a
    );
}

bool PickCustomColorDialog(HWND owner, COLORREF& inOutColor) {
    static COLORREF customColors[16] = {
        RGB(19, 30, 58), RGB(45, 27, 84), RGB(13, 43, 62), RGB(18, 91, 107),
        RGB(48, 22, 54), RGB(115, 44, 62), RGB(14, 41, 36), RGB(25, 77, 68),
        RGB(22, 18, 51), RGB(78, 29, 112), RGB(24, 30, 44), RGB(46, 56, 78),
        RGB(56, 189, 248), RGB(99, 102, 241), RGB(168, 85, 247), RGB(236, 72, 153)
    };
    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(CHOOSECOLORW);
    cc.hwndOwner = owner;
    cc.lpCustColors = customColors;
    cc.rgbResult = inOutColor;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc)) {
        inOutColor = cc.rgbResult;
        return true;
    }
    return false;
}

constexpr float kShaderRowH = 42.0f;
constexpr float kShaderRowGap = 6.0f;

void EnableModernWindowChrome(HWND hwnd) {
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto proc = reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute"));
    auto fn = reinterpret_cast<DwmSetAttrFn>(proc);
    if (fn) {
        BOOL dark = TRUE;
        if (FAILED(fn(hwnd, 20, &dark, sizeof(dark)))) {
            fn(hwnd, 19, &dark, sizeof(dark));
        }
        DWORD cornerPref = 2; // DWMWCP_ROUND
        fn(hwnd, 33, &cornerPref, sizeof(cornerPref));
        // Match airy slate-indigo top background (#1A233A)
        COLORREF captionCol = RGB(26, 35, 58);
        fn(hwnd, 35, &captionCol, sizeof(captionCol));
    }
    FreeLibrary(dwm);
}

std::wstring FormatShaderName(const std::filesystem::path& path) {
    std::wstring stem = path.stem().wstring();
    bool capNext = true;
    for (wchar_t& ch : stem) {
        if (ch == L'_' || ch == L'-') {
            ch = L' ';
            capNext = true;
        } else if (capNext) {
            ch = static_cast<wchar_t>(std::towupper(ch));
            capNext = false;
        }
    }
    return stem;
}

bool IsPhotoShader(const std::filesystem::path& path) {
    std::wstring lower = path.stem().wstring();
    for (wchar_t& c : lower) c = static_cast<wchar_t>(std::towlower(c));
    return lower.find(L"photo") != std::wstring::npos ||
           lower.find(L"studio") != std::wstring::npos ||
           lower.find(L"custom") != std::wstring::npos;
}

void GetShaderTag(const std::filesystem::path& path, const wchar_t*& outText, uint32_t& outHex) {
    std::wstring lower = path.stem().wstring();
    for (wchar_t& c : lower) c = static_cast<wchar_t>(std::towlower(c));

    if (lower.find(L"photo") != std::wstring::npos) {
        outText = L"PHOTO";
        outHex = 0x38BDF8;
    } else if (lower.find(L"audio") != std::wstring::npos) {
        outText = L"AUDIO";
        outHex = 0xC084FC;
    } else if (lower.find(L"fluid") != std::wstring::npos) {
        outText = L"FLUID";
        outHex = 0x34D399;
    } else if (lower.find(L"custom") != std::wstring::npos) {
        outText = L"STUDIO";
        outHex = 0xFBBF24;
    } else {
        outText = L"FX";
        outHex = 0xCBD5E1;
    }
}

bool PathsEqual(const std::filesystem::path& a, const std::filesystem::path& b) {
    if (a.empty() || b.empty()) return false;
    std::error_code ec;
    return a == b || std::filesystem::equivalent(a, b, ec);
}

void DrawBitmapCover(ID2D1RenderTarget* rt, ID2D1Bitmap* bmp, const D2D1_RECT_F& dst, float opacity = 1.0f) {
    if (!rt || !bmp) return;
    const D2D1_SIZE_F bmpSz = bmp->GetSize();
    const float dstW = dst.right - dst.left;
    const float dstH = dst.bottom - dst.top;
    const float dstAspect = dstW / std::max(1.0f, dstH);
    const float bmpAspect = bmpSz.width / std::max(1.0f, bmpSz.height);

    D2D1_RECT_F srcRc = D2D1::RectF(0, 0, bmpSz.width, bmpSz.height);
    if (bmpAspect > dstAspect) {
        const float keepW = bmpSz.height * dstAspect;
        srcRc.left = (bmpSz.width - keepW) * 0.5f;
        srcRc.right = srcRc.left + keepW;
    } else {
        const float keepH = bmpSz.width / dstAspect;
        srcRc.top = (bmpSz.height - keepH) * 0.5f;
        srcRc.bottom = srcRc.top + keepH;
    }
    rt->DrawBitmap(bmp, dst, opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, srcRc);
}

} // namespace

ControlPanel::~ControlPanel() {
    Destroy();
}

bool ControlPanel::InitDirect2D() {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory_.GetAddressOf()))) {
        return false;
    }
    if (FAILED(DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) {
        return false;
    }

    // Request Poppins (automatically falls back gracefully to Segoe UI if Poppins is not installed)
    auto makeFmt = [&](float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                       Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
        dwriteFactory_->CreateTextFormat(
            L"Poppins", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            size, L"tr-TR", &out
        );
        if (out) {
            out->SetTextAlignment(align);
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    };

    makeFmt(21.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,  fmtHeader_);
    makeFmt(12.0f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING,  fmtSubtitle_);
    makeFmt(11.0f, DWRITE_FONT_WEIGHT_BOLD,      DWRITE_TEXT_ALIGNMENT_LEADING,  fmtSection_);
    makeFmt(13.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING,  fmtRegular_);
    makeFmt(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,   fmtRegularBold_);
    makeFmt(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,   fmtSmall_);
    makeFmt(10.0f, DWRITE_FONT_WEIGHT_BOLD,      DWRITE_TEXT_ALIGNMENT_CENTER,   fmtBadge_);
    makeFmt(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, fmtValue_);
    return true;
}

bool ControlPanel::EnsureRenderTarget() {
    if (rt_) return true;
    if (!d2dFactory_ || !hwnd_) return false;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    D2D1_SIZE_U size = D2D1::SizeU(
        static_cast<UINT32>(std::max<long>(1, rc.right - rc.left)),
        static_cast<UINT32>(std::max<long>(1, rc.bottom - rc.top))
    );

    D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties();
    rtProps.dpiX = 96.0f;
    rtProps.dpiY = 96.0f;

    if (FAILED(d2dFactory_->CreateHwndRenderTarget(
            rtProps,
            D2D1::HwndRenderTargetProperties(hwnd_, size),
            &rt_))) {
        return false;
    }

    rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    rt_->CreateSolidColorBrush(Hex(0xFFFFFF), &solidBrush_);

    // Soft, airy modern slate-indigo diagonal canvas gradient (lighter, not pitch black)
    {
        D2D1_GRADIENT_STOP bgStops[3] = {
            { 0.0f, Hex(0x1A233A) },
            { 0.52f, Hex(0x212B48) },
            { 1.0f, Hex(0x2B254D) }
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> col;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(bgStops, 3, &col))) {
            rt_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(
                    D2D1::Point2F(0, 0),
                    D2D1::Point2F(static_cast<float>(kClientW), static_cast<float>(kClientH))
                ),
                col.Get(),
                &bgGradBrush_
            );
        }
    }

    // Cyan -> Indigo -> Violet gradient for sliders
    {
        D2D1_GRADIENT_STOP stops[3] = {
            { 0.0f, Hex(0x38BDF8) },
            { 0.55f, Hex(0x6366F1) },
            { 1.0f, Hex(0xA855F7) }
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stopCol;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(stops, 3, &stopCol))) {
            rt_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(300, 0)),
                stopCol.Get(),
                &accentGradBrush_
            );
        }
    }

    // Primary button blue-indigo gradient
    {
        D2D1_GRADIENT_STOP btnStops[2] = {
            { 0.0f, Hex(0x3B82F6) },
            { 1.0f, Hex(0x6366F1) }
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> btnStopCol;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(btnStops, 2, &btnStopCol))) {
            rt_->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(160, 36)),
                btnStopCol.Get(),
                &primaryBtnGradBrush_
            );
        }
    }

    loadedThumbPath_.clear();
    ReloadPhotoThumbnail();
    ReloadGalleryThumbnails();
    return true;
}

void ControlPanel::DiscardRenderTarget() {
    galleryThumbs_.clear();
    photoThumbBitmap_.Reset();
    primaryBtnGradBrush_.Reset();
    accentGradBrush_.Reset();
    bgGradBrush_.Reset();
    solidBrush_.Reset();
    rt_.Reset();
    loadedThumbPath_.clear();
}

Microsoft::WRL::ComPtr<ID2D1Bitmap> ControlPanel::LoadD2DBitmapFromFile(
    const std::filesystem::path& path, UINT maxWidth) const {
    Microsoft::WRL::ComPtr<ID2D1Bitmap> outBmp;
    if (!rt_ || path.empty()) return outBmp;

    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return outBmp;

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool shouldUninit = SUCCEEDED(comHr);
    {
        Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));

        Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
        if (SUCCEEDED(hr)) {
            hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
        }
        Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
        if (SUCCEEDED(hr)) {
            hr = decoder->GetFrame(0, &frame);
        }

        UINT w = 0, h = 0;
        if (SUCCEEDED(hr)) {
            hr = frame->GetSize(&w, &h);
        }

        Microsoft::WRL::ComPtr<IWICBitmapSource> src = frame;
        if (SUCCEEDED(hr) && w > maxWidth) {
            const UINT newW = maxWidth;
            const UINT newH = std::max<UINT>(1, static_cast<UINT>((static_cast<double>(h) * maxWidth) / static_cast<double>(w)));
            Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
            if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                SUCCEEDED(scaler->Initialize(frame.Get(), newW, newH, WICBitmapInterpolationModeFant))) {
                src = scaler;
            }
        }

        Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
        if (SUCCEEDED(hr)) {
            hr = factory->CreateFormatConverter(&converter);
        }
        if (SUCCEEDED(hr)) {
            hr = converter->Initialize(src.Get(), GUID_WICPixelFormat32bppPBGRA,
                                       WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
        }
        if (SUCCEEDED(hr)) {
            rt_->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &outBmp);
        }
    }
    if (shouldUninit) {
        CoUninitialize();
    }
    return outBmp;
}

void ControlPanel::ReloadPhotoThumbnail() {
    if (!rt_ || !callbacks_.getActivePhotoPath) return;
    const auto path = callbacks_.getActivePhotoPath();
    if (path == loadedThumbPath_) return;
    loadedThumbPath_ = path;
    photoThumbBitmap_ = LoadD2DBitmapFromFile(path, 720);
}

void ControlPanel::ReloadGalleryThumbnails() {
    if (!rt_ || !callbacks_.getPresetWallpapers) return;
    const auto presets = callbacks_.getPresetWallpapers();

    // Avoid reloading if list matches
    if (presets.size() == galleryThumbs_.size()) {
        bool same = true;
        for (size_t i = 0; i < presets.size(); ++i) {
            if (!PathsEqual(presets[i], galleryThumbs_[i].path)) {
                same = false;
                break;
            }
        }
        if (same) return;
    }

    galleryThumbs_.clear();
    const size_t maxCount = std::min<size_t>(presets.size(), 5);
    const float stripLeft = cardPhoto_.left + 16.0f;
    const float stripRight = cardPhoto_.right - 16.0f;
    const float stripTop = photoPreviewRect_.bottom + 12.0f;
    const float stripBot = cardPhoto_.bottom - 12.0f;
    const float gap = 10.0f;
    const float thumbW = (stripRight - stripLeft - gap * 4.0f) / 5.0f;

    for (size_t i = 0; i < maxCount; ++i) {
        GalleryThumb gt;
        gt.path = presets[i];
        const float x = stripLeft + static_cast<float>(i) * (thumbW + gap);
        gt.rect = D2D1::RectF(x, stripTop, x + thumbW, stripBot);
        gt.bitmap = LoadD2DBitmapFromFile(presets[i], 220);
        galleryThumbs_.push_back(std::move(gt));
    }
}

bool ControlPanel::Create(HINSTANCE hInstance, ControlPanelCallbacks callbacks) {
    hInstance_ = hInstance;
    callbacks_ = std::move(callbacks);
    appIcon_ = CreateLiveShaderIcon(32);

    if (!InitDirect2D()) {
        return false;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &ControlPanel::StaticWndProc;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = appIcon_;
    wc.hIconSm = appIcon_;
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kWindowClassName;

    if (!RegisterClassExW(&wc)) {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
    }
    classRegistered_ = true;

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT wr{ 0, 0, kClientW, kClientH };
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    const int winW = wr.right - wr.left;
    const int winH = wr.bottom - wr.top;
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);

    hwnd_ = CreateWindowExW(
        0,
        kWindowClassName,
        L"LIVEDESK PLUS v1.1",
        style,
        (screenW - winW) / 2,
        (screenH - winH) / 2,
        winW,
        winH,
        nullptr,
        nullptr,
        hInstance_,
        this
    );

    if (!hwnd_) {
        return false;
    }

    SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(appIcon_));
    SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(appIcon_));
    EnableModernWindowChrome(hwnd_);
    BuildLayout();
    RefreshState();
    return true;
}

void ControlPanel::BuildLayout() {
    cardLeft_   = D2D1::RectF(22.0f, 78.0f, 382.0f, 742.0f);
    cardPhoto_  = D2D1::RectF(402.0f, 78.0f, 1198.0f, 306.0f);
    photoPreviewRect_ = D2D1::RectF(cardPhoto_.left + 14.0f, cardPhoto_.top + 14.0f, cardPhoto_.right - 14.0f, cardPhoto_.top + 140.0f);
    cardParams_ = D2D1::RectF(402.0f, 324.0f, 1198.0f, 742.0f);
    listViewport_ = D2D1::RectF(cardLeft_.left + 14.0f, cardLeft_.top + 84.0f, cardLeft_.right - 14.0f, cardLeft_.bottom - 68.0f);

    buttons_.clear();

    // Top Header Controls
    buttons_.push_back({ ButtonId::LangToggle,      D2D1::RectF(616.0f, 22.0f, 696.0f, 52.0f), false, false, false, true });
    buttons_.push_back({ ButtonId::AutoStartToggle, D2D1::RectF(706.0f, 22.0f, 916.0f, 52.0f), false, false, false, true });
    buttons_.push_back({ ButtonId::ExitApp,         D2D1::RectF(1120.0f, 22.0f, 1198.0f, 52.0f), false, true,  false, true });

    // Left sidebar filter tabs
    const float tabY1 = cardLeft_.top + 44.0f;
    const float tabY2 = cardLeft_.top + 72.0f;
    buttons_.push_back({ ButtonId::TabAll,     D2D1::RectF(cardLeft_.left + 14.0f,  tabY1, cardLeft_.left + 120.0f, tabY2), false, false, false, true });
    buttons_.push_back({ ButtonId::TabPhoto,   D2D1::RectF(cardLeft_.left + 126.0f, tabY1, cardLeft_.left + 236.0f, tabY2), false, false, false, true });
    buttons_.push_back({ ButtonId::TabShaders, D2D1::RectF(cardLeft_.left + 242.0f, tabY1, cardLeft_.right - 14.0f, tabY2), false, false, false, true });

    // Left sidebar bottom actions
    const float actY1 = cardLeft_.bottom - 52.0f;
    const float actY2 = cardLeft_.bottom - 14.0f;
    buttons_.push_back({ ButtonId::NewShader,  D2D1::RectF(cardLeft_.left + 14.0f,  actY1, cardLeft_.left + 198.0f, actY2), true,  false, false, false });
    buttons_.push_back({ ButtonId::EditShader, D2D1::RectF(cardLeft_.left + 206.0f, actY1, cardLeft_.right - 14.0f, actY2), false, false, false, false });

    // Photo preview floating buttons (top-right: Slideshow; bottom-right: Select Photo & Desktop WP)
    buttons_.push_back({ ButtonId::SlideshowCycle,   D2D1::RectF(photoPreviewRect_.right - 166.0f, photoPreviewRect_.top + 10.0f, photoPreviewRect_.right - 12.0f, photoPreviewRect_.top + 38.0f), false, false, true, true });
    const float phY1 = photoPreviewRect_.bottom - 44.0f;
    const float phY2 = photoPreviewRect_.bottom - 12.0f;
    buttons_.push_back({ ButtonId::SelectPhoto,      D2D1::RectF(photoPreviewRect_.right - 270.0f, phY1, photoPreviewRect_.right - 132.0f, phY2), true,  false, false, true });
    buttons_.push_back({ ButtonId::DesktopWallpaper, D2D1::RectF(photoPreviewRect_.right - 124.0f, phY1, photoPreviewRect_.right - 12.0f,  phY2), false, false, true,  true });

    // Right card preset pills
    const float prY1 = cardParams_.top + 14.0f;
    const float prY2 = cardParams_.top + 40.0f;
    buttons_.push_back({ ButtonId::PresetDefault, D2D1::RectF(cardParams_.right - 270.0f, prY1, cardParams_.right - 180.0f, prY2), false, false, false, true });
    buttons_.push_back({ ButtonId::PresetCalm,    D2D1::RectF(cardParams_.right - 172.0f, prY1, cardParams_.right - 98.0f,  prY2), false, false, false, true });
    buttons_.push_back({ ButtonId::PresetNeon,    D2D1::RectF(cardParams_.right - 90.0f,  prY1, cardParams_.right - 18.0f,  prY2), false, false, false, true });

    // 2-Column x 4-Row Pro Slider Grid (extra spacious for 1220px width)
    const float colW = 362.0f;
    const float colGap = 32.0f;
    const float startX = cardParams_.left + 20.0f;
    const float startY = cardParams_.top + 56.0f;
    for (int i = 0; i < kNumSliders; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const float x = startX + static_cast<float>(col) * (colW + colGap);
        const float y = startY + static_cast<float>(row) * 58.0f;
        sliderTracks_[i]   = D2D1::RectF(x, y + 24.0f, x + colW, y + 30.0f);
        sliderHitRects_[i] = D2D1::RectF(x - 8.0f, y + 8.0f, x + colW + 8.0f, y + 44.0f);
    }

    // Background Gradient Swatches (10 dark + bright/pastel presets) + Custom Color A/B + Color Shift Toggle
    const float colorRowY1 = cardParams_.bottom - 108.0f;
    const float colorRowY2 = cardParams_.bottom - 78.0f;
    const float swStartX = cardParams_.left + 132.0f;
    for (int i = 0; i < kNumBgSwatches; ++i) {
        const float sx = swStartX + static_cast<float>(i) * 30.0f;
        bgSwatchRects_[i] = D2D1::RectF(sx, colorRowY1 + 3.0f, sx + 24.0f, colorRowY2 - 3.0f);
    }
    buttons_.push_back({ ButtonId::PickBgColorA,     D2D1::RectF(swStartX + 308.0f, colorRowY1, swStartX + 372.0f, colorRowY2), false, false, false, true });
    buttons_.push_back({ ButtonId::PickBgColorB,     D2D1::RectF(swStartX + 378.0f, colorRowY1, swStartX + 442.0f, colorRowY2), false, false, false, true });
    buttons_.push_back({ ButtonId::ColorShiftToggle, D2D1::RectF(cardParams_.right - 196.0f, colorRowY1, cardParams_.right - 20.0f, colorRowY2), false, false, false, true });

    // Bottom Dock inside cardParams_ (FPS | Clock Widget | Pause & Reload)
    const float dockY1 = cardParams_.bottom - 50.0f;
    const float dockY2 = cardParams_.bottom - 14.0f;
    buttons_.push_back({ ButtonId::Fps30,         D2D1::RectF(cardParams_.left + 20.0f,   dockY1, cardParams_.left + 90.0f,   dockY2), false, false, false, true });
    buttons_.push_back({ ButtonId::Fps60,         D2D1::RectF(cardParams_.left + 96.0f,   dockY1, cardParams_.left + 166.0f,  dockY2), false, false, false, true });
    buttons_.push_back({ ButtonId::FpsVSync,      D2D1::RectF(cardParams_.left + 172.0f,  dockY1, cardParams_.left + 242.0f,  dockY2), false, false, false, true });
    buttons_.push_back({ ButtonId::ClockToggle,   D2D1::RectF(cardParams_.left + 266.0f,  dockY1, cardParams_.left + 402.0f,  dockY2), false, false, false, true });
    buttons_.push_back({ ButtonId::ClockPosCycle, D2D1::RectF(cardParams_.left + 408.0f,  dockY1, cardParams_.left + 542.0f,  dockY2), false, false, false, true });
    buttons_.push_back({ ButtonId::PauseResume,   D2D1::RectF(cardParams_.right - 210.0f, dockY1, cardParams_.right - 114.0f, dockY2), false, false, false, true });
    buttons_.push_back({ ButtonId::Reload,        D2D1::RectF(cardParams_.right - 106.0f, dockY1, cardParams_.right - 20.0f,  dockY2), false, false, false, true });

    // Bottom footer clickable website link rect
    websiteLinkRect_ = D2D1::RectF(1036.0f, 752.0f, 1198.0f, 778.0f);
}

const wchar_t* ControlPanel::ButtonLabel(ButtonId id, bool paused, bool autoStart) const {
    const bool tr = (lang_ == Language::TR);
    switch (id) {
        case ButtonId::LangToggle:       return tr ? L"TR  |  EN" : L"EN  |  TR";
        case ButtonId::AutoStartToggle:  return tr ? (autoStart ? L"Ba\u015Flang\u0131\u00E7ta A\u00E7: A\u00C7IK" : L"Ba\u015Flang\u0131\u00E7ta A\u00E7: KAPALI")
                                                   : (autoStart ? L"Start with Windows: ON" : L"Start with Windows: OFF");
        case ButtonId::TabAll:           return tr ? L"T\u00FCm\u00FC" : L"All";
        case ButtonId::TabPhoto:         return tr ? L"Foto\u011Fraf" : L"Photo";
        case ButtonId::TabShaders:       return L"Shaders";
        case ButtonId::NewShader:        return tr ? L"+ Yeni Efekt" : L"+ New Custom";
        case ButtonId::EditShader:       return tr ? L"HLSL D\u00FCzenle" : L"Edit HLSL";
        case ButtonId::SelectPhoto:      return tr ? L"Foto\u011Fraf Se\u00E7..." : L"Select Photo...";
        case ButtonId::DesktopWallpaper: return tr ? L"Masa\u00FCst\u00FC" : L"Desktop WP";
        case ButtonId::SlideshowCycle: {
            const int mins = callbacks_.getSlideshowMinutes ? callbacks_.getSlideshowMinutes() : 0;
            if (mins <= 0) return tr ? L"Slayt: Kapal\u0131" : L"Slideshow: Off";
            if (mins == 1) return tr ? L"Slayt: 1 dk" : L"Slideshow: 1m";
            if (mins == 5) return tr ? L"Slayt: 5 dk" : L"Slideshow: 5m";
            return tr ? L"Slayt: 15 dk" : L"Slideshow: 15m";
        }
        case ButtonId::ClockToggle: {
            const bool clk = callbacks_.isClockEnabled ? callbacks_.isClockEnabled() : false;
            return tr ? (clk ? L"Saat: A\u00C7IK" : L"Saat: KAPALI") : (clk ? L"Clock: ON" : L"Clock: OFF");
        }
        case ButtonId::ClockPosCycle: {
            const int pos = callbacks_.getClockPosition ? callbacks_.getClockPosition() : 0;
            if (pos == 0) return tr ? L"Konum: Sa\u011F \u00DCst" : L"Pos: Top-Right";
            if (pos == 1) return tr ? L"Konum: Orta" : L"Pos: Center";
            if (pos == 2) return tr ? L"Konum: Sol Alt" : L"Pos: Bot-Left";
            return tr ? L"Konum: Sa\u011F Alt" : L"Pos: Bot-Right";
        }
        case ButtonId::PresetDefault:    return tr ? L"Varsay\u0131lan" : L"Default";
        case ButtonId::PresetCalm:       return tr ? L"Sakin" : L"Calm";
        case ButtonId::PresetNeon:       return L"Neon";
        case ButtonId::PickBgColorA:     return tr ? L"Renk 1" : L"Color 1";
        case ButtonId::PickBgColorB:     return tr ? L"Renk 2" : L"Color 2";
        case ButtonId::ColorShiftToggle: return tr ? (params_.colorShiftEnabled ? L"Renk Kayd\u0131rma: A\u00C7IK" : L"Renk Kayd\u0131rma: KAPALI")
                                                   : (params_.colorShiftEnabled ? L"Color Shift: ON" : L"Color Shift: OFF");
        case ButtonId::Fps30:            return L"30 FPS";
        case ButtonId::Fps60:            return L"60 FPS";
        case ButtonId::FpsVSync:         return L"VSync";
        case ButtonId::PauseResume:      return tr ? (paused ? L"Devam Et" : L"Duraklat") : (paused ? L"Resume" : L"Pause");
        case ButtonId::Reload:           return tr ? L"Yenile" : L"Reload";
        case ButtonId::ExitApp:          return tr ? L"\u00C7\u0131k\u0131\u015F" : L"Exit";
        default:                         return L"";
    }
}

const wchar_t* ControlPanel::SliderLabel(int idx) const {
    if (idx < 0 || idx >= kNumSliders) return L"";
    return (lang_ == Language::TR) ? kSliderSpecs[idx].labelTR : kSliderSpecs[idx].labelEN;
}

void ControlPanel::RebuildFilteredShaders() {
    filteredShaders_.clear();
    for (const auto& s : allShaders_) {
        const bool isPhoto = IsPhotoShader(s);
        if (activeTab_ == FilterTab::All ||
            (activeTab_ == FilterTab::Photo && isPhoto) ||
            (activeTab_ == FilterTab::Shaders && !isPhoto)) {
            filteredShaders_.push_back(s);
        }
    }

    const float contentH = static_cast<float>(filteredShaders_.size()) * (kShaderRowH + kShaderRowGap);
    const float viewH = listViewport_.bottom - listViewport_.top;
    maxScroll_ = std::max(0.0f, contentH - viewH);
    scrollOffset_ = std::clamp(scrollOffset_, 0.0f, maxScroll_);
}

void ControlPanel::RefreshState() {
    if (callbacks_.getShaderList) {
        allShaders_ = callbacks_.getShaderList();
    }
    if (callbacks_.getActiveShader) {
        activeShaderPath_ = callbacks_.getActiveShader();
    }
    RebuildFilteredShaders();

    if (callbacks_.getParams) {
        params_ = callbacks_.getParams();
    }
    if (callbacks_.isTurkishLanguage) {
        lang_ = callbacks_.isTurkishLanguage() ? Language::TR : Language::EN;
    }

    ReloadPhotoThumbnail();
    ReloadGalleryThumbnails();

    if (hwnd_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

float ControlPanel::GetParamByIndex(int idx) const {
    switch (idx) {
        case 0: return params_.speed;
        case 1: return params_.intensity;
        case 2: return params_.scale;
        case 3: return params_.mouseReact;
        case 4: return params_.audioReact;
        case 5: return params_.blurGlow;
        case 6: return params_.colorShift;
        case 7: return params_.vignette;
        default: return 1.0f;
    }
}

void ControlPanel::SetParamByIndex(int idx, float value) {
    switch (idx) {
        case 0: params_.speed      = value; break;
        case 1: params_.intensity  = value; break;
        case 2: params_.scale      = value; break;
        case 3: params_.mouseReact = value; break;
        case 4: params_.audioReact = value; break;
        case 5: params_.blurGlow   = value; break;
        case 6: params_.colorShift = value; break;
        case 7: params_.vignette   = value; break;
        default: break;
    }
}

void ControlPanel::Paint() {
    if (!EnsureRenderTarget()) return;

    const bool tr = (lang_ == Language::TR);
    const bool paused = callbacks_.isManualPaused ? callbacks_.isManualPaused() : false;
    const bool autoStart = callbacks_.isAutoStartEnabled ? callbacks_.isAutoStartEnabled() : false;
    const FpsMode fps = callbacks_.getFpsMode ? callbacks_.getFpsMode() : FpsMode::Fps60;
    const auto activePhotoPath = callbacks_.getActivePhotoPath ? callbacks_.getActivePhotoPath() : std::filesystem::path{};

    rt_->BeginDraw();

    // 1. Airy Modern Slate-Indigo Gradient Canvas + Soft Luminous Ambient Glows
    const D2D1_RECT_F fullRc = D2D1::RectF(0, 0, static_cast<float>(kClientW), static_cast<float>(kClientH));
    if (bgGradBrush_) {
        rt_->FillRectangle(fullRc, bgGradBrush_.Get());
    } else {
        rt_->Clear(Hex(0x1E2742));
    }

    {
        D2D1_GRADIENT_STOP g1[2] = { { 0.0f, Hex(0x38BDF8, 0.16f) }, { 1.0f, Hex(0x1E2742, 0.0f) } };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> c1;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(g1, 2, &c1))) {
            Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> r1;
            if (SUCCEEDED(rt_->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(D2D1::Point2F(200.0f, 30.0f), D2D1::Point2F(0, 0), 420.0f, 260.0f),
                    c1.Get(), &r1))) {
                rt_->FillRectangle(fullRc, r1.Get());
            }
        }
        D2D1_GRADIENT_STOP g2[2] = { { 0.0f, Hex(0xA78BFA, 0.14f) }, { 1.0f, Hex(0x2B254D, 0.0f) } };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> c2;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(g2, 2, &c2))) {
            Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> r2;
            if (SUCCEEDED(rt_->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(D2D1::Point2F(960.0f, 580.0f), D2D1::Point2F(0, 0), 440.0f, 300.0f),
                    c2.Get(), &r2))) {
                rt_->FillRectangle(fullRc, r2.Get());
            }
        }
    }

    auto fillRR = [&](D2D1_RECT_F rc, float r, D2D1_COLOR_F fill, D2D1_COLOR_F border, float borderW = 1.0f) {
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, r, r);
        solidBrush_->SetColor(fill);
        rt_->FillRoundedRectangle(rr, solidBrush_.Get());
        if (border.a > 0.001f && borderW > 0.0f) {
            solidBrush_->SetColor(border);
            rt_->DrawRoundedRectangle(rr, solidBrush_.Get(), borderW);
        }
    };

    // 2. Top Header
    {
        D2D1_RECT_F logoRc = D2D1::RectF(22.0f, 18.0f, 58.0f, 54.0f);
        fillRR(logoRc, 11.0f, Hex(0x233054), Hex(0x38BDF8, 0.65f), 1.3f);
        accentGradBrush_->SetStartPoint(D2D1::Point2F(logoRc.left + 6.0f, logoRc.top + 18.0f));
        accentGradBrush_->SetEndPoint(D2D1::Point2F(logoRc.right - 6.0f, logoRc.top + 18.0f));
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(40.0f, 36.0f), 9.0f, 9.0f), accentGradBrush_.Get());
        solidBrush_->SetColor(Hex(0xFFFFFF, 0.90f));
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(43.0f, 33.0f), 3.0f, 3.0f), solidBrush_.Get());
    }

    solidBrush_->SetColor(Hex(0xFFFFFF));
    rt_->DrawTextW(L"LIVEDESK PLUS", 13, fmtHeader_.Get(), D2D1::RectF(70.0f, 14.0f, 240.0f, 40.0f), solidBrush_.Get());
    D2D1_RECT_F verRc = D2D1::RectF(236.0f, 18.0f, 282.0f, 37.0f);
    fillRR(verRc, 9.0f, Hex(0x38BDF8, 0.18f), Hex(0x38BDF8, 0.55f), 1.0f);
    solidBrush_->SetColor(Hex(0x7DD3FC));
    rt_->DrawTextW(L"v1.1", 4, fmtBadge_.Get(), verRc, solidBrush_.Get());
    const wchar_t* subTxt = tr ? L"DirectX 11 Ger\u00E7ek Zamanl\u0131 Shader & Foto\u011Fraf Motoru"
                               : L"DirectX 11 Real-Time Shader & Photo Wallpaper Engine";
    solidBrush_->SetColor(Hex(0xB8C7E0));
    rt_->DrawTextW(subTxt, static_cast<UINT32>(wcslen(subTxt)), fmtSubtitle_.Get(), D2D1::RectF(70.0f, 40.0f, 580.0f, 58.0f), solidBrush_.Get());

    // Live Status Pill
    const wchar_t* fpsTxt = (fps == FpsMode::Fps30) ? L"30 FPS" : (fps == FpsMode::Fps60 ? L"60 FPS" : L"VSYNC");
    wchar_t statusBuf[64] = {};
    if (paused) {
        wcscpy(statusBuf, tr ? L"DURAKLATILDI" : L"PAUSED");
    } else {
        swprintf(statusBuf, ARRAYSIZE(statusBuf), tr ? L"CANLI  \u00B7  %ls" : L"LIVE  \u00B7  %ls", fpsTxt);
    }

    D2D1_RECT_F statusRc = D2D1::RectF(928.0f, 22.0f, 1108.0f, 52.0f);
    fillRR(statusRc, 15.0f, Hex(0x24304F, 0.92f), Hex(paused ? 0xFBBF24 : 0x34D399, 0.50f), 1.0f);
    solidBrush_->SetColor(Hex(paused ? 0xFBBF24 : 0x34D399));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(statusRc.left + 18.0f, (statusRc.top + statusRc.bottom) * 0.5f), 4.2f, 4.2f), solidBrush_.Get());
    solidBrush_->SetColor(Hex(paused ? 0xFDE68A : 0xF1F5F9));
    rt_->DrawTextW(statusBuf, static_cast<UINT32>(wcslen(statusBuf)), fmtBadge_.Get(),
                   D2D1::RectF(statusRc.left + 26.0f, statusRc.top, statusRc.right - 8.0f, statusRc.bottom), solidBrush_.Get());

    // 3. Elevated Frosted Glass Cards (lighter slate-indigo)
    fillRR(cardLeft_,   16.0f, Hex(0x232D47, 0.88f), Hex(0x41527A, 0.72f), 1.0f);
    fillRR(cardPhoto_,  16.0f, Hex(0x232D47, 0.88f), Hex(0x41527A, 0.72f), 1.0f);
    fillRR(cardParams_, 16.0f, Hex(0x232D47, 0.88f), Hex(0x41527A, 0.72f), 1.0f);

    // --- LEFT CARD: SHADERS ---
    const wchar_t* libHdr = tr ? L"EFEKT K\u00DCT\u00DCPHANES\u0130" : L"EFFECTS LIBRARY";
    solidBrush_->SetColor(Hex(0xCBD5E1));
    rt_->DrawTextW(libHdr, static_cast<UINT32>(wcslen(libHdr)), fmtSection_.Get(),
                   D2D1::RectF(cardLeft_.left + 16.0f, cardLeft_.top + 13.0f, cardLeft_.right - 54.0f, cardLeft_.top + 35.0f), solidBrush_.Get());

    wchar_t cntBuf[16] = {};
    swprintf(cntBuf, ARRAYSIZE(cntBuf), L"%zu", filteredShaders_.size());
    D2D1_RECT_F cntRc = D2D1::RectF(cardLeft_.right - 46.0f, cardLeft_.top + 14.0f, cardLeft_.right - 14.0f, cardLeft_.top + 34.0f);
    fillRR(cntRc, 10.0f, Hex(0x2E3B5E), Hex(0x4A5E8E), 1.0f);
    solidBrush_->SetColor(Hex(0x7DD3FC));
    rt_->DrawTextW(cntBuf, static_cast<UINT32>(wcslen(cntBuf)), fmtBadge_.Get(), cntRc, solidBrush_.Get());

    // Clipped Shader List
    rt_->PushAxisAlignedClip(listViewport_, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (size_t i = 0; i < filteredShaders_.size(); ++i) {
        const int idx = static_cast<int>(i);
        const float top = listViewport_.top + static_cast<float>(idx) * (kShaderRowH + kShaderRowGap) - scrollOffset_;
        const float bot = top + kShaderRowH;
        if (bot < listViewport_.top || top > listViewport_.bottom) continue;

        const bool isActive = PathsEqual(filteredShaders_[i], activeShaderPath_);
        const bool isHover = (idx == hoveredShaderIdx_);

        D2D1_RECT_F rowRc = D2D1::RectF(listViewport_.left, top, listViewport_.right - (maxScroll_ > 0.5f ? 10.0f : 0.0f), bot);
        fillRR(rowRc, 11.0f,
               isActive ? Hex(0x2D4270) : (isHover ? Hex(0x2F3C60) : Hex(0x283352)),
               isActive ? Hex(0x38BDF8, 0.90f) : (isHover ? Hex(0x526799) : Hex(0x37466B)),
               isActive ? 1.4f : 1.0f);

        if (isActive) {
            D2D1_RECT_F barRc = D2D1::RectF(rowRc.left + 5.0f, rowRc.top + 9.0f, rowRc.left + 8.5f, rowRc.bottom - 9.0f);
            fillRR(barRc, 2.0f, Hex(0x38BDF8), Hex(0x38BDF8, 0.0f), 0.0f);
        }

        const std::wstring dispName = FormatShaderName(filteredShaders_[i]);
        solidBrush_->SetColor(isActive ? Hex(0xFFFFFF) : Hex(0xE8EEF8));
        rt_->DrawTextW(dispName.c_str(), static_cast<UINT32>(dispName.size()), fmtRegular_.Get(),
                       D2D1::RectF(rowRc.left + 16.0f, rowRc.top, rowRc.right - 72.0f, rowRc.bottom), solidBrush_.Get());

        const wchar_t* tagTxt = nullptr;
        uint32_t tagHex = 0xCBD5E1;
        GetShaderTag(filteredShaders_[i], tagTxt, tagHex);
        D2D1_RECT_F tagRc = D2D1::RectF(rowRc.right - 64.0f, rowRc.top + 11.0f, rowRc.right - 10.0f, rowRc.bottom - 11.0f);
        fillRR(tagRc, 9.0f, Hex(tagHex, 0.18f), Hex(tagHex, 0.42f), 1.0f);
        solidBrush_->SetColor(Hex(tagHex));
        rt_->DrawTextW(tagTxt, static_cast<UINT32>(wcslen(tagTxt)), fmtBadge_.Get(), tagRc, solidBrush_.Get());
    }

    if (maxScroll_ > 0.5f) {
        const float viewH = listViewport_.bottom - listViewport_.top;
        const float totalH = viewH + maxScroll_;
        const float thumbH = std::max(32.0f, (viewH * viewH) / totalH);
        const float thumbTop = listViewport_.top + (scrollOffset_ / maxScroll_) * (viewH - thumbH);
        fillRR(D2D1::RectF(listViewport_.right - 5.0f, thumbTop, listViewport_.right - 1.0f, thumbTop + thumbH),
               2.0f, Hex(0x64748B, 0.9f), Hex(0x000000, 0.0f), 0.0f);
    }
    rt_->PopAxisAlignedClip();

    // --- RIGHT TOP CARD: LIVE PHOTO PREVIEW + 5 BUILT-IN WALLPAPERS STRIP ---
    {
        Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> clipGeom;
        if (SUCCEEDED(d2dFactory_->CreateRoundedRectangleGeometry(D2D1::RoundedRect(photoPreviewRect_, 12.0f, 12.0f), &clipGeom))) {
            Microsoft::WRL::ComPtr<ID2D1Layer> layer;
            if (SUCCEEDED(rt_->CreateLayer(&layer))) {
                rt_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), clipGeom.Get()), layer.Get());

                if (photoThumbBitmap_) {
                    DrawBitmapCover(rt_.Get(), photoThumbBitmap_.Get(), photoPreviewRect_, 0.96f);
                } else if (accentGradBrush_) {
                    accentGradBrush_->SetStartPoint(D2D1::Point2F(photoPreviewRect_.left, photoPreviewRect_.top));
                    accentGradBrush_->SetEndPoint(D2D1::Point2F(photoPreviewRect_.right, photoPreviewRect_.bottom));
                    rt_->FillRectangle(photoPreviewRect_, accentGradBrush_.Get());
                }

                // Soft bottom scrim
                D2D1_GRADIENT_STOP scrimStops[2] = { { 0.0f, Hex(0x0F172A, 0.15f) }, { 1.0f, Hex(0x0F172A, 0.85f) } };
                Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> scCol;
                if (SUCCEEDED(rt_->CreateGradientStopCollection(scrimStops, 2, &scCol))) {
                    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> scBrush;
                    if (SUCCEEDED(rt_->CreateLinearGradientBrush(
                            D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, photoPreviewRect_.top), D2D1::Point2F(0, photoPreviewRect_.bottom)),
                            scCol.Get(), &scBrush))) {
                        rt_->FillRectangle(photoPreviewRect_, scBrush.Get());
                    }
                }
                rt_->PopLayer();
            }
        }
        solidBrush_->SetColor(Hex(0xFFFFFF, 0.16f));
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(photoPreviewRect_, 12.0f, 12.0f), solidBrush_.Get(), 1.0f);

        // Active Photo badge & details
        const wchar_t* badgeTxt = tr ? L"AKT\u0130F FOTO\u011ERAF" : L"ACTIVE PHOTO";
        D2D1_RECT_F badgeRc = D2D1::RectF(photoPreviewRect_.left + 12.0f, photoPreviewRect_.top + 10.0f, photoPreviewRect_.left + 132.0f, photoPreviewRect_.top + 32.0f);
        fillRR(badgeRc, 11.0f, Hex(0x0F172A, 0.65f), Hex(0xFFFFFF, 0.22f), 1.0f);
        solidBrush_->SetColor(Hex(0xF1F5F9));
        rt_->DrawTextW(badgeTxt, static_cast<UINT32>(wcslen(badgeTxt)), fmtBadge_.Get(), badgeRc, solidBrush_.Get());

        std::wstring photoName = callbacks_.getActivePhotoName ? callbacks_.getActivePhotoName() : L"(Default)";
        solidBrush_->SetColor(Hex(0xFFFFFF));
        rt_->DrawTextW(photoName.c_str(), static_cast<UINT32>(photoName.size()), fmtRegular_.Get(),
                       D2D1::RectF(photoPreviewRect_.left + 14.0f, photoPreviewRect_.bottom - 48.0f, photoPreviewRect_.right - 280.0f, photoPreviewRect_.bottom - 26.0f),
                       solidBrush_.Get());

        if (callbacks_.getActivePhotoSize) {
            const auto sz = callbacks_.getActivePhotoSize();
            wchar_t dimBuf[48] = {};
            swprintf(dimBuf, ARRAYSIZE(dimBuf), L"%u \u00D7 %u px  \u00B7  GPU Mipmap", sz.first, sz.second);
            solidBrush_->SetColor(Hex(0xCBD5E1));
            rt_->DrawTextW(dimBuf, static_cast<UINT32>(wcslen(dimBuf)), fmtSubtitle_.Get(),
                           D2D1::RectF(photoPreviewRect_.left + 14.0f, photoPreviewRect_.bottom - 28.0f, photoPreviewRect_.right - 280.0f, photoPreviewRect_.bottom - 10.0f),
                           solidBrush_.Get());
        }

        // Built-in 5 Wallpaper Thumbnail Strip
        for (size_t i = 0; i < galleryThumbs_.size(); ++i) {
            const auto& gt = galleryThumbs_[i];
            const bool isSelected = PathsEqual(gt.path, activePhotoPath);
            const bool isHover = (static_cast<int>(i) == hoveredGalleryIdx_);

            Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> tClip;
            if (SUCCEEDED(d2dFactory_->CreateRoundedRectangleGeometry(D2D1::RoundedRect(gt.rect, 9.0f, 9.0f), &tClip))) {
                Microsoft::WRL::ComPtr<ID2D1Layer> tLayer;
                if (SUCCEEDED(rt_->CreateLayer(&tLayer))) {
                    rt_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), tClip.Get()), tLayer.Get());
                    if (gt.bitmap) {
                        DrawBitmapCover(rt_.Get(), gt.bitmap.Get(), gt.rect, isSelected || isHover ? 1.0f : 0.82f);
                    } else {
                        solidBrush_->SetColor(Hex(0x2F3B5C));
                        rt_->FillRectangle(gt.rect, solidBrush_.Get());
                    }
                    rt_->PopLayer();
                }
            }

            solidBrush_->SetColor(isSelected ? Hex(0x38BDF8) : (isHover ? Hex(0x93C5FD) : Hex(0xFFFFFF, 0.18f)));
            rt_->DrawRoundedRectangle(D2D1::RoundedRect(gt.rect, 9.0f, 9.0f), solidBrush_.Get(), isSelected ? 2.2f : 1.0f);
        }
    }

    // --- RIGHT BOTTOM CARD: LIVE PARAMETERS ---
    const wchar_t* paramHdr = tr ? L"CANLI PARAMETRELER" : L"LIVE PARAMETERS";
    solidBrush_->SetColor(Hex(0xCBD5E1));
    rt_->DrawTextW(paramHdr, static_cast<UINT32>(wcslen(paramHdr)), fmtSection_.Get(),
                   D2D1::RectF(cardParams_.left + 20.0f, cardParams_.top + 16.0f, cardParams_.left + 240.0f, cardParams_.top + 38.0f), solidBrush_.Get());

    for (int i = 0; i < kNumSliders; ++i) {
        const auto& spec = kSliderSpecs[i];
        const float val = GetParamByIndex(i);
        const float norm = std::clamp((val - spec.minVal) / (spec.maxVal - spec.minVal), 0.0f, 1.0f);
        const D2D1_RECT_F& trRect = sliderTracks_[i];
        const bool active = (i == draggingSlider_ || i == hoveredSlider_);

        const wchar_t* lbl = SliderLabel(i);
        solidBrush_->SetColor(active ? Hex(0xFFFFFF) : Hex(0xE2E8F0));
        rt_->DrawTextW(lbl, static_cast<UINT32>(wcslen(lbl)), fmtRegular_.Get(),
                       D2D1::RectF(trRect.left, trRect.top - 23.0f, trRect.right - 56.0f, trRect.top - 3.0f), solidBrush_.Get());

        wchar_t valBuf[16] = {};
        swprintf(valBuf, ARRAYSIZE(valBuf), L"%.2f", val);
        solidBrush_->SetColor(active ? Hex(0x38BDF8) : Hex(0x7DD3FC));
        rt_->DrawTextW(valBuf, static_cast<UINT32>(wcslen(valBuf)), fmtValue_.Get(),
                       D2D1::RectF(trRect.right - 54.0f, trRect.top - 23.0f, trRect.right, trRect.top - 3.0f), solidBrush_.Get());

        fillRR(trRect, 3.0f, Hex(0x1B243B), Hex(0x384870), 1.0f);

        const float fillW = norm * (trRect.right - trRect.left);
        if (fillW > 1.0f && accentGradBrush_) {
            accentGradBrush_->SetStartPoint(D2D1::Point2F(trRect.left, trRect.top));
            accentGradBrush_->SetEndPoint(D2D1::Point2F(trRect.right, trRect.top));
            rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trRect.left, trRect.top, trRect.left + fillW, trRect.bottom), 3.0f, 3.0f),
                                      accentGradBrush_.Get());
        }

        const float kx = trRect.left + fillW;
        const float ky = (trRect.top + trRect.bottom) * 0.5f;
        const float r = active ? 8.2f : 6.8f;

        if (active) {
            solidBrush_->SetColor(Hex(0x38BDF8, 0.28f));
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, ky), r + 5.5f, r + 5.5f), solidBrush_.Get());
        }
        solidBrush_->SetColor(Hex(0xFFFFFF));
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, ky), r, r), solidBrush_.Get());
        solidBrush_->SetColor(active ? Hex(0x38BDF8) : Hex(0x6366F1));
        rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(kx, ky), r, r), solidBrush_.Get(), 1.8f);
    }

    // Background Gradient Swatches row (for non-photo shaders) + Color Shift toggle
    const wchar_t* bgLbl = tr ? L"ARKA PLAN" : L"BG GRADIENT";
    solidBrush_->SetColor(Hex(0xCBD5E1));
    rt_->DrawTextW(bgLbl, static_cast<UINT32>(wcslen(bgLbl)), fmtSection_.Get(),
                   D2D1::RectF(cardParams_.left + 20.0f, cardParams_.bottom - 104.0f, cardParams_.left + 128.0f, cardParams_.bottom - 74.0f),
                   solidBrush_.Get());

    for (int i = 0; i < kNumBgSwatches; ++i) {
        const auto& preset = kBgPresets[i];
        const D2D1_RECT_F& sr = bgSwatchRects_[i];
        const bool isSelected = (params_.bgColorA == preset.colA && params_.bgColorB == preset.colB);
        const bool isHover = (i == hoveredSwatchIdx_);

        D2D1_GRADIENT_STOP swStops[2] = {
            { 0.0f, ColorRefToD2D(preset.colA) },
            { 1.0f, ColorRefToD2D(preset.colB) }
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> swCol;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(swStops, 2, &swCol))) {
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> swBrush;
            if (SUCCEEDED(rt_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(sr.left, sr.top), D2D1::Point2F(sr.right, sr.bottom)),
                    swCol.Get(), &swBrush))) {
                rt_->FillRoundedRectangle(D2D1::RoundedRect(sr, 7.0f, 7.0f), swBrush.Get());
            }
        }
        solidBrush_->SetColor(isSelected ? Hex(0x38BDF8) : (isHover ? Hex(0xFFFFFF, 0.75f) : Hex(0xFFFFFF, 0.25f)));
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(sr, 7.0f, 7.0f), solidBrush_.Get(), isSelected ? 2.2f : 1.0f);
    }

    // Bottom divider inside cardParams_
    solidBrush_->SetColor(Hex(0x3B4B72, 0.70f));
    rt_->DrawLine(D2D1::Point2F(cardParams_.left + 20.0f, cardParams_.bottom - 60.0f),
                  D2D1::Point2F(cardParams_.right - 20.0f, cardParams_.bottom - 60.0f), solidBrush_.Get(), 1.0f);

    // 4. All Buttons
    for (const auto& btn : buttons_) {
        const bool isHover = (btn.id == hoveredButton_);
        const bool isPress = (btn.id == pressedButton_);

        bool isSelectedToggle = false;
        if ((btn.id == ButtonId::Fps30 && fps == FpsMode::Fps30) ||
            (btn.id == ButtonId::Fps60 && fps == FpsMode::Fps60) ||
            (btn.id == ButtonId::FpsVSync && fps == FpsMode::VSync) ||
            (btn.id == ButtonId::TabAll && activeTab_ == FilterTab::All) ||
            (btn.id == ButtonId::TabPhoto && activeTab_ == FilterTab::Photo) ||
            (btn.id == ButtonId::TabShaders && activeTab_ == FilterTab::Shaders)) {
            isSelectedToggle = true;
        }

        const float radius = (btn.smallFont ? 9.0f : 10.0f);
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(btn.rect, radius, radius);

        if (btn.danger) {
            fillRR(btn.rect, radius,
                   isPress ? Hex(0x9F1239) : (isHover ? Hex(0xE11D48) : Hex(0xBE123C, 0.90f)),
                   Hex(0xFB7185, 0.50f), 1.0f);
        } else if (btn.id == ButtonId::AutoStartToggle) {
            fillRR(btn.rect, radius,
                   autoStart ? Hex(0x164E63, 0.85f) : (isHover ? Hex(0x313E63) : Hex(0x283354)),
                   autoStart ? Hex(0x34D399, 0.75f) : Hex(0x475A88), 1.0f);
        } else if (btn.id == ButtonId::ColorShiftToggle) {
            fillRR(btn.rect, radius,
                   params_.colorShiftEnabled ? Hex(0x3B236E, 0.90f) : (isHover ? Hex(0x313E63) : Hex(0x283354)),
                   params_.colorShiftEnabled ? Hex(0xC084FC, 0.85f) : Hex(0x475A88), 1.0f);
        } else if (btn.id == ButtonId::ClockToggle) {
            const bool clkOn = callbacks_.isClockEnabled ? callbacks_.isClockEnabled() : false;
            fillRR(btn.rect, radius,
                   clkOn ? Hex(0x164E63, 0.85f) : (isHover ? Hex(0x313E63) : Hex(0x283354)),
                   clkOn ? Hex(0x38BDF8, 0.80f) : Hex(0x475A88), 1.0f);
        } else if (btn.id == ButtonId::PickBgColorA || btn.id == ButtonId::PickBgColorB) {
            const COLORREF c = (btn.id == ButtonId::PickBgColorA) ? params_.bgColorA : params_.bgColorB;
            fillRR(btn.rect, radius, ColorRefToD2D(c, 0.95f), isHover ? Hex(0xFFFFFF, 0.75f) : Hex(0xFFFFFF, 0.30f), 1.2f);
        } else if ((btn.primary || isSelectedToggle) && primaryBtnGradBrush_) {
            primaryBtnGradBrush_->SetStartPoint(D2D1::Point2F(btn.rect.left, btn.rect.top));
            primaryBtnGradBrush_->SetEndPoint(D2D1::Point2F(btn.rect.right, btn.rect.bottom));
            rt_->FillRoundedRectangle(rr, primaryBtnGradBrush_.Get());
            if (isHover) {
                solidBrush_->SetColor(Hex(0xFFFFFF, 0.14f));
                rt_->FillRoundedRectangle(rr, solidBrush_.Get());
            }
            solidBrush_->SetColor(Hex(0x93C5FD, 0.65f));
            rt_->DrawRoundedRectangle(rr, solidBrush_.Get(), 1.0f);
        } else if (btn.glass) {
            fillRR(btn.rect, radius,
                   isPress ? Hex(0x0F172A, 0.85f) : (isHover ? Hex(0x1E293B, 0.82f) : Hex(0x0F172A, 0.62f)),
                   Hex(0xFFFFFF, isHover ? 0.35f : 0.22f), 1.0f);
        } else {
            fillRR(btn.rect, radius,
                   isPress ? Hex(0x1E2740) : (isHover ? Hex(0x334168) : Hex(0x2A3658)),
                   isHover ? Hex(0x556B9E) : Hex(0x40517C), 1.0f);
        }

        const wchar_t* text = ButtonLabel(btn.id, paused, autoStart);
        // Auto-contrast text color on bright custom Color 1 / Color 2 buttons
        if (btn.id == ButtonId::PickBgColorA || btn.id == ButtonId::PickBgColorB) {
            const COLORREF c = (btn.id == ButtonId::PickBgColorA) ? params_.bgColorA : params_.bgColorB;
            const float luma = 0.299f * GetRValue(c) + 0.587f * GetGValue(c) + 0.114f * GetBValue(c);
            solidBrush_->SetColor(luma > 155.0f ? Hex(0x0F172A) : Hex(0xFFFFFF));
        } else {
            solidBrush_->SetColor(Hex(0xFFFFFF));
        }
        IDWriteTextFormat* tf = btn.smallFont ? fmtSmall_.Get() : fmtRegularBold_.Get();
        rt_->DrawTextW(text, static_cast<UINT32>(wcslen(text)), tf, btn.rect, solidBrush_.Get());
    }

    // 5. Sleek Studio Footer Bar (Branding, Author, Clickable Website)
    solidBrush_->SetColor(Hex(0x94A3B8));
    rt_->DrawTextW(L"LIVEDESK PLUS  \u00B7  v1.1", 20, fmtSubtitle_.Get(),
                   D2D1::RectF(24.0f, 752.0f, 260.0f, 778.0f), solidBrush_.Get());

    solidBrush_->SetColor(Hex(0xCBD5E1));
    rt_->DrawTextW(L"Hakan GERMAN  \u00B7", 15, fmtValue_.Get(),
                   D2D1::RectF(858.0f, 752.0f, 1032.0f, 778.0f), solidBrush_.Get());

    solidBrush_->SetColor(hoveredWebsite_ ? Hex(0x7DD3FC) : Hex(0x38BDF8));
    rt_->DrawTextW(L"www.markadestek.com", 19, fmtValue_.Get(),
                   websiteLinkRect_, solidBrush_.Get());
    if (hoveredWebsite_) {
        rt_->DrawLine(D2D1::Point2F(websiteLinkRect_.left + 12.0f, websiteLinkRect_.bottom - 3.0f),
                      D2D1::Point2F(websiteLinkRect_.right, websiteLinkRect_.bottom - 3.0f),
                      solidBrush_.Get(), 1.0f);
    }

    const HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        DiscardRenderTarget();
    }
}

void ControlPanel::UpdateSliderFromMouseX(int sliderIdx, float mouseX) {
    if (sliderIdx < 0 || sliderIdx >= kNumSliders) return;
    const D2D1_RECT_F& tr = sliderTracks_[sliderIdx];
    const float t = std::clamp((mouseX - tr.left) / std::max(1.0f, tr.right - tr.left), 0.0f, 1.0f);
    const auto& spec = kSliderSpecs[sliderIdx];
    SetParamByIndex(sliderIdx, spec.minVal + t * (spec.maxVal - spec.minVal));

    if (callbacks_.onParamsChanged) {
        callbacks_.onParamsChanged(params_);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ControlPanel::HandleMouseMove(float x, float y) {
    if (!trackingMouse_) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd_;
        TrackMouseEvent(&tme);
        trackingMouse_ = true;
    }

    if (draggingSlider_ >= 0) {
        UpdateSliderFromMouseX(draggingSlider_, x);
        return;
    }

    ButtonId newHoverBtn = ButtonId::None;
    for (const auto& btn : buttons_) {
        if (PtInRectF(btn.rect, x, y)) {
            newHoverBtn = btn.id;
            break;
        }
    }

    int newHoverSlider = -1;
    for (int i = 0; i < kNumSliders; ++i) {
        if (PtInRectF(sliderHitRects_[i], x, y)) {
            newHoverSlider = i;
            break;
        }
    }

    int newHoverShader = -1;
    if (PtInRectF(listViewport_, x, y)) {
        const float relY = y - listViewport_.top + scrollOffset_;
        const int idx = static_cast<int>(relY / (kShaderRowH + kShaderRowGap));
        if (idx >= 0 && idx < static_cast<int>(filteredShaders_.size())) {
            newHoverShader = idx;
        }
    }

    int newHoverGallery = -1;
    for (size_t i = 0; i < galleryThumbs_.size(); ++i) {
        if (PtInRectF(galleryThumbs_[i].rect, x, y)) {
            newHoverGallery = static_cast<int>(i);
            break;
        }
    }

    int newHoverSwatch = -1;
    for (int i = 0; i < kNumBgSwatches; ++i) {
        if (PtInRectF(bgSwatchRects_[i], x, y)) {
            newHoverSwatch = i;
            break;
        }
    }

    const bool newHoverWeb = PtInRectF(websiteLinkRect_, x, y);

    const bool interactive = (newHoverBtn != ButtonId::None || newHoverSlider >= 0 ||
                              newHoverShader >= 0 || newHoverGallery >= 0 ||
                              newHoverSwatch >= 0 || newHoverWeb);
    SetCursor(LoadCursorW(nullptr, interactive ? IDC_HAND : IDC_ARROW));

    if (newHoverBtn != hoveredButton_ || newHoverSlider != hoveredSlider_ ||
        newHoverShader != hoveredShaderIdx_ || newHoverGallery != hoveredGalleryIdx_ ||
        newHoverSwatch != hoveredSwatchIdx_ || newHoverWeb != hoveredWebsite_) {
        hoveredButton_ = newHoverBtn;
        hoveredSlider_ = newHoverSlider;
        hoveredShaderIdx_ = newHoverShader;
        hoveredGalleryIdx_ = newHoverGallery;
        hoveredSwatchIdx_ = newHoverSwatch;
        hoveredWebsite_ = newHoverWeb;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void ControlPanel::HandleMouseDown(float x, float y) {
    for (int i = 0; i < kNumSliders; ++i) {
        if (PtInRectF(sliderHitRects_[i], x, y)) {
            draggingSlider_ = i;
            SetCapture(hwnd_);
            UpdateSliderFromMouseX(i, x);
            return;
        }
    }

    for (int i = 0; i < kNumBgSwatches; ++i) {
        if (PtInRectF(bgSwatchRects_[i], x, y)) {
            params_.bgColorA = kBgPresets[i].colA;
            params_.bgColorB = kBgPresets[i].colB;
            if (callbacks_.onParamsChanged) callbacks_.onParamsChanged(params_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }

    for (size_t i = 0; i < galleryThumbs_.size(); ++i) {
        if (PtInRectF(galleryThumbs_[i].rect, x, y)) {
            if (callbacks_.onSelectPresetWallpaper) {
                callbacks_.onSelectPresetWallpaper(galleryThumbs_[i].path);
                RefreshState();
            }
            return;
        }
    }

    if (PtInRectF(listViewport_, x, y)) {
        const float relY = y - listViewport_.top + scrollOffset_;
        const int idx = static_cast<int>(relY / (kShaderRowH + kShaderRowGap));
        if (idx >= 0 && idx < static_cast<int>(filteredShaders_.size())) {
            activeShaderPath_ = filteredShaders_[idx];
            if (callbacks_.onSelectShader) {
                callbacks_.onSelectShader(filteredShaders_[idx]);
            }
            if (callbacks_.getParams) {
                params_ = callbacks_.getParams();
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }

    if (PtInRectF(websiteLinkRect_, x, y)) {
        ShellExecuteW(nullptr, L"open", L"https://www.markadestek.com", nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }

    for (const auto& btn : buttons_) {
        if (PtInRectF(btn.rect, x, y)) {
            pressedButton_ = btn.id;
            SetCapture(hwnd_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
    }
}

void ControlPanel::HandleMouseUp() {
    if (draggingSlider_ >= 0) {
        draggingSlider_ = -1;
        ReleaseCapture();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (pressedButton_ != ButtonId::None) {
        const ButtonId fired = pressedButton_;
        pressedButton_ = ButtonId::None;
        ReleaseCapture();
        if (fired == hoveredButton_) {
            TriggerButton(fired);
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void ControlPanel::HandleMouseWheel(int delta) {
    if (maxScroll_ <= 0.5f) return;
    scrollOffset_ = std::clamp(scrollOffset_ - static_cast<float>(delta / WHEEL_DELTA) * 44.0f, 0.0f, maxScroll_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ControlPanel::TriggerButton(ButtonId id) {
    switch (id) {
        case ButtonId::LangToggle:
            lang_ = (lang_ == Language::TR) ? Language::EN : Language::TR;
            if (callbacks_.onLanguageChanged) callbacks_.onLanguageChanged(lang_ == Language::TR);
            break;
        case ButtonId::AutoStartToggle:
            if (callbacks_.onToggleAutoStart) callbacks_.onToggleAutoStart();
            break;
        case ButtonId::SlideshowCycle:
            if (callbacks_.onCycleSlideshow) callbacks_.onCycleSlideshow();
            break;
        case ButtonId::ClockToggle:
            if (callbacks_.onToggleClock) callbacks_.onToggleClock();
            break;
        case ButtonId::ClockPosCycle:
            if (callbacks_.onCycleClockPosition) callbacks_.onCycleClockPosition();
            break;
        case ButtonId::TabAll:
            activeTab_ = FilterTab::All;
            scrollOffset_ = 0.0f;
            RebuildFilteredShaders();
            break;
        case ButtonId::TabPhoto:
            activeTab_ = FilterTab::Photo;
            scrollOffset_ = 0.0f;
            RebuildFilteredShaders();
            break;
        case ButtonId::TabShaders:
            activeTab_ = FilterTab::Shaders;
            scrollOffset_ = 0.0f;
            RebuildFilteredShaders();
            break;
        case ButtonId::NewShader:
            if (callbacks_.onCreateCustomShader) {
                callbacks_.onCreateCustomShader();
                activeTab_ = FilterTab::All;
                RefreshState();
            }
            break;
        case ButtonId::EditShader:
            if (callbacks_.onEditActiveShader) callbacks_.onEditActiveShader();
            break;
        case ButtonId::SelectPhoto:
            if (callbacks_.onSelectPhoto) {
                callbacks_.onSelectPhoto();
                RefreshState();
            }
            break;
        case ButtonId::DesktopWallpaper:
            if (callbacks_.onUseDesktopWallpaper) {
                callbacks_.onUseDesktopWallpaper();
                RefreshState();
            }
            break;
        case ButtonId::PresetDefault: {
            const COLORREF a = params_.bgColorA;
            const COLORREF b = params_.bgColorB;
            params_ = EffectParams{};
            params_.bgColorA = a;
            params_.bgColorB = b;
            params_.colorShiftEnabled = false;
            if (callbacks_.onParamsChanged) callbacks_.onParamsChanged(params_);
            break;
        }
        case ButtonId::PresetCalm:
            params_.speed = 0.55f;
            params_.intensity = 0.75f;
            params_.scale = 0.90f;
            params_.mouseReact = 0.70f;
            params_.audioReact = 0.45f;
            params_.blurGlow = 1.25f;
            params_.colorShift = 0.00f;
            params_.vignette = 0.65f;
            if (callbacks_.onParamsChanged) callbacks_.onParamsChanged(params_);
            break;
        case ButtonId::PresetNeon:
            params_.speed = 1.45f;
            params_.intensity = 1.65f;
            params_.scale = 1.15f;
            params_.mouseReact = 1.60f;
            params_.audioReact = 1.85f;
            params_.blurGlow = 1.50f;
            params_.vignette = 0.40f;
            if (callbacks_.onParamsChanged) callbacks_.onParamsChanged(params_);
            break;
        case ButtonId::ColorShiftToggle:
            params_.colorShiftEnabled = !params_.colorShiftEnabled;
            if (callbacks_.onParamsChanged) callbacks_.onParamsChanged(params_);
            break;
        case ButtonId::PickBgColorA:
            if (PickCustomColorDialog(hwnd_, params_.bgColorA)) {
                if (callbacks_.onParamsChanged) callbacks_.onParamsChanged(params_);
            }
            break;
        case ButtonId::PickBgColorB:
            if (PickCustomColorDialog(hwnd_, params_.bgColorB)) {
                if (callbacks_.onParamsChanged) callbacks_.onParamsChanged(params_);
            }
            break;
        case ButtonId::Fps30:
            if (callbacks_.onSelectFpsMode) callbacks_.onSelectFpsMode(FpsMode::Fps30);
            break;
        case ButtonId::Fps60:
            if (callbacks_.onSelectFpsMode) callbacks_.onSelectFpsMode(FpsMode::Fps60);
            break;
        case ButtonId::FpsVSync:
            if (callbacks_.onSelectFpsMode) callbacks_.onSelectFpsMode(FpsMode::VSync);
            break;
        case ButtonId::PauseResume:
            if (callbacks_.onTogglePause) callbacks_.onTogglePause();
            break;
        case ButtonId::Reload:
            if (callbacks_.onReloadShaders) callbacks_.onReloadShaders();
            RefreshState();
            break;
        case ButtonId::ExitApp:
            if (callbacks_.onExit) callbacks_.onExit();
            break;
        default:
            break;
    }
}

void ControlPanel::Show() {
    if (!hwnd_) return;
    RefreshState();
    ShowWindow(hwnd_, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd_);
}

void ControlPanel::Hide() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, SW_HIDE);
}

void ControlPanel::Toggle() {
    if (IsVisible()) {
        Hide();
    } else {
        Show();
    }
}

bool ControlPanel::IsVisible() const {
    return hwnd_ && IsWindowVisible(hwnd_) != FALSE;
}

void ControlPanel::Destroy() {
    DiscardRenderTarget();
    fmtValue_.Reset();
    fmtBadge_.Reset();
    fmtSmall_.Reset();
    fmtRegularBold_.Reset();
    fmtRegular_.Reset();
    fmtSection_.Reset();
    fmtSubtitle_.Reset();
    fmtHeader_.Reset();
    dwriteFactory_.Reset();
    d2dFactory_.Reset();

    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (appIcon_) {
        DestroyIcon(appIcon_);
        appIcon_ = nullptr;
    }
    if (classRegistered_ && hInstance_) {
        UnregisterClassW(kWindowClassName, hInstance_);
        classRegistered_ = false;
    }
}

LRESULT CALLBACK ControlPanel::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ControlPanel* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<ControlPanel*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<ControlPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->WndProc(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT ControlPanel::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CLOSE:
            Hide();
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            Paint();
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_MOUSEMOVE:
            HandleMouseMove(static_cast<float>(static_cast<short>(LOWORD(lParam))),
                            static_cast<float>(static_cast<short>(HIWORD(lParam))));
            return 0;

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            hoveredButton_ = ButtonId::None;
            hoveredSlider_ = -1;
            hoveredShaderIdx_ = -1;
            hoveredGalleryIdx_ = -1;
            hoveredSwatchIdx_ = -1;
            hoveredWebsite_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;

        case WM_LBUTTONDOWN:
            HandleMouseDown(static_cast<float>(static_cast<short>(LOWORD(lParam))),
                            static_cast<float>(static_cast<short>(HIWORD(lParam))));
            return 0;

        case WM_LBUTTONUP:
            HandleMouseUp();
            return 0;

        case WM_MOUSEWHEEL:
            HandleMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam));
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace lse
