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

inline D2D1_COLOR_F ColorRefToD2D(COLORREF c, float a = 1.0f) {
    return D2D1::ColorF(
        static_cast<float>(GetRValue(c)) / 255.0f,
        static_cast<float>(GetGValue(c)) / 255.0f,
        static_cast<float>(GetBValue(c)) / 255.0f,
        a
    );
}

inline bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

struct ThemePalette {
    uint32_t canvasTop;
    uint32_t canvasBot;
    uint32_t surface;
    float    surfaceAlpha;
    uint32_t control;
    uint32_t controlHov;
    uint32_t controlPrs;
    uint32_t border;
    uint32_t borderHov;
    uint32_t glassSpecular;
    float    glassSpecAlpha;
    // Distinct section accents (no more blue everywhere!)
    uint32_t accGallery;   // Indigo-Blue for shader gallery
    uint32_t accPhoto;     // Coral-Rose for photo strip
    uint32_t accSliders;   // Emerald-Teal for live parameter sliders
    uint32_t accColor;     // Violet-Orchid for background & color shift
    uint32_t accClock;     // Warm Amber for desktop clock
    uint32_t accFps;       // Mint-Emerald for FPS & live status
    uint32_t text;
    uint32_t textSub;
    uint32_t textMuted;
    uint32_t trackBg;
    uint32_t knobBorder;
};

// Liquid Glass Dark — Translucent Smoked Obsidian Glass with luminous top rims
constexpr ThemePalette kDarkTheme = {
    0x181C26, // canvasTop
    0x222634, // canvasBot
    0x262B3A, // surface
    0.78f,    // surfaceAlpha
    0x2F3547, // control
    0x3B4258, // controlHov
    0x232836, // controlPrs
    0x454E66, // border
    0x64708F, // borderHov
    0xFFFFFF, // glassSpecular
    0.16f,    // glassSpecAlpha
    0x6366F1, // accGallery (Indigo)
    0xF43F5E, // accPhoto   (Coral Rose)
    0x14B8A6, // accSliders (Teal)
    0xA855F7, // accColor   (Violet)
    0xF59E0B, // accClock   (Amber)
    0x10B981, // accFps     (Emerald)
    0xF8FAFC, // text
    0xB6C0D4, // textSub
    0x8591A8, // textMuted
    0x363D52, // trackBg
    0x181C26  // knobBorder
};

// Liquid Glass Light — Frosted Crystal Pearl Glass (Apple macOS / Fluent Light)
constexpr ThemePalette kLightTheme = {
    0xE9EEF6, // canvasTop
    0xF6F1F8, // canvasBot
    0xFFFFFF, // surface
    0.76f,    // surfaceAlpha
    0xEDF1F7, // control
    0xE1E7F0, // controlHov
    0xD4DCE8, // controlPrs
    0xCBD5E1, // border
    0x94A3B8, // borderHov
    0xFFFFFF, // glassSpecular
    0.88f,    // glassSpecAlpha
    0x4F46E5, // accGallery (Indigo)
    0xE11D48, // accPhoto   (Coral Rose)
    0x0D9488, // accSliders (Teal)
    0x9333EA, // accColor   (Violet)
    0xD97706, // accClock   (Amber)
    0x059669, // accFps     (Emerald)
    0x0F172A, // text
    0x475569, // textSub
    0x64748B, // textMuted
    0xCFD8E5, // trackBg
    0x94A3B8  // knobBorder
};

struct SliderSpec {
    const wchar_t* labelTR;
    const wchar_t* labelEN;
    float minVal;
    float maxVal;
    float defaultVal;
};

constexpr SliderSpec kSliderSpecs[8] = {
    { L"H\u0131z",                         L"Speed",           0.00f, 3.00f, 1.00f },
    { L"Yo\u011Funluk",                    L"Intensity",       0.00f, 2.50f, 1.00f },
    { L"\u00D6l\u00E7ek / S\u0131kl\u0131k", L"Scale / Density", 0.30f, 2.50f, 1.00f },
    { L"Fare Tepkisi",                     L"Mouse React",     0.00f, 2.50f, 1.00f },
    { L"Ses Tepkisi",                      L"Audio React",     0.00f, 2.50f, 1.00f },
    { L"Bulan\u0131kl\u0131k / Par\u0131lt\u0131", L"Blur / Glow", 0.00f, 2.50f, 1.00f },
    { L"Renk Kayd\u0131rma",               L"Color Shift",     0.00f, 1.00f, 0.00f },
    { L"Vinyet",                           L"Vignette",        0.00f, 1.50f, 0.50f }
};

struct BgGradientPreset {
    COLORREF colA;
    COLORREF colB;
};

constexpr BgGradientPreset kBgPresets[10] = {
    { RGB(29, 46, 94),    RGB(76, 45, 140)  },
    { RGB(45, 31, 110),   RGB(139, 47, 201) },
    { RGB(22, 101, 138),  RGB(34, 184, 207) },
    { RGB(184, 59, 94),   RGB(240, 138, 93) },
    { RGB(116, 192, 252), RGB(208, 235, 255) },
    { RGB(248, 187, 208), RGB(179, 229, 252) },
    { RGB(255, 216, 168), RGB(255, 243, 191) },
    { RGB(150, 242, 215), RGB(227, 250, 252) },
    { RGB(208, 191, 255), RGB(243, 217, 250) },
    { RGB(233, 236, 239), RGB(255, 255, 255) }
};

constexpr float kCardW = 248.0f;
constexpr float kCardH = 148.0f;
constexpr float kCardGap = 14.0f;

void EnableModernWindowChrome(HWND hwnd, bool lightTheme) {
    // Enable subtle Liquid Glass window translucency (93% opacity)
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(ex & WS_EX_LAYERED)) {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
    }
    SetLayeredWindowAttributes(hwnd, 0, lightTheme ? 242 : 236, LWA_ALPHA);

    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto proc = reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute"));
    auto fn = reinterpret_cast<DwmSetAttrFn>(proc);
    if (fn) {
        BOOL dark = lightTheme ? FALSE : TRUE;
        if (FAILED(fn(hwnd, 20, &dark, sizeof(dark)))) {
            fn(hwnd, 19, &dark, sizeof(dark));
        }
        DWORD cornerPref = 2; // DWMWCP_ROUND
        fn(hwnd, 33, &cornerPref, sizeof(cornerPref));
        // DWMWA_SYSTEMBACKDROP_TYPE = 38, DWMSBT_TRANSIENTWINDOW (Acrylic) = 3
        DWORD backdrop = 3;
        fn(hwnd, 38, &backdrop, sizeof(backdrop));
        COLORREF captionCol = lightTheme ? RGB(233, 238, 246) : RGB(24, 28, 38);
        fn(hwnd, 35, &captionCol, sizeof(captionCol));
    }
    FreeLibrary(dwm);
}

