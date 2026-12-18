#include "InputState.h"

#include <algorithm>
#include <cstdlib>

namespace tps
{

namespace
{
constexpr int kMaxRelativeStep = 160;
constexpr int kSpikeThreshold = 400;
constexpr int kMaxEventsWithoutWarpEcho = 24;
} // namespace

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

void InputState::primeCenterWarp(int cx, int cy, const std::function<void(int, int)>& warpFn)
{
    m_lastMouseX = cx;
    m_lastMouseY = cy;
    m_hasLastMouse = true;
    m_warpDisabled = false;
    m_eventsSinceWarp = 0;

    if (warpFn)
    {
        m_expectingWarp = true;
        m_warpTargetX = cx;
        m_warpTargetY = cy;
        warpFn(cx, cy);
    }
    else
    {
        m_expectingWarp = false;
    }
}

void InputState::onMouseMove(int x, int y, unsigned int vpW, unsigned int vpH,
                             const std::function<void(int, int)>& warpFn)
{
    // If a synthetic warp echo arrived near the target, absorb it and re-anchor without adding delta
    if (m_expectingWarp)
    {
        if (std::abs(x - m_warpTargetX) <= 2 && std::abs(y - m_warpTargetY) <= 2)
        {
            m_expectingWarp = false;
            m_eventsSinceWarp = 0;
            m_lastMouseX = x;
            m_lastMouseY = y;
            m_hasLastMouse = true;
            return;
        }

        // If compositor ignores warps (e.g., XWayland/RDP), stop spamming warp after a while
        if (++m_eventsSinceWarp > kMaxEventsWithoutWarpEcho)
        {
            m_expectingWarp = false;
            m_warpDisabled = true;
        }
    }

    // First sample after lock/unlock/focus just anchors the reference position (zero jump)
    if (!m_hasLastMouse)
    {
        m_lastMouseX = x;
        m_lastMouseY = y;
        m_hasLastMouse = true;

        if (m_mouseLocked && !m_warpDisabled && warpFn && vpW > 0 && vpH > 0)
        {
            const int cx = static_cast<int>(vpW / 2);
            const int cy = static_cast<int>(vpH / 2);
            if (std::abs(x - cx) > 2 || std::abs(y - cy) > 2)
            {
                m_expectingWarp = true;
                m_warpTargetX = cx;
                m_warpTargetY = cy;
                m_eventsSinceWarp = 0;
                warpFn(cx, cy);
            }
        }
        return;
    }

    // Always compute pure relative delta (never x - center) so queued events or ignored warps never spin
    const int dx = x - m_lastMouseX;
    const int dy = y - m_lastMouseY;
    m_lastMouseX = x;
    m_lastMouseY = y;

    const bool isSpike = (std::abs(dx) > kSpikeThreshold || std::abs(dy) > kSpikeThreshold);

    if (m_mouseLocked)
    {
        if (!isSpike)
        {
            m_lookDx += static_cast<float>(std::clamp(dx, -kMaxRelativeStep, kMaxRelativeStep));
            m_lookDy += static_cast<float>(std::clamp(dy, -kMaxRelativeStep, kMaxRelativeStep));
        }

        if (!m_warpDisabled && warpFn && vpW > 0 && vpH > 0)
        {
            const int cx = static_cast<int>(vpW / 2);
            const int cy = static_cast<int>(vpH / 2);
            if (std::abs(x - cx) > 2 || std::abs(y - cy) > 2)
            {
                if (!m_expectingWarp)
                {
                    m_expectingWarp = true;
                    m_warpTargetX = cx;
                    m_warpTargetY = cy;
                    m_eventsSinceWarp = 0;
                    warpFn(cx, cy);
                }
            }
        }
        return;
    }

    // Unlocked fallback: drag with RMB or MMB to look around
    if (!isSpike && (m_mouseHeld[1] || m_mouseHeld[2]))
    {
        m_lookDx += static_cast<float>(std::clamp(dx, -kMaxRelativeStep, kMaxRelativeStep));
        m_lookDy += static_cast<float>(std::clamp(dy, -kMaxRelativeStep, kMaxRelativeStep));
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
    m_expectingWarp = false;
    m_eventsSinceWarp = 0;
    m_warpDisabled = false;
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
    m_expectingWarp = false;
    m_eventsSinceWarp = 0;
    m_warpDisabled = false;
}

} // namespace tps
