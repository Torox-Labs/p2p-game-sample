#pragma once

#include <RoxInput/RoxInput.h>
#include <functional>
#include <unordered_set>

namespace tps
{

class InputState
{
public:
    void onKeyDown(unsigned int key);
    void onKeyUp(unsigned int key);
    void onMouseButton(RoxInput::MOUSE_BOTTON button, bool pressed);
    void onMouseMove(int x, int y, unsigned int vpW, unsigned int vpH,
                     const std::function<void(int, int)>& warpFn);
    void onMouseScroll(int dx, int dy);

    void setMouseLocked(bool locked);
    void primeCenterWarp(int cx, int cy, const std::function<void(int, int)>& warpFn);
    bool isMouseLocked() const { return m_mouseLocked; }
    void toggleMouseLocked() { setMouseLocked(!m_mouseLocked); }

    bool isKeyHeld(unsigned int key) const;
    bool wasKeyPressed(unsigned int key) const;
    bool isMouseHeld(RoxInput::MOUSE_BOTTON button) const;
    bool wasMousePressed(RoxInput::MOUSE_BOTTON button) const;

    void consumeLookDelta(float& outDx, float& outDy);
    int consumeScrollDelta();

    void endFrame();
    void clearAll();

private:
    static int buttonIndex(RoxInput::MOUSE_BOTTON button);

    std::unordered_set<unsigned int> m_keysHeld;
    std::unordered_set<unsigned int> m_keysPressed;
    bool m_mouseHeld[3] = { false, false, false };
    bool m_mousePressed[3] = { false, false, false };

    float m_lookDx = 0.0f;
    float m_lookDy = 0.0f;
    int m_scrollDelta = 0;

    bool m_mouseLocked = false;
    bool m_hasLastMouse = false;
    int m_lastMouseX = 0;
    int m_lastMouseY = 0;

    bool m_expectingWarp = false;
    int m_warpTargetX = 0;
    int m_warpTargetY = 0;
    int m_eventsSinceWarp = 0;
    bool m_warpDisabled = false;
};

} // namespace tps
