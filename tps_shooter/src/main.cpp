#include "ArenaWorld.h"
#include "CharacterAnimator.h"
#include "DebugHudRenderer.h"
#include "InputState.h"
#include "PlayerController.h"
#include "ThirdPersonCamera.h"
#include "TpsTypes.h"
#include "WeaponSystem.h"

#include <RoxApp/RoxApp.h>
#include <RoxInput/RoxButtonCodes.h>
#include <RoxInput/RoxInput.h>
#include <RoxLogger/RoxLogger.h>
#include <RoxRender/RoxRender.h>
#include <RoxResources/RoxResources.h>
#include <RoxSystem/RoxSystem.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

class TpsGameApp : public RoxApp::RoxApp
{
public:
    explicit TpsGameApp(int smokeFrames = 0)
        : m_smokeFramesLimit(smokeFrames)
    {
    }

private:
    using Clock = std::chrono::steady_clock;

    bool onSplash() override
    {
        RoxRender::setClearColor(0.11f, 0.14f, 0.19f, 1.0f);
        RoxRender::clear(true, true);
        return true;
    }

    void warpClientMouse(int cx, int cy)
    {
#ifdef _WIN32
        HWND hwnd = GetActiveWindow();
        if (!hwnd)
            return;
        POINT pt = { cx, cy };
        if (ClientToScreen(hwnd, &pt))
            SetCursorPos(pt.x, pt.y);
#else
        setMousePos(cx, cy);
#endif
    }

    void applyCursorLockState(bool locked)
    {
        m_input.setMouseLocked(locked);

#ifdef _WIN32
        if (locked)
        {
            HWND hwnd = GetActiveWindow();
            if (hwnd)
            {
                RECT rc;
                if (GetClientRect(hwnd, &rc))
                {
                    POINT tl = { rc.left, rc.top };
                    POINT br = { rc.right, rc.bottom };
                    ClientToScreen(hwnd, &tl);
                    ClientToScreen(hwnd, &br);
                    RECT screenRc = { tl.x, tl.y, br.x, br.y };
                    ClipCursor(&screenRc);
                }
            }
            if (!m_cursorHidden)
            {
                ShowCursor(FALSE);
                m_cursorHidden = true;
            }
        }
        else
        {
            ClipCursor(nullptr);
            if (m_cursorHidden)
            {
                ShowCursor(TRUE);
                m_cursorHidden = false;
            }
        }
#endif

        if (locked && m_viewportW > 0 && m_viewportH > 0)
        {
            m_input.primeCenterWarp(
                static_cast<int>(m_viewportW / 2),
                static_cast<int>(m_viewportH / 2),
                [this](int cx, int cy) { warpClientMouse(cx, cy); });
        }
    }

    void onInit() override
    {
        RoxRender::setClearColor(0.11f, 0.14f, 0.19f, 1.0f);
        RoxRender::setClearDepth(1.0f);
        RoxRender::DepthTest::enable(RoxRender::DepthTest::LESS);

        const char* appPath = RoxSystem::getAppPath();
        const std::string resPath = (appPath && appPath[0])
            ? (std::string(appPath) + "resources/")
            : "resources/";
        RoxResources::setResourcesPath(resPath.c_str());

        tps::registerTpsMeshLoader();

        m_player.reset(RoxMath::Vector3(0.0f, 0.0f, 6.0f));
        m_camera.setYawPitch(0.0f, -0.04f);

        if (!m_arena.init())
        {
            std::cerr << "[TPS] Arena initialization failed!" << std::endl;
            finish();
            return;
        }
        if (!m_animator.init())
        {
            std::cerr << "[TPS] CharacterAnimator initialization failed!" << std::endl;
            finish();
            return;
        }
        if (!m_weapons.init())
        {
            std::cerr << "[TPS] WeaponSystem initialization failed!" << std::endl;
            finish();
            return;
        }

        // Start unlocked if running automated smoke test so we don't fight Xvfb cursor
        applyCursorLockState(m_smokeFramesLimit <= 0);
        m_lastFrameTime = Clock::now();
        m_hasLastFrameTime = true;

        std::cout << "[TPS] Ready! Controls:\n"
                  << "  WASD move | Mouse aim | Shift sprint | C/Ctrl crouch | Space jump\n"
                  << "  LMB fire | RMB ADS | R reload | Scroll zoom | 1/2 rifle/sniper\n"
                  << "  F1 skeleton | F2 hitboxes/rays | F3 mask | F4 pitch | F5 IK | F6 orbit\n"
                  << "  [ / ] anim speed | Tab mouse lock | Esc unlock / quit"
                  << std::endl;

        updateWindowTitle(-1);
    }

