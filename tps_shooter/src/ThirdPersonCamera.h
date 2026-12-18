#pragma once

#include "TpsTypes.h"

#include <RoxMath/RoxQuaternion.h>
#include <RoxMath/RoxRay.h>
#include <RoxMath/RoxVector.h>
#include <vector>

namespace tps
{

class ThirdPersonCamera
{
public:
    // Step 1 (call BEFORE PlayerController::update): apply mouse look, zoom, recoil recovery
    void updateOrientation(float dtSec, float lookDx, float lookDy, int scrollDy);

    // Step 2 (call AFTER PlayerController::update): follow player with smoothed spring-arm
    void updatePosition(float dtSec,
                        const RoxMath::Vector3& playerPos,
                        float crouchBlend,
                        bool ads,
                        const std::vector<BoxObstacle>& obstacles);

    // Combined convenience helper (used by tests)
    void update(float dtSec,
                const RoxMath::Vector3& playerPos,
                bool crouching,
                bool ads,
                const std::vector<BoxObstacle>& obstacles,
                float lookDx,
                float lookDy,
                int scrollDy);

    void applyToSceneCamera(unsigned int vpW, unsigned int vpH) const;
    void addRecoilKick(float pitchRad);

    void setOrbitMode(bool enabled);
    bool isOrbitMode() const { return m_orbitMode; }

    void setYawPitch(float yawRad, float pitchRad);
    float getAimYaw() const { return m_yaw; }
    float getAimPitch() const { return m_pitch; }
    float getBoomDist() const { return m_boomDist; }
    float getEffectiveDist() const { return m_effectiveDist; }
    float getFov() const { return m_fov; }
    float getAdsBlend() const { return m_adsBlend; }
    float getRecoilPitch() const { return m_recoilPitch; }

    RoxMath::Vector3 getPos() const { return m_pos; }
    RoxMath::Quaternion getRot() const { return m_rot; }
    RoxMath::Vector3 getDir() const { return m_rot.rotate(RoxMath::Vector3::forward()); }
    RoxMath::Ray getCenterRay() const { return RoxMath::Ray(m_pos, getDir()); }

private:
    float m_yaw = 0.0f;
    float m_pitch = -0.05f;
    float m_orbitYaw = 0.0f;
    float m_orbitPitch = -0.15f;
    float m_orbitBlend = 0.0f;

    float m_targetBoomDist = 3.4f;
    float m_boomDist = 3.4f;
    float m_effectiveDist = 3.4f;
    float m_currentPivotY = 1.48f;
    float m_adsBlend = 0.0f;
    float m_fov = 60.0f;
    float m_recoilPitch = 0.0f;
    bool m_orbitMode = false;
    bool m_hasSmoothedDist = false;

    RoxMath::Vector3 m_pos = RoxMath::Vector3(0.0f, 1.8f, 3.4f);
    RoxMath::Quaternion m_rot;
};

} // namespace tps
