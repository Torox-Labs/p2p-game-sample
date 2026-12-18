#include "ThirdPersonCamera.h"

#include <RoxMath/RoxConstants.h>
#include <RoxScene/RoxCamera.h>
#include <algorithm>
#include <cmath>

namespace tps
{

namespace
{
constexpr float kMinPitch = -1.15f;
constexpr float kMaxPitch =  1.15f;
constexpr float kMinBoom  =  1.8f;
constexpr float kMaxBoom  =  6.5f;
constexpr float kMouseSens = 0.0022f;
constexpr float kHipFov = 60.0f;
constexpr float kAdsFov = 42.0f;
constexpr float kWallMargin = 0.28f;

float wrapAngle(float a)
{
    while (a > RoxMath::Constants::pi)  a -= 2.0f * RoxMath::Constants::pi;
    while (a < -RoxMath::Constants::pi) a += 2.0f * RoxMath::Constants::pi;
    return a;
}

float dampFactor(float rate, float dtSec)
{
    return 1.0f - std::exp(-rate * std::max(dtSec, 0.0f));
}
} // namespace

void ThirdPersonCamera::setOrbitMode(bool enabled)
{
    if (enabled == m_orbitMode)
        return;

    m_orbitMode = enabled;
    if (m_orbitMode)
    {
        m_orbitYaw = wrapAngle(m_yaw + 2.45f); // Swing around to inspect front/side of character
        m_orbitPitch = -0.18f;
    }
}

void ThirdPersonCamera::setYawPitch(float yawRad, float pitchRad)
{
    m_yaw = wrapAngle(yawRad);
    m_pitch = std::clamp(pitchRad, kMinPitch, kMaxPitch);
    if (!m_orbitMode)
    {
        m_orbitYaw = m_yaw;
        m_orbitPitch = m_pitch;
    }
}

void ThirdPersonCamera::addRecoilKick(float pitchRad)
{
    m_recoilPitch = std::clamp(m_recoilPitch + pitchRad, 0.0f, 0.20f);
}

void ThirdPersonCamera::updateOrientation(float dtSec, float lookDx, float lookDy, int scrollDy)
{
    const float dt = std::max(dtSec, 0.0f);

    if (m_orbitMode)
    {
        m_orbitYaw = wrapAngle(m_orbitYaw - lookDx * kMouseSens);
        m_orbitPitch = std::clamp(m_orbitPitch - lookDy * kMouseSens, kMinPitch, kMaxPitch);
    }
    else
    {
        m_yaw = wrapAngle(m_yaw - lookDx * kMouseSens);
        m_pitch = std::clamp(m_pitch - lookDy * kMouseSens, kMinPitch, kMaxPitch);
    }

    if (scrollDy != 0)
    {
        const int clampedScroll = std::clamp(scrollDy, -3, 3);
        m_targetBoomDist = std::clamp(m_targetBoomDist - static_cast<float>(clampedScroll) * 0.28f, kMinBoom, kMaxBoom);
    }

    m_boomDist += (m_targetBoomDist - m_boomDist) * dampFactor(14.0f, dt);

    // Smooth recoil recovery
    m_recoilPitch *= std::exp(-12.0f * dt);
    if (m_recoilPitch < 1.0e-5f)
        m_recoilPitch = 0.0f;

    // Smooth F6 orbit transition
    const float targetOrbit = m_orbitMode ? 1.0f : 0.0f;
    m_orbitBlend += (targetOrbit - m_orbitBlend) * dampFactor(10.0f, dt);
    if (std::fabs(m_orbitBlend - targetOrbit) < 0.001f)
        m_orbitBlend = targetOrbit;
}

void ThirdPersonCamera::updatePosition(float dtSec,
                                       const RoxMath::Vector3& playerPos,
                                       float crouchBlend,
                                       bool ads,
                                       const std::vector<BoxObstacle>& obstacles)
{
    const float dt = std::max(dtSec, 0.0f);

    // Smooth ADS blend & FOV
    const float targetAds = (ads && !m_orbitMode) ? 1.0f : 0.0f;
    m_adsBlend += (targetAds - m_adsBlend) * dampFactor(12.0f, dt);
    m_fov = kHipFov + (kAdsFov - kHipFov) * m_adsBlend;

    // Shortest-arc blend between TPS aim view and F6 orbit inspection view
    const float yawDiff = wrapAngle(m_orbitYaw - m_yaw);
    const float viewYaw = wrapAngle(m_yaw + yawDiff * m_orbitBlend);
    const float aimPitchWithRecoil = std::clamp(m_pitch + m_recoilPitch, kMinPitch, kMaxPitch);
    const float viewPitch = std::clamp(
        aimPitchWithRecoil + (m_orbitPitch - aimPitchWithRecoil) * m_orbitBlend,
        kMinPitch, kMaxPitch);

    m_rot = RoxMath::Quaternion(RoxMath::AngleRad(viewPitch), RoxMath::AngleRad(viewYaw), RoxMath::AngleRad(0.0f));
    m_rot.normalize();

    const RoxMath::Vector3 forward = m_rot.rotate(RoxMath::Vector3::forward());
    const RoxMath::Vector3 right = m_rot.rotate(RoxMath::Vector3::right());

    // Smooth pivot height transition between standing & crouching
    const float clampedCrouch = std::clamp(crouchBlend, 0.0f, 1.0f);
    const float targetPivotY = 1.48f + (1.08f - 1.48f) * clampedCrouch;
    m_currentPivotY += (targetPivotY - m_currentPivotY) * dampFactor(14.0f, dt);

    const float baseShoulder = 0.52f + (0.40f - 0.52f) * m_adsBlend;
    const float shoulderRight = baseShoulder * (1.0f - m_orbitBlend);
    const float aimDist = m_boomDist + (1.75f - m_boomDist) * m_adsBlend;
    const float orbitDist = std::max(m_boomDist * 0.85f, 2.2f);
    const float targetDist = aimDist + (orbitDist - aimDist) * m_orbitBlend;

    // First raycast from spine center to shoulder offset so right-hand walls don't clip the camera
    const RoxMath::Vector3 spineOrigin = playerPos + RoxMath::Vector3(0.0f, m_currentPivotY, 0.0f);
    float safeShoulder = shoulderRight;
    if (shoulderRight > 0.01f)
    {
        const RoxMath::Ray shoulderRay(spineOrigin, right);
        for (const BoxObstacle& obs : obstacles)
        {
            if (!obs.blocksBullets)
                continue;
            float t = 0.0f;
            if (shoulderRay.testIntersect(obs.aabb, t, shoulderRight) && t >= 0.0f)
                safeShoulder = std::min(safeShoulder, std::max(0.0f, t - kWallMargin));
        }
    }

    const RoxMath::Vector3 pivot = spineOrigin + right * safeShoulder;
    const RoxMath::Vector3 backDir = -forward;

    // Spring-arm raycast against arena obstacles to avoid wall clipping
    float clampedDist = targetDist;
    const RoxMath::Ray armRay(pivot, backDir);
    for (const BoxObstacle& obs : obstacles)
    {
        if (!obs.blocksBullets)
            continue;
        float t = 0.0f;
        if (armRay.testIntersect(obs.aabb, t, targetDist) && t >= 0.0f)
            clampedDist = std::min(clampedDist, std::max(0.45f, t - kWallMargin));
    }

    if (!m_hasSmoothedDist)
    {
        m_effectiveDist = clampedDist;
        m_hasSmoothedDist = true;
    }
    else
    {
        // Fast pull-in when hitting cover; gentle ease-out when leaving cover
        const float rate = (clampedDist < m_effectiveDist) ? 28.0f : 7.5f;
        m_effectiveDist += (clampedDist - m_effectiveDist) * dampFactor(rate, dt);
    }

    m_pos = pivot + backDir * m_effectiveDist;
    if (m_pos.y < 0.25f)
        m_pos.y = 0.25f;
}

void ThirdPersonCamera::update(float dtSec,
                               const RoxMath::Vector3& playerPos,
                               bool crouching,
                               bool ads,
                               const std::vector<BoxObstacle>& obstacles,
                               float lookDx,
                               float lookDy,
                               int scrollDy)
{
    updateOrientation(dtSec, lookDx, lookDy, scrollDy);
    updatePosition(dtSec, playerPos, crouching ? 1.0f : 0.0f, ads, obstacles);
}

void ThirdPersonCamera::applyToSceneCamera(unsigned int vpW, unsigned int vpH) const
{
    if (vpW == 0 || vpH == 0)
        return;

    RoxScene::RoxCamera& cam = RoxScene::getCamera();
    cam.setProj(RoxMath::AngleDeg(m_fov),
                static_cast<float>(vpW) / static_cast<float>(vpH),
                0.1f, 120.0f);
    cam.setPos(m_pos);
    cam.setRot(m_rot);
}

} // namespace tps
