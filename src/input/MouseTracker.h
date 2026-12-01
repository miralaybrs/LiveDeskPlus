#pragma once

#include <windows.h>

namespace lse {

struct MouseState {
    float x = 0.0f;
    float y = 0.0f;
    float leftDown = 0.0f;
    float rightDown = 0.0f;
};

// 100% anti-cheat safe mouse tracker using only GetCursorPos and GetAsyncKeyState.
// Never installs SetWindowsHookEx low-level hooks.
class MouseTracker {
public:
    MouseTracker() = default;

    MouseState Poll(int originX, int originY, int width, int height) const;
};

} // namespace lse