bool PickCustomColorDialog(HWND owner, COLORREF& inOutColor) {
    static COLORREF customColors[16] = {
        RGB(29, 46, 94), RGB(76, 45, 140), RGB(22, 101, 138), RGB(34, 184, 207),
        RGB(184, 59, 94), RGB(240, 138, 93), RGB(116, 192, 252), RGB(248, 187, 208),
        RGB(255, 216, 168), RGB(150, 242, 215), RGB(208, 191, 255), RGB(233, 236, 239),
        RGB(59, 130, 246), RGB(99, 102, 241), RGB(168, 85, 247), RGB(236, 72, 153)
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

std::wstring FormatFriendlyShaderName(const std::filesystem::path& path) {
    std::wstring stem = path.stem().wstring();
    // Strip leading numeric prefix like "06_" for cleaner gallery titles
    if (stem.size() > 3 && std::iswdigit(stem[0]) && std::iswdigit(stem[1]) && stem[2] == L'_') {
        stem = stem.substr(3);
    }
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
        outHex = 0x60A5FA;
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
        outText = L"SHADER";
        outHex = 0xD1D5DB;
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

    auto makeFmt = [&](float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                       Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
        dwriteFactory_->CreateTextFormat(
            L"Segoe UI Variable", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            size, L"tr-TR", &out
        );
        if (!out) {
            dwriteFactory_->CreateTextFormat(
                L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                size, L"tr-TR", &out
            );
        }
        if (out) {
            out->SetTextAlignment(align);
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    };

    makeFmt(16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,  fmtBrand_);
    makeFmt(11.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,  fmtSection_);
    makeFmt(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,  fmtCardTitle_);
    makeFmt(12.5f, DWRITE_FONT_WEIGHT_NORMAL,    DWRITE_TEXT_ALIGNMENT_LEADING,  fmtRegular_);
    makeFmt(12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,   fmtBtn_);
    makeFmt(11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,   fmtSmall_);
    makeFmt(9.5f,  DWRITE_FONT_WEIGHT_BOLD,      DWRITE_TEXT_ALIGNMENT_CENTER,   fmtBadge_);
    makeFmt(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, fmtValue_);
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

    ReloadGalleryThumbnails();
    return true;
}

void ControlPanel::DiscardRenderTarget() {
    shaderThumbCache_.clear();
    galleryThumbs_.clear();
    solidBrush_.Reset();
    rt_.Reset();
}

void ControlPanel::InvalidatePhotoShaderThumbnails() {
    for (auto it = shaderThumbCache_.begin(); it != shaderThumbCache_.end(); ) {
        if (IsPhotoShader(it->first)) {
            it = shaderThumbCache_.erase(it);
        } else {
            ++it;
        }
    }
    if (hwnd_ && IsVisible()) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

ID2D1Bitmap* ControlPanel::GetOrCreateShaderThumb(const std::filesystem::path& shaderPath) {
    if (!rt_) return nullptr;
    const std::wstring key = shaderPath.filename().wstring();
    auto it = shaderThumbCache_.find(key);
    if (it != shaderThumbCache_.end()) {
        return it->second.Get();
    }

    if (!callbacks_.renderShaderThumbnail) {
        return nullptr;
    }

    constexpr UINT kTW = 248;
    constexpr UINT kTH = 148;
    std::vector<uint8_t> bgra;
    if (!callbacks_.renderShaderThumbnail(shaderPath, kTW, kTH, bgra) || bgra.size() < kTW * kTH * 4) {
        shaderThumbCache_[key] = nullptr;
        return nullptr;
    }

    D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
        96.0f, 96.0f
    );
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bmp;
    if (SUCCEEDED(rt_->CreateBitmap(D2D1::SizeU(kTW, kTH), bgra.data(), kTW * 4, props, &bmp))) {
        shaderThumbCache_[key] = bmp;
        return bmp.Get();
    }

    shaderThumbCache_[key] = nullptr;
    return nullptr;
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

void ControlPanel::ReloadGalleryThumbnails() {
    if (!rt_ || !callbacks_.getPresetWallpapers) return;
    const auto presets = callbacks_.getPresetWallpapers();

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
    const float startX = photoStripRect_.left + 12.0f;
    const float topY = photoStripRect_.top + 12.0f;
    const float botY = photoStripRect_.bottom - 12.0f;
    const float thumbW = 94.0f;
    const float gap = 10.0f;

    for (size_t i = 0; i < maxCount; ++i) {
        GalleryThumb gt;
        gt.path = presets[i];
        const float x = startX + static_cast<float>(i) * (thumbW + gap);
        gt.rect = D2D1::RectF(x, topY, x + thumbW, botY);
        gt.bitmap = LoadD2DBitmapFromFile(presets[i], 200);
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
        L"LIVEDESK PLUS v1.2",
        style,
        (screenW - winW) / 2,
        std::max(0, (screenH - winH) / 2),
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
    BuildLayout();
    RefreshState();
    EnableModernWindowChrome(hwnd_, lightTheme_);
    return true;
}

void ControlPanel::BuildLayout() {
    // Master-Detail Pro Layout:
    // Top bar: y = 0..54 | Footer: y = 758..790
    // Left Gallery Pane: x = 0..836 | Right Inspector Sidebar: x = 836..1240
    photoStripRect_ = D2D1::RectF(20.0f, 68.0f, 816.0f, 146.0f);
    gridViewport_   = D2D1::RectF(20.0f, 204.0f, 816.0f, 748.0f);
    inspectorRect_  = D2D1::RectF(836.0f, 54.0f, static_cast<float>(kClientW), 758.0f);

    buttons_.clear();

    // --- TOP TOOLBAR (54px) ---
    buttons_.push_back({ ButtonId::ThemeToggle,     D2D1::RectF(598.0f, 13.0f, 688.0f, 41.0f), false, true, true });
    buttons_.push_back({ ButtonId::LangToggle,      D2D1::RectF(696.0f, 13.0f, 770.0f, 41.0f), false, true, true });
    buttons_.push_back({ ButtonId::AutoStartToggle, D2D1::RectF(778.0f, 13.0f, 976.0f, 41.0f), false, true, true });
    buttons_.push_back({ ButtonId::ExitApp,         D2D1::RectF(1148.0f, 13.0f, 1220.0f, 41.0f), false, true, true });

    // --- PHOTO STRIP RIGHT CONTROLS ---
    buttons_.push_back({ ButtonId::SelectPhoto,      D2D1::RectF(photoStripRect_.right - 266.0f, photoStripRect_.top + 12.0f, photoStripRect_.right - 134.0f, photoStripRect_.top + 38.0f), true,  false, true });
    buttons_.push_back({ ButtonId::DesktopWallpaper, D2D1::RectF(photoStripRect_.right - 126.0f, photoStripRect_.top + 12.0f, photoStripRect_.right - 12.0f,  photoStripRect_.top + 38.0f), false, false, true });
    buttons_.push_back({ ButtonId::SlideshowCycle,   D2D1::RectF(photoStripRect_.right - 266.0f, photoStripRect_.top + 44.0f, photoStripRect_.right - 12.0f,  photoStripRect_.top + 68.0f), false, true,  true });

    // --- GALLERY FILTER & CUSTOM SHADER BAR (y = 160..192) ---
    buttons_.push_back({ ButtonId::TabAll,     D2D1::RectF(20.0f,  160.0f, 102.0f, 190.0f), false, true, true });
    buttons_.push_back({ ButtonId::TabPhoto,   D2D1::RectF(108.0f, 160.0f, 200.0f, 190.0f), false, true, true });
    buttons_.push_back({ ButtonId::TabShaders, D2D1::RectF(206.0f, 160.0f, 302.0f, 190.0f), false, true, true });

    buttons_.push_back({ ButtonId::NewShader,  D2D1::RectF(592.0f, 160.0f, 712.0f, 190.0f), true,  false, true });
    buttons_.push_back({ ButtonId::EditShader, D2D1::RectF(720.0f, 160.0f, 816.0f, 190.0f), false, false, true });

    // --- RIGHT INSPECTOR SIDEBAR (x = 836..1240, pad 20) ---
    const float ixL = inspectorRect_.left + 20.0f;
    const float ixR = inspectorRect_.right - 20.0f;

    // Presets row
    buttons_.push_back({ ButtonId::PresetDefault, D2D1::RectF(ixR - 216.0f, 70.0f, ixR - 144.0f, 94.0f), false, true, true });
    buttons_.push_back({ ButtonId::PresetCalm,    D2D1::RectF(ixR - 138.0f, 70.0f, ixR - 72.0f,  94.0f), false, true, true });
    buttons_.push_back({ ButtonId::PresetNeon,    D2D1::RectF(ixR - 66.0f,  70.0f, ixR,          94.0f), false, true, true });

    // 8 Clean Single-Column Minimal Sliders (y = 112..496)
    for (int i = 0; i < kNumSliders; ++i) {
        const float y = 116.0f + static_cast<float>(i) * 47.0f;
        sliderTracks_[i]   = D2D1::RectF(ixL, y + 22.0f, ixR, y + 26.0f);
        sliderHitRects_[i] = D2D1::RectF(ixL - 6.0f, y + 8.0f, ixR + 6.0f, y + 38.0f);
    }

    // Background Gradient Swatches (10 crisp 24x24 swatches in 1 clean row) + Color 1 / Color 2 / Color Shift
    const float swY = 528.0f;
    for (int i = 0; i < kNumBgSwatches; ++i) {
        const float sx = ixL + static_cast<float>(i) * 36.8f;
        bgSwatchRects_[i] = D2D1::RectF(sx, swY, sx + 28.0f, swY + 22.0f);
    }
    buttons_.push_back({ ButtonId::PickBgColorA,     D2D1::RectF(ixL,         558.0f, ixL + 84.0f,  584.0f), false, false, true });
    buttons_.push_back({ ButtonId::PickBgColorB,     D2D1::RectF(ixL + 90.0f, 558.0f, ixL + 174.0f, 584.0f), false, false, true });
    buttons_.push_back({ ButtonId::ColorShiftToggle, D2D1::RectF(ixL + 182.0f, 558.0f, ixR,         584.0f), false, true,  true });

    // Desktop & Performance Section (y = 612..744)
    const float fpsW = (ixR - ixL - 12.0f) / 3.0f;
    buttons_.push_back({ ButtonId::Fps30,         D2D1::RectF(ixL,                    622.0f, ixL + fpsW,                 650.0f), false, true, true });
    buttons_.push_back({ ButtonId::Fps60,         D2D1::RectF(ixL + fpsW + 6.0f,      622.0f, ixL + fpsW * 2.0f + 6.0f,   650.0f), false, true, true });
    buttons_.push_back({ ButtonId::FpsVSync,      D2D1::RectF(ixL + fpsW * 2.0f + 12.0f, 622.0f, ixR,                     650.0f), false, true, true });

    const float halfW = (ixR - ixL - 8.0f) * 0.5f;
    buttons_.push_back({ ButtonId::ClockToggle,   D2D1::RectF(ixL,                658.0f, ixL + halfW, 686.0f), false, true, true });
    buttons_.push_back({ ButtonId::ClockPosCycle, D2D1::RectF(ixL + halfW + 8.0f, 658.0f, ixR,         686.0f), false, true, true });

    buttons_.push_back({ ButtonId::PauseResume,   D2D1::RectF(ixL,                694.0f, ixL + halfW, 724.0f), false, false, true });
    buttons_.push_back({ ButtonId::Reload,        D2D1::RectF(ixL + halfW + 8.0f, 694.0f, ixR,         724.0f), false, false, true });

    // Footer clickable website link
    websiteLinkRect_ = D2D1::RectF(1062.0f, 760.0f, 1220.0f, 786.0f);
}

D2D1_RECT_F ControlPanel::GetShaderCardRect(int index) const {
    const int col = index % kGridCols;
    const int row = index / kGridCols;
    const float x = gridViewport_.left + static_cast<float>(col) * (kCardW + kCardGap);
    const float y = gridViewport_.top + static_cast<float>(row) * (kCardH + kCardGap) - scrollOffset_;
    return D2D1::RectF(x, y, x + kCardW, y + kCardH);
}

int ControlPanel::HitTestShaderCard(float x, float y) const {
    if (!PtInRectF(gridViewport_, x, y)) return -1;
    for (size_t i = 0; i < filteredShaders_.size(); ++i) {
        if (PtInRectF(GetShaderCardRect(static_cast<int>(i)), x, y)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

const wchar_t* ControlPanel::ButtonLabel(ButtonId id, bool paused, bool autoStart) const {
    const bool tr = (lang_ == Language::TR);
    switch (id) {
        case ButtonId::ThemeToggle:      return tr ? (lightTheme_ ? L"Tema: A\u00E7\u0131k" : L"Tema: Koyu")
                                                   : (lightTheme_ ? L"Theme: Light" : L"Theme: Dark");
        case ButtonId::LangToggle:       return tr ? L"TR / EN" : L"EN / TR";
        case ButtonId::AutoStartToggle:  return tr ? (autoStart ? L"Ba\u015Flang\u0131\u00E7ta A\u00E7: A\u00E7\u0131k" : L"Ba\u015Flang\u0131\u00E7ta A\u00E7: Kapal\u0131")
                                                   : (autoStart ? L"Start with Windows: On" : L"Start with Windows: Off");
        case ButtonId::TabAll:           return tr ? L"T\u00FCm\u00FC" : L"All";
        case ButtonId::TabPhoto:         return tr ? L"Foto\u011Fraf" : L"Photo";
        case ButtonId::TabShaders:       return tr ? L"Efektler" : L"Shaders";
        case ButtonId::NewShader:        return tr ? L"+ Yeni Efekt" : L"+ New Shader";
        case ButtonId::EditShader:       return tr ? L"HLSL D\u00FCzenle" : L"Edit HLSL";
        case ButtonId::SelectPhoto:      return tr ? L"Foto\u011Fraf Se\u00E7..." : L"Select Photo...";
        case ButtonId::DesktopWallpaper: return tr ? L"Masa\u00FCst\u00FC" : L"Desktop WP";
        case ButtonId::SlideshowCycle: {
            const int mins = callbacks_.getSlideshowMinutes ? callbacks_.getSlideshowMinutes() : 0;
            if (mins <= 0) return tr ? L"Slayt G\u00F6sterisi: Kapal\u0131" : L"Slideshow: Off";
            if (mins == 1) return tr ? L"Slayt G\u00F6sterisi: 1 dk" : L"Slideshow: Every 1m";
            if (mins == 5) return tr ? L"Slayt G\u00F6sterisi: 5 dk" : L"Slideshow: Every 5m";
            return tr ? L"Slayt G\u00F6sterisi: 15 dk" : L"Slideshow: Every 15m";
        }
        case ButtonId::ClockToggle: {
            const bool clk = callbacks_.isClockEnabled ? callbacks_.isClockEnabled() : false;
            return tr ? (clk ? L"Saat Widget: A\u00E7\u0131k" : L"Saat Widget: Kapal\u0131") : (clk ? L"Clock Widget: On" : L"Clock Widget: Off");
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
        case ButtonId::PresetNeon:       return tr ? L"Canl\u0131" : L"Vivid";
        case ButtonId::PickBgColorA:     return tr ? L"Renk 1" : L"Color 1";
        case ButtonId::PickBgColorB:     return tr ? L"Renk 2" : L"Color 2";
        case ButtonId::ColorShiftToggle: return tr ? (params_.colorShiftEnabled ? L"Renk Kayd\u0131rma: A\u00E7\u0131k" : L"Renk Kayd\u0131rma: Kapal\u0131")
                                                   : (params_.colorShiftEnabled ? L"Color Shift: On" : L"Color Shift: Off");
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

    const int rows = (static_cast<int>(filteredShaders_.size()) + kGridCols - 1) / kGridCols;
    const float contentH = static_cast<float>(rows) * (kCardH + kCardGap);
    const float viewH = gridViewport_.bottom - gridViewport_.top;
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
    if (callbacks_.isLightTheme) {
        lightTheme_ = callbacks_.isLightTheme();
    }

    if (callbacks_.getActivePhotoPath) {
        const auto curPhoto = callbacks_.getActivePhotoPath();
        if (curPhoto != lastThumbPhotoPath_) {
            lastThumbPhotoPath_ = curPhoto;
            InvalidatePhotoShaderThumbnails();
        }
    }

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
    const ThemePalette& th = lightTheme_ ? kLightTheme : kDarkTheme;

    rt_->BeginDraw();

    // 1. Liquid Glass Canvas with soft ambient multi-tone light refraction
    const D2D1_RECT_F fullRc = D2D1::RectF(0, 0, static_cast<float>(kClientW), static_cast<float>(kClientH));
    {
        D2D1_GRADIENT_STOP bgStops[2] = { { 0.0f, Hex(th.canvasTop) }, { 1.0f, Hex(th.canvasBot) } };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> bgCol;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(bgStops, 2, &bgCol))) {
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> bgBr;
            if (SUCCEEDED(rt_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(static_cast<float>(kClientW), static_cast<float>(kClientH))),
                    bgCol.Get(), &bgBr))) {
                rt_->FillRectangle(fullRc, bgBr.Get());
            }
        }
        // Subtle ambient liquid glass light orbs (Coral top-left, Teal mid-right, Violet bottom-right)
        auto drawAmbientOrb = [&](float cx, float cy, float rx, float ry, uint32_t hexCol, float alpha) {
            D2D1_GRADIENT_STOP st[2] = { { 0.0f, Hex(hexCol, alpha) }, { 1.0f, Hex(hexCol, 0.0f) } };
            Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> sc;
            if (SUCCEEDED(rt_->CreateGradientStopCollection(st, 2, &sc))) {
                Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> rb;
                if (SUCCEEDED(rt_->CreateRadialGradientBrush(
                        D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), rx, ry),
                        sc.Get(), &rb))) {
                    rt_->FillRectangle(fullRc, rb.Get());
                }
            }
        };
        const float orbAlpha = lightTheme_ ? 0.14f : 0.11f;
        drawAmbientOrb(190.0f, 110.0f, 340.0f, 220.0f, th.accPhoto,   orbAlpha);
        drawAmbientOrb(1050.0f, 260.0f, 360.0f, 260.0f, th.accSliders, orbAlpha);
        drawAmbientOrb(1020.0f, 640.0f, 340.0f, 240.0f, th.accColor,   orbAlpha);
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

    // Liquid Glass Glossy Capsule helper (frosted fill + top specular sheen)
    auto fillGlassPill = [&](D2D1_RECT_F rc, float r, D2D1_COLOR_F fill, D2D1_COLOR_F border, float borderW = 1.0f) {
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, r, r);
        solidBrush_->SetColor(fill);
        rt_->FillRoundedRectangle(rr, solidBrush_.Get());

        // Subtle liquid-glass top specular reflection gradient
        D2D1_GRADIENT_STOP shStops[2] = {
            { 0.0f, Hex(th.glassSpecular, lightTheme_ ? 0.42f : 0.16f) },
            { 1.0f, Hex(th.glassSpecular, 0.0f) }
        };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> shCol;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(shStops, 2, &shCol))) {
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> shBr;
            if (SUCCEEDED(rt_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, rc.top), D2D1::Point2F(0, rc.top + (rc.bottom - rc.top) * 0.55f)),
                    shCol.Get(), &shBr))) {
                rt_->FillRoundedRectangle(rr, shBr.Get());
            }
        }

        if (border.a > 0.001f && borderW > 0.0f) {
            solidBrush_->SetColor(border);
            rt_->DrawRoundedRectangle(rr, solidBrush_.Get(), borderW);
        }
    };

    // 2. Top Liquid Glass Toolbar + Specular Hairline
    solidBrush_->SetColor(Hex(th.surface, th.surfaceAlpha));
    rt_->FillRectangle(D2D1::RectF(0, 0, static_cast<float>(kClientW), 54.0f), solidBrush_.Get());
    solidBrush_->SetColor(Hex(th.glassSpecular, th.glassSpecAlpha));
    rt_->DrawLine(D2D1::Point2F(0, 0.5f), D2D1::Point2F(static_cast<float>(kClientW), 0.5f), solidBrush_.Get(), 1.0f);
    solidBrush_->SetColor(Hex(th.border, 0.65f));
    rt_->DrawLine(D2D1::Point2F(0, 54.0f), D2D1::Point2F(static_cast<float>(kClientW), 54.0f), solidBrush_.Get(), 1.0f);

    // Minimalist geometric brand mark (Indigo Glass)
    fillGlassPill(D2D1::RectF(20.0f, 13.0f, 48.0f, 41.0f), 9.0f, Hex(th.accGallery), Hex(0xFFFFFF, 0.35f), 1.0f);
    solidBrush_->SetColor(Hex(0xFFFFFF));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(34.0f, 27.0f), 5.5f, 5.5f), solidBrush_.Get());

    solidBrush_->SetColor(Hex(th.text));
    rt_->DrawTextW(L"LIVEDESK PLUS", 13, fmtBrand_.Get(), D2D1::RectF(58.0f, 12.0f, 200.0f, 42.0f), solidBrush_.Get());

    D2D1_RECT_F verRc = D2D1::RectF(186.0f, 18.0f, 226.0f, 36.0f);
    fillGlassPill(verRc, 8.0f, Hex(th.control, 0.85f), Hex(th.border, 0.8f), 1.0f);
    solidBrush_->SetColor(Hex(th.textSub));
    rt_->DrawTextW(L"v1.2", 4, fmtBadge_.Get(), verRc, solidBrush_.Get());

    // Live Status Pill in Toolbar (Emerald / Amber)
    const wchar_t* fpsTxt = (fps == FpsMode::Fps30) ? L"30 FPS" : (fps == FpsMode::Fps60 ? L"60 FPS" : L"VSYNC");
    wchar_t statusBuf[64] = {};
    if (paused) {
        wcscpy(statusBuf, tr ? L"DURAKLATILDI" : L"PAUSED");
    } else {
        swprintf(statusBuf, ARRAYSIZE(statusBuf), tr ? L"AKT\u0130F  \u00B7  %ls" : L"ACTIVE  \u00B7  %ls", fpsTxt);
    }
    D2D1_RECT_F statusRc = D2D1::RectF(986.0f, 13.0f, 1138.0f, 41.0f);
    fillGlassPill(statusRc, 14.0f, Hex(th.surface, 0.72f), Hex(paused ? th.accClock : th.accFps, 0.55f), 1.0f);
    solidBrush_->SetColor(Hex(paused ? th.accClock : th.accFps));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(statusRc.left + 15.0f, 27.0f), 3.8f, 3.8f), solidBrush_.Get());
    solidBrush_->SetColor(Hex(th.text));
    rt_->DrawTextW(statusBuf, static_cast<UINT32>(wcslen(statusBuf)), fmtBadge_.Get(),
                   D2D1::RectF(statusRc.left + 21.0f, statusRc.top, statusRc.right - 6.0f, statusRc.bottom), solidBrush_.Get());

    // 3. Right Inspector Liquid Glass Sidebar + Specular Edge
    solidBrush_->SetColor(Hex(th.surface, th.surfaceAlpha));
    rt_->FillRectangle(inspectorRect_, solidBrush_.Get());
    solidBrush_->SetColor(Hex(th.glassSpecular, th.glassSpecAlpha));
    rt_->DrawLine(D2D1::Point2F(inspectorRect_.left + 1.0f, 54.0f), D2D1::Point2F(inspectorRect_.left + 1.0f, 758.0f), solidBrush_.Get(), 1.0f);
    solidBrush_->SetColor(Hex(th.border, 0.65f));
    rt_->DrawLine(D2D1::Point2F(inspectorRect_.left, 54.0f), D2D1::Point2F(inspectorRect_.left, 758.0f), solidBrush_.Get(), 1.0f);

    // 4. Compact Liquid Glass Photo Strip (Coral-Rose Accent Section!)
    fillGlassPill(photoStripRect_, 14.0f, Hex(th.surface, th.surfaceAlpha), Hex(th.glassSpecular, lightTheme_ ? 0.85f : 0.20f), 1.1f);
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
                    DrawBitmapCover(rt_.Get(), gt.bitmap.Get(), gt.rect, isSelected || isHover ? 1.0f : 0.88f);
                } else {
                    solidBrush_->SetColor(Hex(th.control));
                    rt_->FillRectangle(gt.rect, solidBrush_.Get());
                }
                rt_->PopLayer();
            }
        }
        solidBrush_->SetColor(isSelected ? Hex(th.accPhoto) : (isHover ? Hex(th.borderHov) : Hex(th.border, 0.7f)));
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(gt.rect, 9.0f, 9.0f), solidBrush_.Get(), isSelected ? 2.4f : 1.0f);
    }

    // 5. 3-Column Real GPU Visual Effect Card Grid (Indigo Accent Section!)
    rt_->PushAxisAlignedClip(gridViewport_, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (size_t i = 0; i < filteredShaders_.size(); ++i) {
        const int idx = static_cast<int>(i);
        D2D1_RECT_F cardRc = GetShaderCardRect(idx);
        if (cardRc.bottom < gridViewport_.top || cardRc.top > gridViewport_.bottom) continue;

        const bool isActive = PathsEqual(filteredShaders_[i], activeShaderPath_);
        const bool isHover = (idx == hoveredShaderIdx_);

        ID2D1Bitmap* thumb = GetOrCreateShaderThumb(filteredShaders_[i]);

        Microsoft::WRL::ComPtr<ID2D1RoundedRectangleGeometry> cClip;
        if (SUCCEEDED(d2dFactory_->CreateRoundedRectangleGeometry(D2D1::RoundedRect(cardRc, 12.0f, 12.0f), &cClip))) {
            Microsoft::WRL::ComPtr<ID2D1Layer> cLayer;
            if (SUCCEEDED(rt_->CreateLayer(&cLayer))) {
                rt_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), cClip.Get()), cLayer.Get());

                if (thumb) {
                    DrawBitmapCover(rt_.Get(), thumb, cardRc, isActive || isHover ? 1.0f : 0.94f);
                } else {
                    solidBrush_->SetColor(Hex(th.control));
                    rt_->FillRectangle(cardRc, solidBrush_.Get());
                }

                D2D1_GRADIENT_STOP scStops[2] = { { 0.0f, Hex(0x0B0C10, 0.0f) }, { 1.0f, Hex(0x0B0C10, 0.84f) } };
                Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> scCol;
                if (SUCCEEDED(rt_->CreateGradientStopCollection(scStops, 2, &scCol))) {
                    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> scBr;
                    if (SUCCEEDED(rt_->CreateLinearGradientBrush(
                            D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, cardRc.bottom - 58.0f), D2D1::Point2F(0, cardRc.bottom)),
                            scCol.Get(), &scBr))) {
                        rt_->FillRectangle(D2D1::RectF(cardRc.left, cardRc.bottom - 58.0f, cardRc.right, cardRc.bottom), scBr.Get());
                    }
                }
                rt_->PopLayer();
            }
        }

        solidBrush_->SetColor(isActive ? Hex(th.accGallery) : (isHover ? Hex(th.borderHov) : Hex(th.glassSpecular, lightTheme_ ? 0.85f : 0.16f)));
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(cardRc, 12.0f, 12.0f), solidBrush_.Get(), isActive ? 2.5f : 1.0f);

        const wchar_t* tagTxt = nullptr;
        uint32_t tagHex = 0xD1D5DB;
        GetShaderTag(filteredShaders_[i], tagTxt, tagHex);
        D2D1_RECT_F tagRc = D2D1::RectF(cardRc.right - 56.0f, cardRc.top + 8.0f, cardRc.right - 8.0f, cardRc.top + 25.0f);
        fillRR(tagRc, 8.0f, Hex(0x0E1015, 0.72f), Hex(0xFFFFFF, 0.18f), 1.0f);
        solidBrush_->SetColor(Hex(tagHex));
        rt_->DrawTextW(tagTxt, static_cast<UINT32>(wcslen(tagTxt)), fmtBadge_.Get(), tagRc, solidBrush_.Get());

        if (isActive) {
            fillRR(D2D1::RectF(cardRc.left + 8.0f, cardRc.top + 8.0f, cardRc.left + 22.0f, cardRc.top + 22.0f),
                   7.0f, Hex(th.accGallery), Hex(0xFFFFFF, 0.92f), 1.5f);
        }

        const std::wstring title = FormatFriendlyShaderName(filteredShaders_[i]);
        solidBrush_->SetColor(Hex(0xFFFFFF));
        rt_->DrawTextW(title.c_str(), static_cast<UINT32>(title.size()), fmtCardTitle_.Get(),
                       D2D1::RectF(cardRc.left + 12.0f, cardRc.bottom - 30.0f, cardRc.right - 12.0f, cardRc.bottom - 8.0f),
                       solidBrush_.Get());
    }

    if (maxScroll_ > 0.5f) {
        const float viewH = gridViewport_.bottom - gridViewport_.top;
        const float totalH = viewH + maxScroll_;
        const float thumbH = std::max(36.0f, (viewH * viewH) / totalH);
        const float thumbTop = gridViewport_.top + (scrollOffset_ / maxScroll_) * (viewH - thumbH);
        fillRR(D2D1::RectF(gridViewport_.right - 4.0f, thumbTop, gridViewport_.right, thumbTop + thumbH),
               2.0f, Hex(th.textMuted, 0.75f), Hex(0, 0), 0.0f);
    }
    rt_->PopAxisAlignedClip();

    // 6. Right Inspector Sidebar Contents
    const float ixL = inspectorRect_.left + 20.0f;
    const float ixR = inspectorRect_.right - 20.0f;

    // Small Teal Accent dot next to Active Effect Title
    solidBrush_->SetColor(Hex(th.accSliders));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ixL + 4.0f, 82.0f), 4.0f, 4.0f), solidBrush_.Get());

    const std::wstring activeTitle = activeShaderPath_.empty()
        ? (tr ? L"Efekt Ayarlar\u0131" : L"Effect Settings")
        : FormatFriendlyShaderName(activeShaderPath_);
    solidBrush_->SetColor(Hex(th.text));
    rt_->DrawTextW(activeTitle.c_str(), static_cast<UINT32>(activeTitle.size()), fmtCardTitle_.Get(),
                   D2D1::RectF(ixL + 14.0f, 68.0f, ixR - 220.0f, 96.0f), solidBrush_.Get());

    // 8 Sleek Liquid-Glass Teal Sliders (Distinct Teal Accent Section!)
    for (int i = 0; i < kNumSliders; ++i) {
        const auto& spec = kSliderSpecs[i];
        const float val = GetParamByIndex(i);
        const float norm = std::clamp((val - spec.minVal) / (spec.maxVal - spec.minVal), 0.0f, 1.0f);
        const D2D1_RECT_F& trRect = sliderTracks_[i];
        const bool active = (i == draggingSlider_ || i == hoveredSlider_);

        const wchar_t* lbl = SliderLabel(i);
        solidBrush_->SetColor(active ? Hex(th.text) : Hex(th.textSub));
        rt_->DrawTextW(lbl, static_cast<UINT32>(wcslen(lbl)), fmtRegular_.Get(),
                       D2D1::RectF(trRect.left, trRect.top - 22.0f, trRect.right - 52.0f, trRect.top - 4.0f), solidBrush_.Get());

        wchar_t valBuf[16] = {};
        swprintf(valBuf, ARRAYSIZE(valBuf), L"%.2f", val);
        solidBrush_->SetColor(active ? Hex(th.accSliders) : Hex(th.textSub));
        rt_->DrawTextW(valBuf, static_cast<UINT32>(wcslen(valBuf)), fmtValue_.Get(),
                       D2D1::RectF(trRect.right - 50.0f, trRect.top - 22.0f, trRect.right, trRect.top - 4.0f), solidBrush_.Get());

        fillRR(trRect, 2.5f, Hex(th.trackBg, 0.85f), Hex(0, 0), 0.0f);

        const float fillW = norm * (trRect.right - trRect.left);
        if (fillW > 1.0f) {
            fillRR(D2D1::RectF(trRect.left, trRect.top, trRect.left + fillW, trRect.bottom),
                   2.5f, Hex(th.accSliders), Hex(0, 0), 0.0f);
        }

        const float kx = trRect.left + fillW;
        const float ky = (trRect.top + trRect.bottom) * 0.5f;
        const float r = active ? 7.6f : 6.4f;
        if (active) {
            solidBrush_->SetColor(Hex(th.accSliders, 0.22f));
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, ky), r + 4.5f, r + 4.5f), solidBrush_.Get());
        }
        solidBrush_->SetColor(Hex(0xFFFFFF));
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kx, ky), r, r), solidBrush_.Get());
        solidBrush_->SetColor(Hex(active ? th.accSliders : th.knobBorder));
        rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(kx, ky), r, r), solidBrush_.Get(), 1.6f);
    }

    // Hairline + Violet Accent Section Header (Background & Color)
    solidBrush_->SetColor(Hex(th.border, 0.65f));
    rt_->DrawLine(D2D1::Point2F(ixL, 498.0f), D2D1::Point2F(ixR, 498.0f), solidBrush_.Get(), 1.0f);

    solidBrush_->SetColor(Hex(th.accColor));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ixL + 3.5f, 513.0f), 3.5f, 3.5f), solidBrush_.Get());
    const wchar_t* bgSec = tr ? L"ARKA PLAN & RENK" : L"BACKGROUND & COLOR";
    solidBrush_->SetColor(Hex(th.accColor));
    rt_->DrawTextW(bgSec, static_cast<UINT32>(wcslen(bgSec)), fmtSection_.Get(),
                   D2D1::RectF(ixL + 12.0f, 504.0f, ixR, 522.0f), solidBrush_.Get());

    for (int i = 0; i < kNumBgSwatches; ++i) {
        const auto& preset = kBgPresets[i];
        const D2D1_RECT_F& sr = bgSwatchRects_[i];
        const bool isSelected = (params_.bgColorA == preset.colA && params_.bgColorB == preset.colB);
        const bool isHover = (i == hoveredSwatchIdx_);

        D2D1_GRADIENT_STOP swStops[2] = { { 0.0f, ColorRefToD2D(preset.colA) }, { 1.0f, ColorRefToD2D(preset.colB) } };
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> swCol;
        if (SUCCEEDED(rt_->CreateGradientStopCollection(swStops, 2, &swCol))) {
            Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> swBr;
            if (SUCCEEDED(rt_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(sr.left, sr.top), D2D1::Point2F(sr.right, sr.bottom)),
                    swCol.Get(), &swBr))) {
                rt_->FillRoundedRectangle(D2D1::RoundedRect(sr, 7.0f, 7.0f), swBr.Get());
            }
        }
        solidBrush_->SetColor(isSelected ? Hex(th.accColor) : (isHover ? Hex(th.borderHov) : Hex(th.border, 0.7f)));
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(sr, 7.0f, 7.0f), solidBrush_.Get(), isSelected ? 2.2f : 1.0f);
    }

    // Hairline + Warm Amber Accent Section Header (Desktop & Performance)
    solidBrush_->SetColor(Hex(th.border, 0.65f));
    rt_->DrawLine(D2D1::Point2F(ixL, 596.0f), D2D1::Point2F(ixR, 596.0f), solidBrush_.Get(), 1.0f);

    solidBrush_->SetColor(Hex(th.accClock));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(ixL + 3.5f, 610.0f), 3.5f, 3.5f), solidBrush_.Get());
    const wchar_t* sysSec = tr ? L"MASA\u00DCST\u00DC & PERFORMANS" : L"DESKTOP & PERFORMANCE";
    solidBrush_->SetColor(Hex(th.accClock));
    rt_->DrawTextW(sysSec, static_cast<UINT32>(wcslen(sysSec)), fmtSection_.Get(),
                   D2D1::RectF(ixL + 12.0f, 601.0f, ixR, 618.0f), solidBrush_.Get());

    // 7. All Sleek Liquid-Glass Pill Buttons (Section-Specific Accent Colors!)
    for (const auto& btn : buttons_) {
        const bool isHover = (btn.id == hoveredButton_);
        const bool isPress = (btn.id == pressedButton_);

        const bool isFpsSel = (btn.id == ButtonId::Fps30 && fps == FpsMode::Fps30) ||
                              (btn.id == ButtonId::Fps60 && fps == FpsMode::Fps60) ||
                              (btn.id == ButtonId::FpsVSync && fps == FpsMode::VSync);
        const bool isTabSel = (btn.id == ButtonId::TabAll && activeTab_ == FilterTab::All) ||
                              (btn.id == ButtonId::TabPhoto && activeTab_ == FilterTab::Photo) ||
                              (btn.id == ButtonId::TabShaders && activeTab_ == FilterTab::Shaders);

        const float radius = (btn.rect.bottom - btn.rect.top) * 0.44f; // Sleek capsule pill corners
        bool useWhiteText = false;

        if (btn.id == ButtonId::PickBgColorA || btn.id == ButtonId::PickBgColorB) {
            const COLORREF c = (btn.id == ButtonId::PickBgColorA) ? params_.bgColorA : params_.bgColorB;
            fillGlassPill(btn.rect, radius, ColorRefToD2D(c, 1.0f), isHover ? Hex(th.borderHov) : Hex(th.border, 0.8f), 1.0f);
        } else if (btn.id == ButtonId::SelectPhoto) {
            // Coral-Rose primary button for Photo section
            fillGlassPill(btn.rect, radius,
                          Hex(th.accPhoto, isPress ? 0.82f : (isHover ? 1.0f : 0.90f)),
                          Hex(0xFFFFFF, 0.35f), 1.0f);
            useWhiteText = true;
        } else if (btn.id == ButtonId::NewShader) {
            // Teal-Emerald primary button for New Custom Shader
            fillGlassPill(btn.rect, radius,
                          Hex(th.accSliders, isPress ? 0.82f : (isHover ? 1.0f : 0.90f)),
                          Hex(0xFFFFFF, 0.35f), 1.0f);
            useWhiteText = true;
        } else if (isTabSel) {
            // Indigo accent for Gallery tabs
            fillGlassPill(btn.rect, radius,
                          Hex(th.accGallery, isPress ? 0.82f : (isHover ? 1.0f : 0.92f)),
                          Hex(0xFFFFFF, 0.35f), 1.0f);
            useWhiteText = true;
        } else if (isFpsSel) {
            // Emerald accent for active FPS mode
            fillGlassPill(btn.rect, radius,
                          Hex(th.accFps, isPress ? 0.82f : (isHover ? 1.0f : 0.92f)),
                          Hex(0xFFFFFF, 0.35f), 1.0f);
            useWhiteText = true;
        } else if (btn.id == ButtonId::ColorShiftToggle) {
            // Violet accent for Color Shift toggle
            fillGlassPill(btn.rect, radius,
                          params_.colorShiftEnabled ? Hex(th.accColor, 0.24f) : Hex(isHover ? th.controlHov : th.control, 0.82f),
                          params_.colorShiftEnabled ? Hex(th.accColor) : Hex(th.border, 0.8f), 1.1f);
        } else if (btn.id == ButtonId::ClockToggle) {
            // Warm Amber accent for Clock Widget toggle
            const bool clkOn = callbacks_.isClockEnabled ? callbacks_.isClockEnabled() : false;
            fillGlassPill(btn.rect, radius,
                          clkOn ? Hex(th.accClock, 0.22f) : Hex(isHover ? th.controlHov : th.control, 0.82f),
                          clkOn ? Hex(th.accClock) : Hex(th.border, 0.8f), 1.1f);
        } else if (btn.id == ButtonId::AutoStartToggle) {
            // Emerald border when Auto-Start is active
            fillGlassPill(btn.rect, radius,
                          Hex(isPress ? th.controlPrs : (isHover ? th.controlHov : th.surface), 0.78f),
                          autoStart ? Hex(th.accFps, 0.75f) : Hex(th.border, 0.8f), 1.1f);
        } else {
            // Sleek translucent Liquid Glass neutral button
            fillGlassPill(btn.rect, radius,
                          Hex(isPress ? th.controlPrs : (isHover ? th.controlHov : (btn.subtle ? th.surface : th.control)), 0.78f),
                          isHover ? Hex(th.borderHov) : Hex(th.glassSpecular, lightTheme_ ? 0.85f : 0.18f), 1.0f);
        }

        const wchar_t* text = ButtonLabel(btn.id, paused, autoStart);
        if (btn.id == ButtonId::PickBgColorA || btn.id == ButtonId::PickBgColorB) {
            const COLORREF c = (btn.id == ButtonId::PickBgColorA) ? params_.bgColorA : params_.bgColorB;
            const float luma = 0.299f * GetRValue(c) + 0.587f * GetGValue(c) + 0.114f * GetBValue(c);
            solidBrush_->SetColor(luma > 155.0f ? Hex(0x0F172A) : Hex(0xFFFFFF));
        } else if (useWhiteText) {
            solidBrush_->SetColor(Hex(0xFFFFFF));
        } else if (btn.id == ButtonId::ExitApp) {
            solidBrush_->SetColor(isHover ? Hex(th.accPhoto) : Hex(th.textSub));
        } else {
            solidBrush_->SetColor(Hex(th.text));
        }
        IDWriteTextFormat* tf = btn.smallFont ? fmtSmall_.Get() : fmtBtn_.Get();
        rt_->DrawTextW(text, static_cast<UINT32>(wcslen(text)), tf, btn.rect, solidBrush_.Get());
    }

    // 8. Clean Liquid Glass Footer
    solidBrush_->SetColor(Hex(th.surface, th.surfaceAlpha));
    rt_->FillRectangle(D2D1::RectF(0, 758.0f, static_cast<float>(kClientW), static_cast<float>(kClientH)), solidBrush_.Get());
    solidBrush_->SetColor(Hex(th.border, 0.65f));
    rt_->DrawLine(D2D1::Point2F(0, 758.0f), D2D1::Point2F(static_cast<float>(kClientW), 758.0f), solidBrush_.Get(), 1.0f);

    const wchar_t* footLeft = L"LIVEDESK PLUS  \u00B7  v1.2  \u00B7  DirectX 11";
    solidBrush_->SetColor(Hex(th.textMuted));
    rt_->DrawTextW(footLeft, static_cast<UINT32>(wcslen(footLeft)), fmtRegular_.Get(),
                   D2D1::RectF(20.0f, 760.0f, 380.0f, 788.0f), solidBrush_.Get());

    solidBrush_->SetColor(Hex(th.textSub));
    rt_->DrawTextW(L"Hakan GERMAN  \u00B7", 15, fmtValue_.Get(),
                   D2D1::RectF(880.0f, 760.0f, 1058.0f, 788.0f), solidBrush_.Get());

    solidBrush_->SetColor(hoveredWebsite_ ? Hex(th.accPhoto) : Hex(th.accGallery));
    rt_->DrawTextW(L"www.markadestek.com", 19, fmtValue_.Get(), websiteLinkRect_, solidBrush_.Get());
    if (hoveredWebsite_) {
        rt_->DrawLine(D2D1::Point2F(websiteLinkRect_.left + 12.0f, websiteLinkRect_.bottom - 2.0f),
                      D2D1::Point2F(websiteLinkRect_.right, websiteLinkRect_.bottom - 2.0f),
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

    const int newHoverShader = HitTestShaderCard(x, y);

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

    const int clickedShader = HitTestShaderCard(x, y);
    if (clickedShader >= 0 && clickedShader < static_cast<int>(filteredShaders_.size())) {
        activeShaderPath_ = filteredShaders_[clickedShader];
        if (callbacks_.onSelectShader) {
            callbacks_.onSelectShader(filteredShaders_[clickedShader]);
        }
        if (callbacks_.getParams) {
            params_ = callbacks_.getParams();
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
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
    scrollOffset_ = std::clamp(scrollOffset_ - static_cast<float>(delta / WHEEL_DELTA) * 64.0f, 0.0f, maxScroll_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ControlPanel::TriggerButton(ButtonId id) {
    switch (id) {
        case ButtonId::ThemeToggle:
            lightTheme_ = !lightTheme_;
            EnableModernWindowChrome(hwnd_, lightTheme_);
            if (callbacks_.onThemeChanged) callbacks_.onThemeChanged(lightTheme_);
            break;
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
                shaderThumbCache_.clear();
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
            shaderThumbCache_.clear();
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
    fmtBtn_.Reset();
    fmtRegular_.Reset();
    fmtCardTitle_.Reset();
    fmtSection_.Reset();
    fmtBrand_.Reset();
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
