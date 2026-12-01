#pragma once

#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace lse {

enum class FpsMode {
    Fps30 = 0,
    Fps60 = 1,
    VSync = 2
};

struct TrayCallbacks {
    std::function<void()> onOpenStudio;
    std::function<void()> onExit;
};

// Procedurally generates a crisp 32-bit ARGB neon squircle icon (zero external .ico files needed).
HICON CreateLiveShaderIcon(int size = 32);

class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    bool Create(HINSTANCE hInstance, TrayCallbacks callbacks);
    void Destroy();

    void UpdateTooltip(const wchar_t* text);

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    bool AddTrayIcon();
    void ShowContextMenu();

    static constexpr const wchar_t* kTrayClassName = L"LiveShaderEngine_TrayWindowClass";
    static constexpr UINT kTrayCallbackMsg = WM_APP + 100;
    static constexpr UINT kTrayIconId = 1;

    static constexpr UINT kCmdOpenStudio = 2001;
    static constexpr UINT kCmdExit       = 2002;

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    HICON customIcon_ = nullptr;
    UINT taskbarCreatedMsg_ = 0;
    bool iconAdded_ = false;
    bool classRegistered_ = false;

    NOTIFYICONDATAW nid_{};
    TrayCallbacks callbacks_{};
};

} // namespace lse
