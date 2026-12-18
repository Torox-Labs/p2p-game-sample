#include "ThirdPersonCamera.h"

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
constexpr float kMouseSens = 0.0028f;
constexpr float kHipFov = 60.0f;
constexpr float kAdsFov = 42.0f;
constexpr float kWallMargin = 0.25f;
} // namespace

void ThirdPersonCamera::setOrbitMode(bool enabled)
{
    if (enabled == m_orbitMode)
        return;

    m_orbitMode = enabled;
    if (m_orbitMode)
    {
        m_orbitYaw = m_yaw + 2.45f; // Swing around to inspect front/side of character
        m_orbitPitch = -0.18f;
    }
}

void ThirdPersonCamera::setYawPitch(float yawRad, float pitchRad)
{
    m_yaw = yawRad;
    m_pitch = std::clamp(pitchRad, kMinPitch, kMaxPitch);
}

void ThirdPersonCamera::addRecoilKick(float pitchRad)
{
    m_recoilPitch = std::clamp(m_recoilPitch + pitchRad, 0.0f, 0.20f);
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
    if (m_orbitMode)
    {
        m_orbitYaw -= lookDx * kMouseSens;
        m_orbitPitch = std::clamp(m_orbitPitch - lookDy * kMouseSens, kMinPitch, kMaxPitch);
    }
    else
    {
        m_yaw -= lookDx * kMouseSens;
        m_pitch = std::clamp(m_pitch - lookDy * kMouseSens, kMinPitch, kMaxPitch);
    }

    if (scrollDy != 0)
        m_boomDist = std::clamp(m_boomDist - static_cast<float>(scrollDy) * 0.35f, kMinBoom, kMaxBoom);

    // Smooth recoil recovery
    const float decay = std::exp(-12.0f * std::max(dtSec, 0.0f));
    m_recoilPitch *= decay;

    // Smooth ADS blend & FOV
    const float targetAds = (ads && !m_orbitMode) ? 1.0f : 0.0f;
    const float lerpK = 1.0f - std::exp(-12.0f * std::max(dtSec, 0.0f));
    m_adsBlend += (targetAds - m_adsBlend) * lerpK;
    m_fov = kHipFov + (kAdsFov - kHipFov) * m_adsBlend;

    const float viewYaw = m_orbitMode ? m_orbitYaw : m_yaw;
    const float viewPitch = std::clamp(
        (m_orbitMode ? m_orbitPitch : m_pitch) + (m_orbitMode ? 0.0f : m_recoilPitch),
        kMinPitch, kMaxPitch);

    m_rot = RoxMath::Quaternion(RoxMath::AngleRad(viewPitch), RoxMath::AngleRad(viewYaw), RoxMath::AngleRad(0.0f));
    m_rot.normalize();

    const RoxMath::Vector3 forward = m_rot.rotate(RoxMath::Vector3::forward());
    const RoxMath::Vector3 right = m_rot.rotate(RoxMath::Vector3::right());

    const float pivotY = crouching ? 1.08f : 1.48f;
    const float shoulderRight = m_orbitMode ? 0.0f : (0.52f + (0.40f - 0.52f) * m_adsBlend);
    const float targetDist = m_orbitMode
        ? std::max(m_boomDist * 0.85f, 2.2f)
        : (m_boomDist + (1.75f - m_boomDist) * m_adsBlend);

    const RoxMath::Vector3 pivot = playerPos + RoxMath::Vector3(0.0f, pivotY, 0.0f) + right * shoulderRight;
    const RoxMath::Vector3 backDir = -forward;

    // Spring-arm raycast against arena obstacles to avoid wall clipping
    float clampedDist = targetDist;
    const RoxMath::Ray armRay(pivot, backDir);
    for (const BoxObstacle& obs : obstacles)
    {
        if (!obs.blocksBullets)
            continue;
        float t = 0.0f;
        if (armRay.testIntersect(obs.aabb, t, targetDist))
        {
            if (t >= 0.0f)
                clampedDist = std::min(clampedDist, std::max(0.45f, t - kWallMargin));
        }
    }

    m_effectiveDist = clampedDist;
    m_pos = pivot + backDir * m_effectiveDist;
    if (m_pos.y < 0.25f)
        m_pos.y = 0.25f;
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
