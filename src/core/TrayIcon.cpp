#include "core/TrayIcon.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>

namespace lse {

HICON CreateLiveShaderIcon(int size) {
    if (size < 16) size = 16;

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = size;
    bi.bV5Height = -size; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP colorBmp = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);

    if (!colorBmp || !bits) {
        return LoadIconW(nullptr, IDI_APPLICATION);
    }

    auto* pixels = static_cast<uint32_t*>(bits);
    const float inv = 1.0f / static_cast<float>(size);

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            // Normalized coords in [-1, 1]
            const float u = ((static_cast<float>(x) + 0.5f) * inv) * 2.0f - 1.0f;
            const float v = ((static_cast<float>(y) + 0.5f) * inv) * 2.0f - 1.0f;

            // Signed distance to a sleek rounded squircle
            const float bx = std::max(std::abs(u) - 0.56f, 0.0f);
            const float by = std::max(std::abs(v) - 0.56f, 0.0f);
            const float sd = std::sqrt(bx * bx + by * by) - 0.36f;

            const float aa = 2.0f * inv;
            const float alphaMask = std::clamp(0.5f - sd / aa, 0.0f, 1.0f);
            if (alphaMask <= 0.001f) {
                pixels[y * size + x] = 0;
                continue;
            }

            // Deep midnight indigo background with subtle diagonal gradient
            const float diag = std::clamp((u + v + 2.0f) * 0.25f, 0.0f, 1.0f);
            float r = 14.0f + diag * 18.0f;
            float g = 18.0f + diag * 14.0f;
            float b = 34.0f + diag * 28.0f;

            // Luminous cyan-to-magenta shader wave ribbon inside the squircle
            const float waveY = 0.28f * std::sin(u * 3.4f - 0.4f);
            const float waveDist = std::abs(v - waveY);
            const float ribbon = std::exp(-waveDist * waveDist * 22.0f);
            const float coreLine = std::exp(-waveDist * waveDist * 140.0f);

            const float tCol = std::clamp((u + 1.0f) * 0.5f, 0.0f, 1.0f);
            // Cyan (#38BDF8) -> Violet (#8B5CF6) -> Pink (#EC4899)
            const float wr = 56.0f  + tCol * 180.0f;
            const float wg = 189.0f - tCol * 115.0f;
            const float wb = 248.0f - tCol * 95.0f;

            r += wr * ribbon * 0.85f + 220.0f * coreLine * 0.65f;
            g += wg * ribbon * 0.85f + 240.0f * coreLine * 0.65f;
            b += wb * ribbon * 0.85f + 255.0f * coreLine * 0.65f;

            // Subtle glowing orb at top-right
            const float ox = u - 0.36f;
            const float oy = v + 0.34f;
            const float orb = std::exp(-(ox * ox + oy * oy) * 16.0f);
            r += 90.0f * orb;
            g += 220.0f * orb;
            b += 255.0f * orb;

            // Crisp neon rim highlight along the squircle edge
            const float rim = std::exp(-std::abs(sd + 0.04f) * 28.0f);
            r += (65.0f + tCol * 110.0f) * rim * 0.55f;
            g += (170.0f - tCol * 60.0f) * rim * 0.55f;
            b += 255.0f * rim * 0.60f;

            const uint8_t R = static_cast<uint8_t>(std::clamp(r, 0.0f, 255.0f));
            const uint8_t G = static_cast<uint8_t>(std::clamp(g, 0.0f, 255.0f));
            const uint8_t B = static_cast<uint8_t>(std::clamp(b, 0.0f, 255.0f));
            const uint8_t A = static_cast<uint8_t>(std::clamp(alphaMask * 255.0f, 0.0f, 255.0f));

            pixels[y * size + x] = (static_cast<uint32_t>(A) << 24) |
                                   (static_cast<uint32_t>(R) << 16) |
                                   (static_cast<uint32_t>(G) << 8)  |
                                   static_cast<uint32_t>(B);
        }
    }

    HBITMAP maskBmp = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = maskBmp;
    ii.hbmColor = colorBmp;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(colorBmp);
    DeleteObject(maskBmp);
    return icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
}

TrayIcon::~TrayIcon() {
    Destroy();
}

bool TrayIcon::Create(HINSTANCE hInstance, TrayCallbacks callbacks) {
    hInstance_ = hInstance;
    callbacks_ = std::move(callbacks);
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    customIcon_ = CreateLiveShaderIcon(32);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = &TrayIcon::StaticWndProc;
    wc.hInstance = hInstance_;
    wc.lpszClassName = kTrayClassName;

    if (!RegisterClassExW(&wc)) {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
    }
    classRegistered_ = true;

    hwnd_ = CreateWindowExW(
        0,
        kTrayClassName,
        L"LiveShaderEngine Tray",
        WS_OVERLAPPED,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInstance_,
        this
    );

    if (!hwnd_) {
        return false;
    }

    return AddTrayIcon();
}

bool TrayIcon::AddTrayIcon() {
    nid_ = {};
    nid_.cbSize = sizeof(NOTIFYICONDATAW);
    nid_.hWnd = hwnd_;
    nid_.uID = kTrayIconId;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = kTrayCallbackMsg;
    nid_.hIcon = customIcon_ ? customIcon_ : LoadIconW(nullptr, IDI_APPLICATION);
    wcsncpy(nid_.szTip, L"LIVEDESK PLUS v1.2", ARRAYSIZE(nid_.szTip) - 1);

    iconAdded_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
    return iconAdded_;
}

void TrayIcon::UpdateTooltip(const wchar_t* text) {
    if (!iconAdded_ || !text) {
        return;
    }
    wcsncpy(nid_.szTip, text, ARRAYSIZE(nid_.szTip) - 1);
    nid_.szTip[ARRAYSIZE(nid_.szTip) - 1] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayIcon::Destroy() {
    if (iconAdded_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        iconAdded_ = false;
    }

    if (customIcon_) {
        DestroyIcon(customIcon_);
        customIcon_ = nullptr;
    }

    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }

    if (classRegistered_ && hInstance_) {
        UnregisterClassW(kTrayClassName, hInstance_);
        classRegistered_ = false;
    }
}

void TrayIcon::ShowContextMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }

    AppendMenuW(menu, MF_STRING, kCmdOpenStudio, L"Open Studio");
    SetMenuDefaultItem(menu, kCmdOpenStudio, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdExit, L"Exit");

    SetForegroundWindow(hwnd_);

    POINT pt{};
    GetCursorPos(&pt);
    UINT selected = TrackPopupMenu(
        menu,
        TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN,
        pt.x,
        pt.y,
        0,
        hwnd_,
        nullptr
    );

    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (selected == kCmdOpenStudio && callbacks_.onOpenStudio) {
        callbacks_.onOpenStudio();
    } else if (selected == kCmdExit && callbacks_.onExit) {
        callbacks_.onExit();
    }
}

LRESULT CALLBACK TrayIcon::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    TrayIcon* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<TrayIcon*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->WndProc(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT TrayIcon::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == kTrayCallbackMsg) {
        if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
            if (callbacks_.onOpenStudio) callbacks_.onOpenStudio();
            return 0;
        }
        if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            ShowContextMenu();
            return 0;
        }
        return 0;
    }

    if (taskbarCreatedMsg_ != 0 && msg == taskbarCreatedMsg_) {
        AddTrayIcon();
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace lse