    void handleToggles()
    {
        if (m_input.wasKeyPressed(::RoxInput::KEY_F1)) m_toggles.showSkeleton = !m_toggles.showSkeleton;
        if (m_input.wasKeyPressed(::RoxInput::KEY_F2)) m_toggles.showHitboxes = !m_toggles.showHitboxes;
        if (m_input.wasKeyPressed(::RoxInput::KEY_F3)) m_toggles.masking      = !m_toggles.masking;
        if (m_input.wasKeyPressed(::RoxInput::KEY_F4)) m_toggles.aimPitch     = !m_toggles.aimPitch;
        if (m_input.wasKeyPressed(::RoxInput::KEY_F5)) m_toggles.ikEnabled    = !m_toggles.ikEnabled;
        if (m_input.wasKeyPressed(::RoxInput::KEY_F6))
        {
            m_toggles.orbitMode = !m_toggles.orbitMode;
            m_camera.setOrbitMode(m_toggles.orbitMode);
        }

        if (m_input.wasKeyPressed(::RoxInput::KEY_BRACKET_LEFT))  m_animator.cycleTimeScale(-1);
        if (m_input.wasKeyPressed(::RoxInput::KEY_BRACKET_RIGHT)) m_animator.cycleTimeScale(+1);

        if (m_input.wasKeyPressed(::RoxInput::KEY_1)) m_weapons.switchSlot(tps::WeaponSlot::Rifle);
        if (m_input.wasKeyPressed(::RoxInput::KEY_2)) m_weapons.switchSlot(tps::WeaponSlot::Sniper);
    }

    void driveSmokeTestFrame()
    {
        // Script a representative slice of gameplay & animation overlays during headless Xvfb test
        const int f = m_frameCount;
        if (f == 2) m_input.onKeyDown(::RoxInput::KEY_W);
        if (f == 4) m_input.onMouseButton(::RoxInput::MOUSE_RIGHT, true); // ADS
        if (f == 5) { m_toggles.showSkeleton = true; m_toggles.showHitboxes = true; }
        if (f == 6) m_input.onMouseButton(::RoxInput::MOUSE_LEFT, true);  // Fire
        if (f == 7) m_input.onMouseButton(::RoxInput::MOUSE_LEFT, false);
        if (f == 9) m_input.onKeyDown(::RoxInput::KEY_2);                 // Swap to sniper
        if (f == 11) { m_toggles.orbitMode = true; m_camera.setOrbitMode(true); }
    }

    float computeFrameDtSec(unsigned int fallbackDtMs)
    {
        const Clock::time_point now = Clock::now();
        if (!m_hasLastFrameTime)
        {
            m_lastFrameTime = now;
            m_hasLastFrameTime = true;
            const float f = static_cast<float>(fallbackDtMs) * 0.001f;
            return std::clamp(f, 0.001f, 0.05f);
        }

        const double elapsedSec = std::chrono::duration<double>(now - m_lastFrameTime).count();
        m_lastFrameTime = now;
        // High-precision delta eliminates Windows timeGetTime() 15ms stutter and high-FPS dtMs==0 spikes
        return std::clamp(static_cast<float>(elapsedSec), 0.0001f, 0.05f);
    }

