#pragma once

#include <windows.h>
#include <chrono>

namespace lse {

class PerformanceGuard {
public:
    PerformanceGuard() = default;

    // Sets our own wallpaper window handle so we never mistake it for a fullscreen app.
    void SetOwnWindow(HWND ownHwnd) { ownHwnd_ = ownHwnd; }

    // Polls at most once per second; returns true when a fullscreen app/game/video is active.
    bool ShouldPause();

private:
    bool EvaluateFullscreenState() const;
    bool IsDesktopOrShellWindow(HWND hwnd) const;

    HWND ownHwnd_ = nullptr;
    bool cachedShouldPause_ = false;
    std::chrono::steady_clock::time_point lastCheck_{};
    bool hasCheckedOnce_ = false;
};

} // namespace lse
