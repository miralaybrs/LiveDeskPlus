#include "input/MouseTracker.h"

#include <algorithm>

namespace lse {

MouseState MouseTracker::Poll(int originX, int originY, int width, int height) const {
    MouseState state{};

    POINT pt{};
    if (GetCursorPos(&pt)) {
        const float relX = static_cast<float>(pt.x - originX);
        const float relY = static_cast<float>(pt.y - originY);
        const float maxX = static_cast<float>(width > 0 ? width : 1);
        const float maxY = static_cast<float>(height > 0 ? height : 1);

        state.x = std::clamp(relX, 0.0f, maxX);
        state.y = std::clamp(relY, 0.0f, maxY);
    }

    state.leftDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) ? 1.0f : 0.0f;
    state.rightDown = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) ? 1.0f : 0.0f;

    return state;
}

} // namespace lse
