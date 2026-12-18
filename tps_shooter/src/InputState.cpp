#include "InputState.h"

#include <algorithm>
#include <cstdlib>

namespace tps
{

int InputState::buttonIndex(RoxInput::MOUSE_BOTTON button)
{
    switch (button)
    {
    case RoxInput::MOUSE_LEFT:   return 0;
    case RoxInput::MOUSE_MIDDLE: return 1;
    case RoxInput::MOUSE_RIGHT:  return 2;
    }
    return 0;
}

void InputState::onKeyDown(unsigned int key)
{
    // Ignore OS key-repeat for edge-triggered presses
    if (m_keysHeld.find(key) == m_keysHeld.end())
        m_keysPressed.insert(key);
    m_keysHeld.insert(key);
}

void InputState::onKeyUp(unsigned int key)
{
    m_keysHeld.erase(key);
}

void InputState::onMouseButton(RoxInput::MOUSE_BOTTON button, bool pressed)
{
    const int idx = buttonIndex(button);
    if (pressed && !m_mouseHeld[idx])
        m_mousePressed[idx] = true;
    m_mouseHeld[idx] = pressed;
}

void InputState::onMouseMove(int x, int y, unsigned int vpW, unsigned int vpH,
                             const std::function<void(int, int)>& warpFn)
{
    if (m_mouseLocked && vpW > 0 && vpH > 0)
    {
        const int cx = static_cast<int>(vpW / 2);
        const int cy = static_cast<int>(vpH / 2);
        const int dx = x - cx;
        const int dy = y - cy;

        // Ignore synthetic center warp callback
        if (std::abs(dx) <= 1 && std::abs(dy) <= 1)
            return;

        m_lookDx += static_cast<float>(std::clamp(dx, -120, 120));
        m_lookDy += static_cast<float>(std::clamp(dy, -120, 120));
        m_lastMouseX = cx;
        m_lastMouseY = cy;
        m_hasLastMouse = true;

#ifdef __linux__
        if (warpFn)
            warpFn(cx, cy);
#else
        (void)warpFn;
#endif
        return;
    }

    if (!m_hasLastMouse)
    {
        m_lastMouseX = x;
        m_lastMouseY = y;
        m_hasLastMouse = true;
        return;
    }

    const int dx = x - m_lastMouseX;
    const int dy = y - m_lastMouseY;
    m_lastMouseX = x;
    m_lastMouseY = y;

    // Unlocked fallback: drag with RMB or MMB to look around
    if (m_mouseHeld[1] || m_mouseHeld[2])
    {
        m_lookDx += static_cast<float>(std::clamp(dx, -120, 120));
        m_lookDy += static_cast<float>(std::clamp(dy, -120, 120));
    }
}

void InputState::onMouseScroll(int dx, int dy)
{
    (void)dx;
    m_scrollDelta += dy;
}

void InputState::setMouseLocked(bool locked)
{
    m_mouseLocked = locked;
    m_hasLastMouse = false;
}

bool InputState::isKeyHeld(unsigned int key) const
{
    return m_keysHeld.find(key) != m_keysHeld.end();
}

bool InputState::wasKeyPressed(unsigned int key) const
{
    return m_keysPressed.find(key) != m_keysPressed.end();
}

bool InputState::isMouseHeld(RoxInput::MOUSE_BOTTON button) const
{
    return m_mouseHeld[buttonIndex(button)];
}

bool InputState::wasMousePressed(RoxInput::MOUSE_BOTTON button) const
{
    return m_mousePressed[buttonIndex(button)];
}

void InputState::consumeLookDelta(float& outDx, float& outDy)
{
    outDx = m_lookDx;
    outDy = m_lookDy;
    m_lookDx = 0.0f;
    m_lookDy = 0.0f;
}

int InputState::consumeScrollDelta()
{
    const int d = m_scrollDelta;
    m_scrollDelta = 0;
    return d;
}

void InputState::endFrame()
{
    m_keysPressed.clear();
    m_mousePressed[0] = false;
    m_mousePressed[1] = false;
    m_mousePressed[2] = false;
}

void InputState::clearAll()
{
    m_keysHeld.clear();
    m_keysPressed.clear();
    for (int i = 0; i < 3; ++i)
    {
        m_mouseHeld[i] = false;
        m_mousePressed[i] = false;
    }
    m_lookDx = 0.0f;
    m_lookDy = 0.0f;
    m_scrollDelta = 0;
    m_hasLastMouse = false;
}

} // namespace tps