    void onFrame(unsigned int dtMs) override
    {
        if (m_smokeFramesLimit > 0)
            driveSmokeTestFrame();

        const float dtSec = (m_smokeFramesLimit > 0)
            ? std::clamp((dtMs > 0 ? static_cast<float>(dtMs) : 16.0f) * 0.001f, 0.001f, 0.05f)
            : computeFrameDtSec(dtMs);

        handleToggles();

        float lookDx = 0.0f, lookDy = 0.0f;
        m_input.consumeLookDelta(lookDx, lookDy);
        const int scrollDy = m_input.consumeScrollDelta();

        tps::MoveInput move;
        if (m_input.isKeyHeld(::RoxInput::KEY_W)) move.forward += 1.0f;
        if (m_input.isKeyHeld(::RoxInput::KEY_S)) move.forward -= 1.0f;
        if (m_input.isKeyHeld(::RoxInput::KEY_D)) move.right   += 1.0f;
        if (m_input.isKeyHeld(::RoxInput::KEY_A)) move.right   -= 1.0f;
        move.sprint = m_input.isKeyHeld(::RoxInput::KEY_SHIFT) || m_input.isKeyHeld(::RoxInput::KEY_SHIFT_R);
        move.crouchHold = m_input.isKeyHeld(::RoxInput::KEY_CONTROL) || m_input.isKeyHeld(::RoxInput::KEY_CONTROL_R);
        move.crouchToggle = m_input.wasKeyPressed(::RoxInput::KEY_C);
        move.jumpPressed = m_input.wasKeyPressed(::RoxInput::KEY_SPACE);
        move.ads = m_input.isMouseHeld(::RoxInput::MOUSE_RIGHT);

        // 1. Apply mouse look & zoom FIRST so movement and aim react on the same frame
        m_camera.updateOrientation(dtSec, lookDx, lookDy, scrollDy);

        // 2. Update player physics & state using fresh camera aim angles
        m_player.update(
            dtSec, move,
            m_camera.getAimYaw(), m_camera.getAimPitch(),
            m_toggles.orbitMode, m_animator.isReloading(),
            m_weapons.getSlot(), m_weapons.getAmmo(), m_weapons.getMaxAmmo(),
            m_weapons.getFireSeq(), m_arena.getObstacles());

        const tps::CharacterSimState& sim = m_player.getState();

        // 3. Position camera spring-arm using fresh player pos & smooth crouch blend
        m_camera.updatePosition(dtSec, sim.pos, sim.crouchBlend, sim.ads, m_arena.getObstacles());
        m_camera.applyToSceneCamera(m_viewportW, m_viewportH);

        // 4. Reload trigger & character animation evaluation
        bool reloadTriggered = m_input.wasKeyPressed(::RoxInput::KEY_R) &&
                               (m_weapons.getAmmo() < m_weapons.getMaxAmmo());
        if (!m_animator.isReloading() && m_weapons.getAmmo() == 0)
            reloadTriggered = true;

        bool magEventFired = false;
        m_animator.setTransform(sim.pos, sim.bodyYaw);
        m_animator.update(dtSec, sim, m_toggles, m_weapons.getForegripLocalOffset(),
                          false, reloadTriggered, magEventFired);
        if (magEventFired)
            m_weapons.refillAmmo();

        // 5. Attach active weapon to fresh live weapon_socket bone BEFORE firing
        m_weapons.update(dtSec, m_animator.getWeaponSocketWorldPos(), m_animator.getWeaponSocketWorldRot());

        // 6. Fire using fresh camera center ray and fresh muzzle world position
        if (m_input.isMouseHeld(::RoxInput::MOUSE_LEFT) && !m_toggles.orbitMode)
        {
            tps::HitResult hit;
            if (m_weapons.tryFire(m_camera.getCenterRay(), m_animator.isReloading(), m_arena, hit))
            {
                m_animator.triggerRecoil();
                m_camera.addRecoilKick(m_weapons.getConfig().recoilKickRad);
                if (hit.dummyIndex >= 0)
                {
                    std::cout << (hit.headshot ? "[HIT] HEADSHOT! " : "[HIT] Body ")
                              << "dummy#" << hit.dummyIndex
                              << " dist=" << std::fixed << std::setprecision(1) << hit.distance << "m"
                              << std::endl;
                }
            }
        }

        // 7. Update arena & target dummies
        m_arena.update(dtSec);

        // 8. Render frame (crosshair expands smoothly with live recoil pitch)
        RoxRender::clear(true, true);
        m_arena.draw();
        m_animator.draw();
        m_weapons.draw();
        m_debugHud.render3D(m_animator, m_arena, m_weapons, m_toggles);
        m_debugHud.render2D(m_viewportW, m_viewportH, sim, m_animator.getTelemetry(),
                            m_weapons, m_toggles, m_camera.getAdsBlend(),
                            m_camera.getRecoilPitch());

        // Window title telemetry (~4 Hz)
        ++m_fpsCounter;
        m_fpsTimerSec += dtSec;
        if (m_fpsTimerSec >= 0.25f)
        {
            const int fps = (m_fpsTimerSec > 0.0f) ? static_cast<int>(m_fpsCounter / m_fpsTimerSec) : 0;
            updateWindowTitle(fps);
            m_fpsCounter = 0;
            m_fpsTimerSec = 0.0f;
        }

        m_input.endFrame();

        ++m_frameCount;
        if (m_smokeFramesLimit > 0 && m_frameCount >= m_smokeFramesLimit)
        {
            const auto& tel = m_animator.getTelemetry();
            std::cout << "[SMOKE] Completed " << m_frameCount << " frames."
                      << " loco=" << tps::locomotionStateName(tel.loco)
                      << " ikBlend=" << std::fixed << std::setprecision(2) << tel.ikBlend
                      << " ikErr=" << tel.ikError
                      << " fkErr=" << tel.fkError
                      << " ammo=" << m_weapons.getAmmo() << "/" << m_weapons.getMaxAmmo()
                      << std::endl;
            finish();
        }
    }

