#pragma once

#include <windows.h>
#include <functional>

namespace lse {

class DesktopWindow {
public:
    DesktopWindow() = default;
    ~DesktopWindow();

    DesktopWindow(const DesktopWindow&) = delete;
    DesktopWindow& operator=(const DesktopWindow&) = delete;

    // Creates the borderless wallpaper window and injects it behind desktop icons.
    bool Create(HINSTANCE hInstance);

    // Detaches from WorkerW, destroys the window, and cleanly restores the static Windows wallpaper.
    void Destroy();

    // Sets a callback invoked when display resolution changes (WM_DISPLAYCHANGE).
    void SetResizeCallback(std::function<void(int, int)> callback);

    HWND GetHandle() const { return hwnd_; }
    int GetWidth() const { return width_; }
    int GetHeight() const { return height_; }
    int GetOriginX() const { return originX_; }
    int GetOriginY() const { return originY_; }

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    bool LocateDesktopHost();
    void UpdateBounds();
    void RestoreStaticWallpaper();

    static constexpr const wchar_t* kWindowClassName = L"LiveShaderEngine_WallpaperClass";

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND hostParent_ = nullptr;   // WorkerW (classic or 24H2+ child) or Progman fallback
    HWND defViewHwnd_ = nullptr;  // SHELLDLL_DefView (used for Z-order placement if parented to Progman)
    bool parentedDirectlyToProgman_ = false;
    bool classRegistered_ = false;

    int originX_ = 0;
    int originY_ = 0;
    int width_ = 0;
    int height_ = 0;

    std::function<void(int, int)> onResize_;
};

} // namespace lse
