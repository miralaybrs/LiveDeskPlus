#include "core/DesktopWindow.h"

namespace lse {

namespace {

struct ClassicWorkerSearch {
    HWND workerW = nullptr;
    HWND defView = nullptr;
};

BOOL CALLBACK EnumWindowsForWorkerW(HWND topHandle, LPARAM lParam) {
    HWND defView = FindWindowExW(topHandle, nullptr, L"SHELLDLL_DefView", nullptr);
    if (defView != nullptr) {
        auto* result = reinterpret_cast<ClassicWorkerSearch*>(lParam);
        result->defView = defView;
        // On classic Win10 / Win11, the target WorkerW is the top-level sibling after the window holding SHELLDLL_DefView.
        result->workerW = FindWindowExW(nullptr, topHandle, L"WorkerW", nullptr);
        return FALSE;
    }
    return TRUE;
}

} // namespace

DesktopWindow::~DesktopWindow() {
    Destroy();
}

bool DesktopWindow::LocateDesktopHost() {
    hostParent_ = nullptr;
    defViewHwnd_ = nullptr;
    parentedDirectlyToProgman_ = false;

    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) {
        return false;
    }

    // Spawn WorkerW behind desktop icons (undocumented Progman message 0x052C).
    // Sending (0xD, 0x1) works across Windows 10 and Windows 11 24H2+.
    DWORD_PTR result = 0;
    SendMessageTimeoutW(progman, 0x052C, 0x0000000D, 0x00000001, SMTO_NORMAL, 1000, &result);
    SendMessageTimeoutW(progman, 0x052C, 0, 0, SMTO_NORMAL, 1000, &result);

    // 1. Check Windows 11 24H2+ hierarchy first:
    //    Progman directly owns SHELLDLL_DefView AND a child WorkerW behind it.
    HWND childDefView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    if (childDefView != nullptr) {
        defViewHwnd_ = childDefView;
        HWND childWorkerW = FindWindowExW(progman, nullptr, L"WorkerW", nullptr);
        if (childWorkerW != nullptr) {
            hostParent_ = childWorkerW;
            return true;
        }
        // If no child WorkerW was created, check classic top-level sibling just in case.
        HWND siblingWorkerW = FindWindowExW(nullptr, progman, L"WorkerW", nullptr);
        if (siblingWorkerW != nullptr) {
            hostParent_ = siblingWorkerW;
            return true;
        }
        // Fallback: parent directly to Progman and place behind SHELLDLL_DefView.
        hostParent_ = progman;
        parentedDirectlyToProgman_ = true;
        return true;
    }

    // 2. Classic Windows 10 / Windows 11 (pre-24H2) hierarchy:
    //    A top-level WorkerW holds SHELLDLL_DefView, and the next top-level WorkerW sits behind it.
    ClassicWorkerSearch search{};
    EnumWindows(EnumWindowsForWorkerW, reinterpret_cast<LPARAM>(&search));
    if (search.workerW != nullptr) {
        hostParent_ = search.workerW;
        defViewHwnd_ = search.defView;
        return true;
    }

    // Final fallback: attach to Progman directly.
    hostParent_ = progman;
    parentedDirectlyToProgman_ = true;
    return true;
}

bool DesktopWindow::Create(HINSTANCE hInstance) {
    hInstance_ = hInstance;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &DesktopWindow::StaticWndProc;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;

    if (!RegisterClassExW(&wc)) {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
    }
    classRegistered_ = true;

    if (!LocateDesktopHost()) {
        return false;
    }

    // Span the primary monitor
    originX_ = 0;
    originY_ = 0;
    width_ = GetSystemMetrics(SM_CXSCREEN);
    height_ = GetSystemMetrics(SM_CYSCREEN);
    if (width_ <= 0) width_ = 1920;
    if (height_ <= 0) height_ = 1080;

    // Borderless, click-through, non-activating tool window
    const DWORD exStyle = WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
    const DWORD style = WS_POPUP | WS_VISIBLE;

    hwnd_ = CreateWindowExW(
        exStyle,
        kWindowClassName,
        L"LiveShaderEngine Wallpaper",
        style,
        originX_,
        originY_,
        width_,
        height_,
        nullptr,
        nullptr,
        hInstance_,
        this
    );

    if (!hwnd_) {
        return false;
    }

    // Attach to WorkerW / Progman
    SetParent(hwnd_, hostParent_);

    // Convert to child coordinates relative to hostParent_
    POINT pt{ originX_, originY_ };
    ScreenToClient(hostParent_, &pt);

    HWND insertAfter = parentedDirectlyToProgman_ && defViewHwnd_ ? defViewHwnd_ : HWND_TOP;
    SetWindowPos(
        hwnd_,
        insertAfter,
        pt.x,
        pt.y,
        width_,
        height_,
        SWP_NOACTIVATE | SWP_SHOWWINDOW
    );

    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    return true;
}

void DesktopWindow::UpdateBounds() {
    if (!hwnd_ || !hostParent_) {
        return;
    }

    int newWidth = GetSystemMetrics(SM_CXSCREEN);
    int newHeight = GetSystemMetrics(SM_CYSCREEN);
    if (newWidth <= 0 || newHeight <= 0) {
        return;
    }

    if (newWidth == width_ && newHeight == height_) {
        return;
    }

    width_ = newWidth;
    height_ = newHeight;

    POINT pt{ originX_, originY_ };
    ScreenToClient(hostParent_, &pt);

    HWND insertAfter = parentedDirectlyToProgman_ && defViewHwnd_ ? defViewHwnd_ : HWND_TOP;
    SetWindowPos(
        hwnd_,
        insertAfter,
        pt.x,
        pt.y,
        width_,
        height_,
        SWP_NOACTIVATE | SWP_SHOWWINDOW
    );

    if (onResize_) {
        onResize_(width_, height_);
    }
}

void DesktopWindow::RestoreStaticWallpaper() {
    wchar_t wallpaperPath[MAX_PATH] = {};
    if (SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, wallpaperPath, 0)) {
        SystemParametersInfoW(
            SPI_SETDESKWALLPAPER,
            0,
            wallpaperPath,
            SPIF_UPDATEINIFILE | SPIF_SENDCHANGE
        );
    } else {
        SystemParametersInfoW(
            SPI_SETDESKWALLPAPER,
            0,
            nullptr,
            SPIF_SENDCHANGE
        );
    }

    if (hostParent_ && IsWindow(hostParent_)) {
        InvalidateRect(hostParent_, nullptr, TRUE);
        RedrawWindow(hostParent_, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
}

void DesktopWindow::Destroy() {
    if (hwnd_) {
        ShowWindow(hwnd_, SW_HIDE);
        SetParent(hwnd_, nullptr);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;

        RestoreStaticWallpaper();
    }

    if (classRegistered_ && hInstance_) {
        UnregisterClassW(kWindowClassName, hInstance_);
        classRegistered_ = false;
    }

    hostParent_ = nullptr;
    defViewHwnd_ = nullptr;
}

void DesktopWindow::SetResizeCallback(std::function<void(int, int)> callback) {
    onResize_ = std::move(callback);
}

LRESULT CALLBACK DesktopWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DesktopWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<DesktopWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DesktopWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->WndProc(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT DesktopWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1; // DX11 covers the entire client area
        case WM_NCHITTEST:
            return HTTRANSPARENT; // Click-through
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_DISPLAYCHANGE:
            UpdateBounds();
            return 0;
        case WM_DESTROY:
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace lse