    void updateWindowTitle(int fps)
    {
        const auto& sim = m_player.getState();
        const auto& tel = m_animator.getTelemetry();
        std::ostringstream os;
        os << "Rox TPS Sandbox | " << tps::locomotionStateName(tel.loco)
           << (sim.movingBackward ? " [BACK]" : "")
           << (sim.ads ? " [ADS]" : "")
           << (sim.reloading ? " [RELOAD]" : "")
           << " | " << (m_input.isMouseLocked() ? "MOUSE:LOCKED" : "MOUSE:RMB-DRAG")
           << " | " << tps::weaponSlotName(sim.weaponSlot)
           << " " << m_weapons.getAmmo() << "/" << m_weapons.getMaxAmmo()
           << " | F3:" << (m_toggles.masking ? "ON" : "OFF")
           << " F4:" << (m_toggles.aimPitch ? "ON" : "OFF")
           << " F5:" << (m_toggles.ikEnabled ? "ON" : "OFF")
           << (m_toggles.orbitMode ? " F6:ORBIT" : "")
           << " | " << std::fixed << std::setprecision(2) << tel.speedScale << "x"
           << " | Hits:" << m_arena.getTotalHits() << " HS:" << m_arena.getTotalHeadshots();
        if (fps >= 0)
            os << " | " << fps << " fps";
        setTitle(os.str().c_str());
    }

    void onResize(unsigned int w, unsigned int h) override
    {
        if (w == 0 || h == 0)
            return;
        m_viewportW = w;
        m_viewportH = h;
        m_camera.applyToSceneCamera(w, h);
    }

    void onFree() override
    {
        applyCursorLockState(false);
        m_debugHud.release();
        m_weapons.release();
        m_animator.release();
        m_arena.release();
    }

    void onSuspend() override
    {
        m_input.clearAll();
        applyCursorLockState(false);
    }

    void onKeyDown(unsigned int key, bool pressed) override
    {
        if (!pressed)
            return;

        if (key == ::RoxInput::KEY_TAB)
        {
            applyCursorLockState(!m_input.isMouseLocked());
            return;
        }
        if (key == ::RoxInput::KEY_ESCAPE)
        {
            if (m_input.isMouseLocked())
                applyCursorLockState(false);
            else
                finish();
            return;
        }
        m_input.onKeyDown(key);
    }

    void onKeyUp(unsigned int key, bool pressed) override
    {
        (void)pressed;
        m_input.onKeyUp(key);
    }

    void onMouseMove(int x, int y) override
    {
        m_input.onMouseMove(x, y, m_viewportW, m_viewportH, [this](int cx, int cy)
        {
            warpClientMouse(cx, cy);
        });
    }

    void onMouseButton(::RoxInput::MOUSE_BOTTON button, bool pressed) override
    {
        m_input.onMouseButton(button, pressed);
    }

    void onMouseScroll(int dx, int dy) override
    {
        m_input.onMouseScroll(dx, dy);
    }

    tps::InputState m_input;
    tps::ThirdPersonCamera m_camera;
    tps::PlayerController m_player;
    tps::CharacterAnimator m_animator;
    tps::ArenaWorld m_arena;
    tps::WeaponSystem m_weapons;
    tps::DebugHudRenderer m_debugHud;
    tps::ToggleFlags m_toggles;

    Clock::time_point m_lastFrameTime;
    bool m_hasLastFrameTime = false;
    bool m_cursorHidden = false;

    unsigned int m_viewportW = 1280;
    unsigned int m_viewportH = 720;
    unsigned int m_fpsCounter = 0;
    float m_fpsTimerSec = 0.0f;
    int m_smokeFramesLimit = 0;
    int m_frameCount = 0;
};

int main(int argc, char** argv)
{
    int smokeFrames = 0;
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::string(argv[i]) == "--smoke-frames")
            smokeFrames = std::max(0, std::atoi(argv[i + 1]));
    }

    TpsGameApp app(smokeFrames);
    app.startWindowed(80, 60, 1280, 720, 0);
    return 0;
}
