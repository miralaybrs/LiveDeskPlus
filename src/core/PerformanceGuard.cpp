#include "core/PerformanceGuard.h"

#include <shellapi.h>
#include <cwchar>

namespace lse {

bool PerformanceGuard::ShouldPause() {
    const auto now = std::chrono::steady_clock::now();
    if (hasCheckedOnce_) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastCheck_);
        if (elapsed.count() < 1000) {
            return cachedShouldPause_;
        }
    }

    lastCheck_ = now;
    hasCheckedOnce_ = true;
    cachedShouldPause_ = EvaluateFullscreenState();
    return cachedShouldPause_;
}

bool PerformanceGuard::IsDesktopOrShellWindow(HWND hwnd) const {
    if (!hwnd || hwnd == ownHwnd_ || hwnd == GetDesktopWindow() || hwnd == GetShellWindow()) {
        return true;
    }

    wchar_t className[64] = {};
    if (GetClassNameW(hwnd, className, 64) > 0) {
        if (wcscmp(className, L"Progman") == 0 ||
            wcscmp(className, L"WorkerW") == 0 ||
            wcscmp(className, L"Shell_TrayWnd") == 0 ||
            wcscmp(className, L"Shell_SecondaryTrayWnd") == 0 ||
            wcscmp(className, L"NotifyIconOverflowWindow") == 0) {
            return true;
        }
    }
    return false;
}

bool PerformanceGuard::EvaluateFullscreenState() const {
    // 1. Check Windows shell user notification state (detects exclusive D3D fullscreen, presentations, busy state)
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state))) {
        if (state == QUNS_BUSY ||
            state == QUNS_RUNNING_D3D_FULL_SCREEN ||
            state == QUNS_PRESENTATION_MODE) {
            return true;
        }
    }

    // 2. Check if the active foreground window covers its entire monitor (borderless fullscreen games / videos)
    HWND fg = GetForegroundWindow();
    if (IsDesktopOrShellWindow(fg)) {
        return false;
    }

    if (!IsWindowVisible(fg) || IsIconic(fg)) {
        return false;
    }

    // Ignore windows that are layered/transparent click-through overlays
    LONG_PTR exStyle = GetWindowLongPtrW(fg, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TRANSPARENT) && (exStyle & WS_EX_LAYERED)) {
        return false;
    }

    RECT winRect{};
    if (!GetWindowRect(fg, &winRect)) {
        return false;
    }

    HMONITOR monitor = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    if (!monitor) {
        return false;
    }

    MONITORINFO mi{};
    mi.cbSize = sizeof(MONITORINFO);
    if (!GetMonitorInfoW(monitor, &mi)) {
        return false;
    }

    // Check if foreground window covers the entire monitor bounds
    const bool coversMonitor =
        winRect.left <= mi.rcMonitor.left &&
        winRect.top <= mi.rcMonitor.top &&
        winRect.right >= mi.rcMonitor.right &&
        winRect.bottom >= mi.rcMonitor.bottom;

    return coversMonitor;
}

} // namespace lse
